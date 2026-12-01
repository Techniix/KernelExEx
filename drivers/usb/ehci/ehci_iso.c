/*
 *  KernelExEx - kexehci.sys: isochronous transfers for high-speed devices
 *  (webcams, USB audio): iTDs in the periodic frame list. EHCI 1.0 sections
 *  3.3 and 4.7, USB 2.0 section 5.6. Included by kexehci.c.
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 *
 *  One iTD per frame (1 ms) of a transfer, holding that frame's packets (up
 *  to 8, one per microframe at the endpoint's interval), inserted at the head
 *  of the frame's list (before the interrupt anchors). An iTD is taken out
 *  only once its frame has passed, so the controller never reads a changed
 *  one. Iso transfers live on ep->iso, not ep->xfers: the QH machinery
 *  (scrubs, ep_cleanup) never sees them.
 *
 *  Full-speed devices behind a hub's transaction translator (on Intel's 5
 *  series and later every port: the rate-matching hub) get one siTD per
 *  packet: IN with a start split in microframe 0 and complete splits in 2-7,
 *  OUT with one start split per 188 bytes (EHCI 4.12.3). The design follows
 *  the EHCI specification; ages2001's WINUSB (GPL-3.0) showed the same
 *  layout works on this hardware, its code was not used.
 */

#define ITD(hc, i) (&(hc)->itds[i])
#define SITD(hc, i) ((SITDHW *) &(hc)->itds[i])
#define ITDPA(hc, i) ((hc)->itd_pa + (ULONG) (i) * sizeof(ITDHW))

static void itd_free(HC *hc, int t)
{
	hc->itdsw[t].next = hc->itd_free;
	hc->itd_free = t;
	hc->itd_nfree++;
}

static int itd_alloc(HC *hc)
{
	int t = hc->itd_free;
	if (t < 0)
		return -1;
	hc->itd_free = hc->itdsw[t].next;
	hc->itd_nfree--;
	hc->itdsw[t].next = -1;
	return t;
}

static int iso_init(HC *hc)
{
	PHYSICAL_ADDRESS hi;
	int i;
	hi.QuadPart = 0xffffffff;
	if (!hc->itds)
		hc->itds = (ITDHW *) MmAllocateContiguousMemory(NITD * sizeof(ITDHW), hi);
	if (!hc->itds)
		return 0;
	hc->itd_pa = MmGetPhysicalAddress(hc->itds).LowPart;
	memset((void *) hc->itds, 0, NITD * sizeof(ITDHW));
	hc->itd_free = -1;
	hc->itd_nfree = 0;
	for (i = NITD - 1; i >= 0; i--)
		itd_free(hc, i);
	for (i = 0; i < 1024; i++)
		hc->fhead[i] = -1;
	hc->lastfr = 0;   /* the controller was reset: FRINDEX starts again */
	/* HCCPARAMS' isochronous scheduling threshold: bit 7 set, the controller holds a
	 * whole frame; else 0-7 microframes. One frame more for the frame running now. */
	hc->iso_lead = 2 + ((hc->hcc & 0x80) ? 1 : (((hc->hcc >> 4) & 7) + 7) / 8);
	return 1;
}

/* hc->lock held: into the frame list, before whatever the frame had */
static void itd_link(HC *hc, int t)
{
	int f = (int) (hc->itdsw[t].frame & 1023);
	ITD(hc, t)->next = hc->flist[f];
	WMB();
	hc->flist[f] = ITDPA(hc, t) | (hc->itdsw[t].sitd ? 4u : 0u);   /* type 00 iTD, 10 siTD */
	hc->itdsw[t].fnext = hc->fhead[f];
	hc->fhead[f] = (short) t;
	hc->itdsw[t].linked = 1;
}

/* hc->lock held, the frame not being run: out of the frame list */
static void itd_unlink(HC *hc, int t)
{
	int f = (int) (hc->itdsw[t].frame & 1023), p;
	if (!hc->itdsw[t].linked)
		return;
	if (hc->fhead[f] == t)
	{
		hc->flist[f] = ITD(hc, t)->next;
		hc->fhead[f] = (short) hc->itdsw[t].fnext;
	}
	else
		for (p = hc->fhead[f]; p >= 0; p = hc->itdsw[p].fnext)
			if (hc->itdsw[p].fnext == t)
			{
				ITD(hc, p)->next = ITD(hc, t)->next;
				hc->itdsw[p].fnext = hc->itdsw[t].fnext;
				break;
			}
	hc->itdsw[t].linked = 0;
}

/* the frame is being run, or is the next one (the controller may have read ahead) */
static int frame_busy(HC *hc, ULONG frame)
{
	LONG d = (LONG) (frame - frame_number(hc));
	return d >= -1 && d <= 1;
}

static int frame_passed(HC *hc, ULONG frame)
{
	return (LONG) (frame_number(hc) - frame) >= 2;
}

/* hc->lock held: finish the transfers whose frames have all passed (or that were
 * cancelled and can come out) */
static void iso_scan(HC *hc, EP *ep, LIST_ENTRY *done)
{
	LIST_ENTRY *e, *nx;
	for (e = ep->iso.Flink; e != &ep->iso; e = nx)
	{
		XFER *x = CONTAINING_RECORD(e, XFER, link);
		struct _URB_ISOCH_TRANSFER *it = &x->urb->UrbIsochronousTransfer;
		int t, ready = 1;
		nx = e->Flink;
		for (t = x->first; t >= 0; t = hc->itdsw[t].next)
		{
			int k, active = 0;
			if (hc->itdsw[t].sitd)
				active = (SITD(hc, t)->state & SITD_ACTIVE) != 0;
			else
				for (k = 0; k < 8; k++)
					if (hc->itdsw[t].pkt[k] >= 0 && (ITD(hc, t)->tr[k] & ITD_ACTIVE))
						active = 1;
			if (x->cancel ? frame_busy(hc, hc->itdsw[t].frame) : (active && !frame_passed(hc, hc->itdsw[t].frame)))
			{
				ready = 0;
				break;
			}
		}
		if (!ready)
			continue;
		RemoveEntryList(&x->link);
		if (x->irp)
			IoSetCancelRoutine(x->irp, NULL);
		x->actual = 0;
		it->ErrorCount = 0;
		for (t = x->first; t >= 0;)
		{
			int k, n = hc->itdsw[t].next;
			itd_unlink(hc, t);
			if (hc->itdsw[t].sitd)
			{
				int p = hc->itdsw[t].pkt[0];
				ULONG st = SITD(hc, t)->state;
				ULONG got = hc->itdsw[t].req - ((st >> 16) & 0x3ff);
				USBD_STATUS us = x->cancel || (st & SITD_ACTIVE) ? USBD_STATUS_ISO_NOT_ACCESSED_BY_HW
				                 : (st & 0x20)                      ? USBD_STATUS_DATA_BUFFER_ERROR
				                 : (st & 0x10)                      ? USBD_STATUS_BABBLE_DETECTED
				                 : (st & 0x4c)                      ? USBD_STATUS_XACT_ERROR
				                                                    : USBD_STATUS_SUCCESS;
				it->IsoPacket[p].Status = us;
				if (x->in)
					it->IsoPacket[p].Length = us == USBD_STATUS_SUCCESS ? got : 0;
				if (us != USBD_STATUS_SUCCESS)
					it->ErrorCount++;
				else if (x->in)
					x->actual += got;
				itd_free(hc, t);
				t = n;
				continue;
			}
			for (k = 0; k < 8; k++)
			{
				int p = hc->itdsw[t].pkt[k];
				ULONG w = ITD(hc, t)->tr[k];
				USBD_STATUS us;
				if (p < 0)
					continue;
				us = x->cancel                ? USBD_STATUS_ISO_NOT_ACCESSED_BY_HW
				     : (w & ITD_ACTIVE)       ? USBD_STATUS_ISO_NOT_ACCESSED_BY_HW
				     : (w & 0x40000000u)      ? USBD_STATUS_DATA_BUFFER_ERROR
				     : (w & 0x20000000u)      ? USBD_STATUS_BABBLE_DETECTED
				     : (w & 0x10000000u)      ? USBD_STATUS_XACT_ERROR
				                              : USBD_STATUS_SUCCESS;
				it->IsoPacket[p].Status = us;
				if (x->in)
					it->IsoPacket[p].Length = us == USBD_STATUS_SUCCESS ? (w >> 16) & 0xfff : 0;
				if (us != USBD_STATUS_SUCCESS)
					it->ErrorCount++;
				else
					x->actual += x->in ? (w >> 16) & 0xfff : 0;
			}
			itd_free(hc, t);
			t = n;
		}
		if (!x->in)
			x->actual = x->len;
		x->status = x->cancel ? x->cstatus
		            : it->ErrorCount == it->NumberOfPackets ? USBD_STATUS_ISOCH_REQUEST_FAILED
		                                                    : USBD_STATUS_SUCCESS;
#ifdef KEX_DEBUGCON
		{
			static ULONG nd;
			if (nd++ < 12)
				logf("kexehci: iso done: start %u, %u packets, %u errors, status %08x, frame now %u\n", it->StartFrame,
				     it->NumberOfPackets, it->ErrorCount, x->status, frame_number(hc));
		}
#endif
		InsertTailList(done, &x->link);
	}
}

/* hc->lock held: every iso endpoint */
static void iso_scan_all(HC *hc, LIST_ENTRY *done)
{
	LIST_ENTRY *e;
	for (e = hc->eps.Flink; e != &hc->eps; e = e->Flink)
	{
		EP *ep = CONTAINING_RECORD(e, EP, all);
		if (ep->type == USB_ENDPOINT_TYPE_ISOCHRONOUS)
			iso_scan(hc, ep, done);
	}
}

/* hc->lock held: a cancelled transfer's packets stop now; iso_scan takes it out */
static void iso_cancel_xfer(HC *hc, XFER *x, USBD_STATUS why)
{
	int t, k;
	if (!x->cancel)
	{
		x->cancel = 1;
		x->cstatus = why;
	}
	for (t = x->first; t >= 0; t = hc->itdsw[t].next)
		if (hc->itdsw[t].sitd)
			SITD(hc, t)->state &= ~SITD_ACTIVE;
		else
			for (k = 0; k < 8; k++)
				ITD(hc, t)->tr[k] &= ~ITD_ACTIVE;
}

/* the cancel routine's part: returns 1 if the IRP was an iso transfer of ours */
static int iso_cancel_irp(HC *hc, PIRP irp, LIST_ENTRY *done)
{
	LIST_ENTRY *e, *f;
	for (e = hc->eps.Flink; e != &hc->eps; e = e->Flink)
	{
		EP *ep = CONTAINING_RECORD(e, EP, all);
		if (ep->type != USB_ENDPOINT_TYPE_ISOCHRONOUS)
			continue;
		for (f = ep->iso.Flink; f != &ep->iso; f = f->Flink)
		{
			XFER *x = CONTAINING_RECORD(f, XFER, link);
			if (x->irp == irp)
			{
				iso_cancel_xfer(hc, x, USBD_STATUS_CANCELED);
				iso_scan(hc, ep, done);
				return 1;
			}
		}
	}
	return 0;
}

/* thread: everything on an iso endpoint ends (closing, abort pipe) */
static void iso_drain(HC *hc, EP *ep, USBD_STATUS why)
{
	int tries;
	for (tries = 0; tries < 50; tries++)
	{
		KIRQL old;
		LIST_ENTRY done, *e;
		int empty;
		InitializeListHead(&done);
		KeAcquireSpinLock(&hc->lock, &old);
		for (e = ep->iso.Flink; e != &ep->iso; e = e->Flink)
			iso_cancel_xfer(hc, CONTAINING_RECORD(e, XFER, link), why);
		iso_scan(hc, ep, &done);
		empty = IsListEmpty(&ep->iso);
		KeReleaseSpinLock(&hc->lock, old);
		complete_list(&done);
		if (empty)
			return;
		delay_ms(2);
	}
	logf("kexehci: iso transfers did not drain\n");
}

/* page j of the frame's buffer window (virtual pages from vp0 on) */
static ULONG iso_page(XFER *x, ULONG vp)
{
	LONG off = (LONG) (vp << 12) - (LONG) x->bo;
	return buf_pa(x, off < 0 ? 0 : (ULONG) off) & ~0xfffu;
}

static NTSTATUS iso_submit(HC *hc, DEV *d, PIRP irp, PURB urb, EP *ep)
{
	struct _URB_ISOCH_TRANSFER *it = &urb->UrbIsochronousTransfer;
	ULONG n = it->NumberOfPackets, per, ppf, fstep, nframes, start, now, k, i;
	XFER *x;
	KIRQL old;
	int prev = -1;
	int fs = d->speed != SPEED_HIGH;   /* full speed: behind a TT (root ports go to the companions) */
	if (fs && !d->tt_hub)
		return fail_urb(irp, urb, USBD_STATUS_NOT_SUPPORTED);
	if (!n || n > 1024 || !it->TransferBufferLength)
	{
		logf("kexehci: iso refused: %u packets, %u bytes\n", n, it->TransferBufferLength);
		return fail_urb(irp, urb, USBD_STATUS_INVALID_PARAMETER);
	}
	per = ep->interval >= 1 && ep->interval <= 16 ? 1u << (ep->interval - 1) : 1;
	if (fs)
		per *= 8;   /* full speed: bInterval counts frames */
	ppf = per >= 8 ? 1 : 8 / per;
	fstep = per >= 8 ? per / 8 : 1;
	nframes = (n + ppf - 1) / ppf;
	if (nframes * fstep > 512)
		return fail_urb(irp, urb, USBD_STATUS_INVALID_PARAMETER);
	x = (XFER *) ExAllocatePoolWithTag(NonPagedPool, sizeof(XFER), TAG);
	if (!x)
		return fail_urb(irp, urb, USBD_STATUS_INSUFFICIENT_RESOURCES);
	memset(x, 0, sizeof(*x));
	x->irp = irp;
	x->urb = urb;
	x->ep = ep;
	x->len = it->TransferBufferLength;
	x->in = (ep->ea & 0x80) != 0;
	x->first = -1;
	if (it->TransferBufferMDL)
	{
		PMDL m = it->TransferBufferMDL;
		if (m->MdlFlags & (MDL_MAPPED_TO_SYSTEM_VA | MDL_SOURCE_IS_NONPAGED_POOL))
			x->va = (UCHAR *) m->MappedSystemVa;
		else
		{
			x->mdl = m;
			x->bo = m->ByteOffset;
		}
	}
	else
		x->va = (UCHAR *) it->TransferBuffer;
	if (x->va)
		x->bo = (ULONG) (ULONG_PTR) x->va & 0xfff;
	if (!x->va && !x->mdl)
	{
		ExFreePool(x);
		return fail_urb(irp, urb, USBD_STATUS_INVALID_PARAMETER);
	}
	IoMarkIrpPending(irp);
	KeAcquireSpinLock(&hc->lock, &old);
	now = frame_number(hc);
	if (it->TransferFlags & USBD_START_ISO_TRANSFER_ASAP)
		start = ep->iso_valid && (LONG) (ep->iso_next - now) >= (LONG) hc->iso_lead &&
		                (LONG) (ep->iso_next - now) < 256
		            ? ep->iso_next
		            : now + hc->iso_lead;
	else
		start = it->StartFrame;   /* too close: its first packets are reported not accessed */
	if ((LONG) (start - now) < 1 || (LONG) (start - now) > 1000 - (LONG) (nframes * fstep) ||
	    hc->itd_nfree < (int) nframes)
	{
		USBD_STATUS us = hc->itd_nfree < (int) nframes ? USBD_STATUS_INSUFFICIENT_RESOURCES : USBD_STATUS_BAD_START_FRAME;
		logf("kexehci: iso refused: start %u, now %u, %u frames, %d iTDs free\n", start, now, nframes, hc->itd_nfree);
		KeReleaseSpinLock(&hc->lock, old);
		ExFreePool(x);
		urb->UrbHeader.Status = us;
		irp->IoStatus.Status = nt_status(us);
		IoCompleteRequest(irp, IO_NO_INCREMENT);
		return STATUS_PENDING;
	}
	for (k = 0, i = 0; k < nframes; k++)
	{
		int t = itd_alloc(hc), j;
		if (fs)
		{
			SITDHW *h = SITD(hc, t);
			ITDSW *sw = &hc->itdsw[t];
			ULONG off = it->IsoPacket[i].Offset;
			ULONG end = i + 1 < n ? it->IsoPacket[i + 1].Offset : x->len;
			ULONG len = end > off ? end - off : 0;
			memset((void *) h, 0, sizeof(*h));
			if (len > 1023)
				len = 1023;
			sw->sitd = 1;
			sw->req = (USHORT) len;
			sw->frame = start + k * fstep;
			for (j = 0; j < 8; j++)
				sw->pkt[j] = -1;
			sw->pkt[0] = (short) i;
			h->caps = (x->in ? 0x80000000u : 0) | ((ULONG) d->tt_port << 24) | ((ULONG) d->tt_hub << 16) |
			          ((ULONG) (ep->ea & 0x0f) << 8) | (ULONG) d->addr;
			h->bp0 = buf_pa(x, off);
			h->bp1 = buf_pa(x, len ? off + len - 1 : off) & ~0xfffu;
			if (x->in)
				h->sched = 0x01 | (0xfcu << 8);   /* start split in microframe 0, complete splits 2-7 */
			else
			{
				ULONG nss = (len + 187) / 188;
				if (!nss)
					nss = 1;
				if (nss > 6)
					nss = 6;
				h->sched = (1u << nss) - 1;   /* one start split per 188 bytes */
				h->bp1 |= (nss > 1 ? 1u << 3 : 0) | nss;   /* TP: all, or begin; T-count */
			}
			h->back = LP_T;
			it->IsoPacket[i].Status = USBD_STATUS_NOT_ACCESSED;
			if (x->in)
				it->IsoPacket[i].Length = 0;
			h->state = (len << 16) | SITD_ACTIVE | (i + 1 == n ? 0x80000000u : 0);
			i++;
			if (prev < 0)
				x->first = t;
			else
				hc->itdsw[prev].next = t;
			prev = t;
			itd_link(hc, t);
			continue;
		}
		ITDHW *h = ITD(hc, t);
		ITDSW *sw = &hc->itdsw[t];
		ULONG vp0 = (x->bo + it->IsoPacket[i].Offset) >> 12;
		memset((void *) h, 0, sizeof(*h));
		sw->sitd = 0;
		sw->frame = start + k * fstep;
		for (j = 0; j < 8; j++)
			sw->pkt[j] = -1;
		for (j = 0; j < 7; j++)
			h->pg[j] = iso_page(x, vp0 + (ULONG) j);
		h->pg[0] |= (ULONG) d->addr | ((ULONG) (ep->ea & 0x0f) << 8);
		h->pg[1] |= (ULONG) (ep->wmax & 0x7ff) | (x->in ? 0x800u : 0);
		h->pg[2] |= 1 + ((ep->wmax >> 11) & 3);   /* transactions per microframe */
		for (j = 0; j < (int) ppf && i < n; j++, i++)
		{
			ULONG off = it->IsoPacket[i].Offset;
			ULONG end = i + 1 < n ? it->IsoPacket[i + 1].Offset : x->len;
			ULONG len = end > off ? end - off : 0;
			ULONG vp = (x->bo + off) >> 12;
			int uf = (int) (j * (per >= 8 ? 8 : per));
			if (len > 3072)
				len = 3072;
			sw->pkt[uf] = (short) i;
			it->IsoPacket[i].Status = USBD_STATUS_NOT_ACCESSED;
			if (x->in)
				it->IsoPacket[i].Length = 0;
			h->tr[uf] = ITD_ACTIVE | (len << 16) | ((vp - vp0) << 12) | ((x->bo + off) & 0xfff) |
			            (i + 1 == n ? ITD_IOC : 0);
		}
		if (prev < 0)
			x->first = t;
		else
			hc->itdsw[prev].next = t;
		prev = t;
		itd_link(hc, t);
	}
#ifdef KEX_DEBUGCON
	{
		static ULONG ns;
		if (ns++ < 12)
			logf("kexehci: iso submit: ep %02x, %u packets, %u bytes, frames %u+%u (now %u), %s\n", ep->ea, n, x->len,
			     start, nframes, now, it->TransferFlags & USBD_START_ISO_TRANSFER_ASAP ? "asap" : "given");
	}
#endif
	ep->iso_next = start + nframes * fstep;
	ep->iso_valid = 1;
	it->StartFrame = start;
	InsertTailList(&ep->iso, &x->link);
	IoSetCancelRoutine(irp, xfer_cancel);
	if (irp->Cancel && IoSetCancelRoutine(irp, NULL))
	{
		LIST_ENTRY done;
		InitializeListHead(&done);
		iso_cancel_xfer(hc, x, USBD_STATUS_CANCELED);
		iso_scan(hc, ep, &done);
		KeReleaseSpinLock(&hc->lock, old);
		complete_list(&done);
		return STATUS_PENDING;
	}
	KeReleaseSpinLock(&hc->lock, old);
	return STATUS_PENDING;
}
