/*
 *  KernelExEx - kexsdhc.mpd: SD card readers (SD Host Controller, PCI class
 *  08 05: Ricoh, O2Micro, JMicron, Intel, Texas Instruments and others; the
 *  Latitude E6510's Ricoh R5U822) for Windows 98 SE / ME.
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 *
 *  An NT SCSI miniport for Windows 98's SCSIPORT.PDR, like kexnvme: the card
 *  in the slot is a removable SCSI disk (target 0) with 512-byte sectors;
 *  Windows' disk driver sits on top. SD (up to 2 GB), SDHC and SDXC cards;
 *  not MMC.
 *
 *  - Data moves by SDMA straight to and from the request's physical pages,
 *    one SD command per piece (see xfer_start): scatter/gather without ADMA
 *    (Ricoh has none). Not through the buffer's address: a DOS box's buffer,
 *    for one, is not mapped where the driver runs. A transfer completes in
 *    the controller's interrupt once Windows turns it on; before that it is
 *    waited for.
 *  - A card is set up when it is first used after it was put in. ACMD41 can
 *    keep a card busy for up to a second; while Windows runs that wait is a
 *    10 ms timer, so nothing spins with interrupts off.
 *  - Taking the card out is noticed on the next request (the controller's
 *    removal status), and the next card answers its first request with
 *    UNIT ATTENTION, so Windows reads it afresh.
 *
 *  References: SD Host Controller Simplified Specification 3.00 and SD
 *  Physical Layer Simplified Specification (SD Association). Ricoh's
 *  controllers report capabilities that are not to be trusted; the values
 *  used for them (33 MHz base clock, 3.3 V, SDMA) are those Linux's
 *  sdhci-pci uses for these chips.
 */
#include <ntddk.h>
#undef _NTDDK_   /* srb.h: ScsiPort functions as imports from SCSIPORT.SYS */
#include <srb.h>
#include <scsi.h>
#include <stdarg.h>

void *__cdecl memset(void *d, int c, size_t n)
{
	unsigned char *p = (unsigned char *) d;
	while (n--)
		*p++ = (unsigned char) c;
	return d;
}

void *__cdecl memcpy(void *d, const void *s, size_t n)
{
	unsigned char *p = (unsigned char *) d;
	const unsigned char *q = (const unsigned char *) s;
	while (n--)
		*p++ = *q++;
	return d;
}

/* ---- debug output (QEMU -debugcon) -------------------------------------------------- */
#ifdef KEX_DEBUGCON
static void dc(char c)
{
	__asm__ __volatile__("outb %0, $0xe9" : : "a"(c));
}

static void dn(unsigned long v, unsigned base, int w)
{
	char b[12];
	int i = 0;
	do
	{
		unsigned d = (unsigned) (v % base);
		b[i++] = (char) (d < 10 ? '0' + d : 'a' + d - 10);
		v /= base;
	} while (v);
	while (w-- > i)
		dc('0');
	while (i--)
		dc(b[i]);
}

static void logf(const char *f, ...)
{
	va_list ap;
	va_start(ap, f);
	for (; *f; f++)
	{
		int w = 0;
		if (*f != '%')
		{
			dc(*f);
			continue;
		}
		f++;
		while (*f >= '0' && *f <= '9')
			w = w * 10 + *f++ - '0';
		if (*f == 's')
		{
			const char *p = va_arg(ap, const char *);
			while (*p)
				dc(*p++);
		}
		else if (*f == 'x')
			dn(va_arg(ap, unsigned long), 16, w);
		else
			dn(va_arg(ap, unsigned long), 10, w);
	}
	va_end(ap);
}
#else
#define logf(...) ((void) 0)
#endif

/* ---- SD Host Controller registers --------------------------------------------------- */
#define R_SDMA 0x00
#define R_BLKSIZE 0x04
#define R_BLKCNT 0x06
#define R_ARG 0x08
#define R_XFER 0x0C
#define R_CMD 0x0E
#define R_RESP 0x10
#define R_STATE 0x24
#define R_HOSTCTL 0x28
#define R_POWER 0x29
#define R_CLOCK 0x2C
#define R_TIMEOUT 0x2E
#define R_RESET 0x2F
#define R_NIS 0x30   /* normal interrupt status */
#define R_EIS 0x32   /* error interrupt status */
#define R_NIE 0x34   /* ... status enables */
#define R_EIE 0x36
#define R_NSIG 0x38  /* ... signal enables */
#define R_ESIG 0x3A
#define R_CAPS 0x40
#define R_VERSION 0xFE

#define ST_CMD_INHIBIT 0x00000001
#define ST_DAT_INHIBIT 0x00000002
#define ST_CARD_IN 0x00010000
#define ST_STABLE 0x00020000
#define ST_WRITABLE 0x00080000

#define NI_CMD 0x0001
#define NI_XFER 0x0002
#define NI_DMA 0x0008
#define NI_INSERT 0x0040
#define NI_REMOVE 0x0080
#define NI_ERROR 0x8000

#define XM_DMA 0x01
#define XM_BLKCNT 0x02
#define XM_ACMD12 0x04
#define XM_READ 0x10
#define XM_MULTI 0x20

#define RESET_ALL 0x01
#define RESET_CMD 0x02
#define RESET_DAT 0x04

/* command register: response type and checks */
#define RSP_NONE 0x00
#define RSP_R2 0x09    /* 136 bits, CRC */
#define RSP_R3 0x02    /* 48 bits, no CRC or index (OCR) */
#define RSP_R1 0x1A    /* 48 bits, CRC and index: R1, R6, R7 */
#define RSP_R1B 0x1B   /* ... with busy */
#define CMD_DATA 0x20

#define PAGE 4096
#define MAX_XFER 0x10000
#define BLKS (MAX_XFER / 512)

typedef struct
{
	PUCHAR bar;
	USHORT ven, dev;
	UCHAR version;          /* 0: spec 1.0, 1: 2.0, 2: 3.0 */
	ULONG base_khz;         /* SD clock source */
	UCHAR power;            /* power control value: voltage | on */
	int ricoh;
	int irq_mode, no_irq;
	/* the card */
	int ready;              /* set up, until taken out */
	int changed;            /* a card was put in: UNIT ATTENTION once */
	int sdhc;               /* block addressing */
	int wide;               /* 4-bit bus */
	ULONG rca, blocks;
	char name[6];
	/* setting up (ACMD41 loop on a timer while Windows runs) */
	int initing, v2, tries;
	PSCSI_REQUEST_BLOCK pending;   /* waits for the card */
	/* a transfer in flight (interrupt mode) */
	PSCSI_REQUEST_BLOCK cur;
	ULONG cur_count;
	int cur_write;
	/* its buffer's physical pieces (see xfer_start) */
	ULONG seg_pa[MAX_XFER / PAGE + 4], seg_len[MAX_XFER / PAGE + 4];
	int nseg, seg, pieces;
	ULONG cur_lba, cur_done, cur_now, sdma_at;
	UCHAR sense_key, asc, ascq;
	int depth, want_next;
} SDH;

static UCHAR r8(SDH *h, ULONG o)
{
	return ScsiPortReadRegisterUchar(h->bar + o);
}
static USHORT r16(SDH *h, ULONG o)
{
	return ScsiPortReadRegisterUshort((PUSHORT) (h->bar + o));
}
static ULONG r32(SDH *h, ULONG o)
{
	return ScsiPortReadRegisterUlong((PULONG) (h->bar + o));
}
static void w8(SDH *h, ULONG o, UCHAR v)
{
	ScsiPortWriteRegisterUchar(h->bar + o, v);
}
static void w16(SDH *h, ULONG o, USHORT v)
{
	ScsiPortWriteRegisterUshort((PUSHORT) (h->bar + o), v);
}
static void w32(SDH *h, ULONG o, ULONG v)
{
	ScsiPortWriteRegisterUlong((PULONG) (h->bar + o), v);
}

/* Ricoh: a reset only completes with the internal clock running, and a full
 * reset with no card in the slot does not come back (the controller stays
 * wedged until the next power-up). Both as Linux's sdhci-pci quirks; credit to
 * ages2001's MMCSDNT, whose comparison pointed us at the second one. */
static void ricoh_clock_on(SDH *h)
{
	int i;
	w16(h, R_CLOCK, (USHORT) (r16(h, R_CLOCK) | 1));
	for (i = 0; i < 2000 && !(r16(h, R_CLOCK) & 2); i++)   /* stable: up to 20 ms */
		ScsiPortStallExecution(10);
}

static void sd_reset(SDH *h, UCHAR what)
{
	int i;
	if (h->ricoh)
	{
		if ((what & RESET_ALL) && !(r32(h, R_STATE) & ST_CARD_IN))
			what = RESET_CMD | RESET_DAT;
		ricoh_clock_on(h);
	}
	w8(h, R_RESET, what);
	for (i = 0; i < 1000 && (r8(h, R_RESET) & what); i++)
		ScsiPortStallExecution(10);
}

/* the interrupt status/signal enables: after the controller's own reset too */
static void host_irqs(SDH *h)
{
	/* every status we look at is latched; signals only once Windows takes the interrupt */
	w16(h, R_NIE, 0xFFFF & ~0x0100);   /* not card interrupt (SDIO) */
	w16(h, R_EIE, 0xFFFF);
	w16(h, R_NSIG, h->irq_mode ? NI_XFER | NI_DMA | NI_INSERT | NI_REMOVE | NI_ERROR : 0);
	w16(h, R_ESIG, h->irq_mode ? 0xFFFF : 0);
}

/* the lines stay busy after a CMD/DAT reset (a transfer that never ended):
 * reset everything; the card is set up again on the next request */
static void host_recover(SDH *h)
{
	logf("kexsdhc: lines stuck (state %x): controller reset\n", r32(h, R_STATE));
	sd_reset(h, RESET_ALL);
	host_irqs(h);
	w16(h, R_NIS, (USHORT) ~(NI_INSERT | NI_REMOVE));
	w16(h, R_EIS, 0xFFFF);
	h->ready = 0;
}

/* SD clock: off (khz 0) or at most khz */
static void sd_clock(SDH *h, ULONG khz)
{
	USHORT c;
	ULONG div;
	int i;
	w16(h, R_CLOCK, 0);
	if (!khz)
		return;
	if (h->version >= 2)
	{
		/* 10-bit divider: base / (2 * div), div 0 = base */
		div = khz >= h->base_khz ? 0 : (h->base_khz + 2 * khz - 1) / (2 * khz);
		if (div > 0x3FF)
			div = 0x3FF;
		c = (USHORT) (((div & 0xFF) << 8) | ((div >> 8) & 3) << 6);
	}
	else
	{
		/* 8-bit field: base / (2 * field), a power of two; 0 = base */
		ULONG d = 1;
		while (d < 256 && h->base_khz / d > khz)
			d <<= 1;
		div = d / 2;
		c = (USHORT) (div << 8);
	}
	w16(h, R_CLOCK, c | 1);
	for (i = 0; i < 2000 && !(r16(h, R_CLOCK) & 2); i++)
		ScsiPortStallExecution(10);
	w16(h, R_CLOCK, c | 1 | 4);
}

/* ---- commands ------------------------------------------------------------------------- */
/* one command; waits for its response (and, for R1b, the end of busy). Data
 * commands return when the command is accepted; the data follows. 0 = done */
static int sd_cmd(SDH *h, UCHAR idx, ULONG arg, UCHAR flags)
{
	ULONG i, wait = ST_CMD_INHIBIT;
	USHORT st;
	if ((flags & CMD_DATA) || (flags & 3) == 3)
		wait |= ST_DAT_INHIBIT;
	for (i = 0; i < 100000 && (r32(h, R_STATE) & wait); i++)   /* up to 1 s: a write being programmed */
		ScsiPortStallExecution(10);
	if (r32(h, R_STATE) & wait)
	{
		logf("kexsdhc: CMD%u: lines busy (state %x)\n", idx, r32(h, R_STATE));
		sd_reset(h, RESET_CMD | RESET_DAT);
		if (r32(h, R_STATE) & wait)
			host_recover(h);
		return -1;
	}
	w16(h, R_NIS, NI_CMD | NI_XFER);
	w16(h, R_EIS, 0xFFFF);
	w32(h, R_ARG, arg);
	w16(h, R_CMD, (USHORT) ((idx << 8) | flags));
	for (i = 0; i < 100000; i++)   /* 1 s */
	{
		st = r16(h, R_NIS);
		if (st & NI_ERROR)
		{
			USHORT e = r16(h, R_EIS);
			w16(h, R_EIS, e);
			w16(h, R_NIS, NI_ERROR | NI_CMD);
			if (idx != 8 && idx != 55)   /* CMD8 and CMD55 fail on old cards and MMC */
				logf("kexsdhc: CMD%u: error %x\n", idx, e);
			sd_reset(h, RESET_CMD | ((flags & CMD_DATA) ? RESET_DAT : 0));
			return -1;
		}
		if (st & NI_CMD)
			break;
		ScsiPortStallExecution(10);
	}
	if (!(st & NI_CMD))
	{
		logf("kexsdhc: CMD%u: no response\n", idx);
		sd_reset(h, RESET_CMD);
		return -1;
	}
	w16(h, R_NIS, NI_CMD);
	if ((flags & 3) == 3 && !(flags & CMD_DATA))
	{
		/* busy: transfer complete when it ends */
		for (i = 0; i < 100000 && !(r16(h, R_NIS) & (NI_XFER | NI_ERROR)); i++)
			ScsiPortStallExecution(10);
		w16(h, R_NIS, NI_XFER);
	}
	return 0;
}

static int sd_acmd(SDH *h, UCHAR idx, ULONG arg, UCHAR flags)
{
	if (sd_cmd(h, 55, h->rca << 16, RSP_R1))
		return -1;
	return sd_cmd(h, idx, arg, flags);
}

/* bits [hi:lo] of a 136-bit response (CID, CSD): the controller keeps bits
 * 127..8 (no CRC) in RESP[0..3] as bits 119..0 */
static ULONG resp_bits(SDH *h, int hi, int lo)
{
	ULONG v = 0;
	int b;
	for (b = hi; b >= lo; b--)
	{
		int r = b - 8;
		ULONG w = r32(h, R_RESP + (r / 32) * 4);
		v = (v << 1) | ((w >> (r % 32)) & 1);
	}
	return v;
}

/* ---- setting a card up ---------------------------------------------------------------- */
/* power, 400 kHz, CMD0, CMD8, the first ACMD41. 1: ready now, 0: busy (ACMD41
 * again later), -1: no usable card */
static int card_begin(SDH *h)
{
	h->ready = 0;
	h->rca = 0;
	h->tries = 0;
	h->wide = 0;
	w8(h, R_HOSTCTL, 0);
	w8(h, R_POWER, 0);
	ScsiPortStallExecution(1000);
	w8(h, R_POWER, h->power);
	ScsiPortStallExecution(2000);
	sd_clock(h, 400);
	w8(h, R_TIMEOUT, 0x0E);
	ScsiPortStallExecution(1000);   /* 74 clocks */
	sd_cmd(h, 0, 0, RSP_NONE);
	/* CMD8: 2.7-3.6 V, check pattern AA; only version 2.00+ cards answer */
	h->v2 = sd_cmd(h, 8, 0x1AA, RSP_R1) == 0 && (r32(h, R_RESP) & 0xFFF) == 0x1AA;
	return 0;
}

/* one ACMD41: 1 ready, 0 still busy, -1 failed */
static int card_acmd41(SDH *h)
{
	ULONG ocr;
	if (sd_acmd(h, 41, 0x00FF8000u | (h->v2 ? 0x40000000u : 0), RSP_R3))
		return -1;
	ocr = r32(h, R_RESP);
	if (!(ocr & 0x80000000u))
		return 0;
	h->sdhc = h->v2 && (ocr & 0x40000000u);
	return 1;
}

/* identify, address, size, select, 4-bit, full speed */
static int card_finish(SDH *h)
{
	ULONG csd_v;
	int i;
	if (sd_cmd(h, 2, 0, RSP_R2))
		return -1;
	for (i = 0; i < 5; i++)
	{
		UCHAR c = (UCHAR) resp_bits(h, 103 - i * 8, 96 - i * 8);
		h->name[i] = (char) (c >= 32 && c < 127 ? c : ' ');
	}
	h->name[5] = 0;
	if (sd_cmd(h, 3, 0, RSP_R1))
		return -1;
	h->rca = r32(h, R_RESP) >> 16;
	if (sd_cmd(h, 9, h->rca << 16, RSP_R2))
		return -1;
	csd_v = resp_bits(h, 127, 126);
	if (csd_v == 1)
		h->blocks = (resp_bits(h, 69, 48) + 1) * 1024;
	else
	{
		ULONG c_size = resp_bits(h, 73, 62), mult = resp_bits(h, 49, 47), bl = resp_bits(h, 83, 80);
		h->blocks = (c_size + 1) << (mult + 2 + bl - 9);
	}
	if (sd_cmd(h, 7, h->rca << 16, RSP_R1B))
		return -1;
	if (sd_acmd(h, 6, 2, RSP_R1) == 0)
	{
		h->wide = 1;
		w8(h, R_HOSTCTL, (UCHAR) (r8(h, R_HOSTCTL) | 2));
	}
	if (!h->sdhc && sd_cmd(h, 16, 512, RSP_R1))
		return -1;
	sd_clock(h, 25000);
	h->ready = 1;
	h->changed = 1;
	logf("kexsdhc: card %s: %s, %u MB, %u-bit bus%s\n", h->name, h->sdhc ? "SDHC/SDXC" : "SD", h->blocks >> 11,
	     h->wide ? 4 : 1, (r32(h, R_STATE) & ST_WRITABLE) ? "" : ", write-protected");
	return 0;
}

/* all at once, stalling between ACMD41 tries: start-up only */
static int card_setup_now(SDH *h)
{
	int r;
	card_begin(h);
	while ((r = card_acmd41(h)) == 0 && ++h->tries < 100)
		ScsiPortStallExecution(10000);
	if (r != 1)
	{
		logf("kexsdhc: card did not come up (%s)\n", r ? "no answer to ACMD41: MMC or broken" : "busy");
		return -1;
	}
	return card_finish(h);
}

/* ---- the request flow (as kexnvme: NextRequest only from the outermost call) --------- */
static void set_sense(SDH *h, UCHAR key, UCHAR asc, UCHAR ascq)
{
	h->sense_key = key;
	h->asc = asc;
	h->ascq = ascq;
}

static void finish(SDH *h, PSCSI_REQUEST_BLOCK srb, UCHAR status)
{
	srb->SrbStatus = status;
	srb->ScsiStatus = status == SRB_STATUS_ERROR ? SCSISTAT_CHECK_CONDITION : SCSISTAT_GOOD;
	ScsiPortNotification(RequestComplete, h, srb);
	h->want_next = 1;
}

static void enter(SDH *h)
{
	h->depth++;
}

static void leave(SDH *h)
{
	if (h->depth == 1)
		while (h->want_next)
		{
			h->want_next = 0;
			ScsiPortNotification(NextRequest, h, NULL);
		}
	h->depth--;
}

static void fail_sense(SDH *h, PSCSI_REQUEST_BLOCK srb, UCHAR key, UCHAR asc)
{
	logf("kexsdhc: op %x: sense %x/%x\n", srb->Cdb[0], key, asc);
	set_sense(h, key, asc, 0);
	srb->DataTransferLength = 0;
	finish(h, srb, SRB_STATUS_ERROR);
}

static void reply(PSCSI_REQUEST_BLOCK srb, const void *data, ULONG len)
{
	if (len > srb->DataTransferLength)
		len = srb->DataTransferLength;
	memcpy(srb->DataBuffer, data, len);
	srb->DataTransferLength = len;
}

static void put_be32(UCHAR *p, ULONG v)
{
	p[0] = (UCHAR) (v >> 24);
	p[1] = (UCHAR) (v >> 16);
	p[2] = (UCHAR) (v >> 8);
	p[3] = (UCHAR) v;
}

static ULONG be32(const UCHAR *b)
{
	return ((ULONG) b[0] << 24) | ((ULONG) b[1] << 16) | ((ULONG) b[2] << 8) | b[3];
}

/* ---- data ------------------------------------------------------------------------------ */
static void xfer_done(SDH *h, PSCSI_REQUEST_BLOCK srb, ULONG count, int write, int ok)
{
	h->cur = NULL;
	if (!ok)
	{
		fail_sense(h, srb, SCSI_SENSE_MEDIUM_ERROR, write ? 0x0C : 0x11);
		return;
	}
	(void) write;
	srb->DataTransferLength = count * 512;
	finish(h, srb, SRB_STATUS_SUCCESS);
}

/* How data moves: straight to and from the request's physical pages (its
 * linear address is good only in the context of whoever asked, a DOS box's
 * buffer for one, not here or in the interrupt).
 *
 * - pieces (the usual case: every piece of the buffer a whole number of
 *   sectors): one SD command per physical piece, split so that none crosses
 *   a 512 KB SDMA boundary, so SDMA never has to stop;
 * - boundary (a buffer not sector-aligned in memory): one command, the SDMA
 *   boundary at 4 KB, and at each stop the next address, computed as Linux
 *   does rather than read back (QEMU's controller, at least, stops late on
 *   writes that start inside a page). */
#define SDMA_BOUNDARY (512u * 1024)

static void sdma_next(SDH *h)
{
	ULONG next;
	if (h->pieces)
	{
		/* not expected (no piece crosses a boundary): go on where it stopped */
		w32(h, R_SDMA, r32(h, R_SDMA));
		return;
	}
	/* where the stop is: the next 4 KB boundary after the last address given */
	next = (h->sdma_at & ~(PAGE - 1)) + PAGE;
	if (next - h->seg_pa[h->seg] >= h->seg_len[h->seg] && h->seg + 1 < h->nseg)
		next = h->seg_pa[++h->seg];
	h->sdma_at = next;
	w32(h, R_SDMA, next);
}

/* the next command of a transfer: all of it (boundary), or piece h->seg */
static int xfer_start(SDH *h)
{
	ULONG nblk, lba = h->cur_lba + h->cur_done, addr;
	USHORT xm;
	UCHAR cmd;
	int write = h->cur_write;
	if (h->pieces)
	{
		nblk = h->seg_len[h->seg] / 512;
		addr = h->seg_pa[h->seg];
		w16(h, R_BLKSIZE, (USHORT) (512 | (7 << 12)));   /* boundary 512 KB */
	}
	else
	{
		nblk = h->cur_count;
		addr = h->seg_pa[0];
		w16(h, R_BLKSIZE, 512);                          /* boundary 4 KB */
	}
	h->cur_now = nblk;
	h->sdma_at = addr;
	w32(h, R_SDMA, addr);
	w16(h, R_BLKCNT, (USHORT) nblk);
	xm = XM_DMA | (write ? 0 : XM_READ);
	if (nblk > 1)
		xm |= XM_BLKCNT | XM_ACMD12 | XM_MULTI;
	w16(h, R_XFER, xm);
	cmd = nblk > 1 ? (write ? 25 : 18) : (write ? 24 : 17);
	return sd_cmd(h, cmd, h->sdhc ? lba : lba * 512, RSP_R1 | CMD_DATA);
}

/* status bits of a transfer in flight: 1 all done, -1 failed, 0 not yet. A
 * finished piece starts the next one */
static int xfer_poll(SDH *h, USHORT st)
{
	if (st & NI_ERROR)
	{
		USHORT e = r16(h, R_EIS);
		logf("kexsdhc: data error %x\n", e);
		w16(h, R_EIS, e);
		w16(h, R_NIS, (USHORT) (st & (NI_ERROR | NI_XFER | NI_DMA)));
		sd_reset(h, RESET_CMD | RESET_DAT);
		return -1;
	}
	if (st & NI_DMA)
	{
		w16(h, R_NIS, NI_DMA);
		sdma_next(h);
	}
	if (st & NI_XFER)
	{
		w16(h, R_NIS, NI_XFER);
		h->cur_done += h->cur_now;
		if (h->pieces && h->cur_done < h->cur_count)
		{
			h->seg++;
			return xfer_start(h) ? -1 : 0;
		}
		return 1;
	}
	return 0;
}

static void rw(SDH *h, PSCSI_REQUEST_BLOCK srb, ULONG lba, ULONG count, int write)
{
	ULONG i;
	int r = 0;
	if (!count)
	{
		srb->DataTransferLength = 0;
		finish(h, srb, SRB_STATUS_SUCCESS);
		return;
	}
	if (lba >= h->blocks || count > h->blocks - lba)
	{
		fail_sense(h, srb, SCSI_SENSE_ILLEGAL_REQUEST, 0x21);
		return;
	}
	if (count > BLKS || count * 512 > srb->DataTransferLength)
	{
		fail_sense(h, srb, SCSI_SENSE_ILLEGAL_REQUEST, 0x24);
		return;
	}
	if (write && !(r32(h, R_STATE) & ST_WRITABLE))
	{
		fail_sense(h, srb, SCSI_SENSE_DATA_PROTECT, 0x27);
		return;
	}
	/* the buffer's physical pieces; split at 512 KB boundaries */
	{
		ULONG off = 0, n = count * 512, len, pa;
		const int max = (int) (sizeof(h->seg_pa) / sizeof(h->seg_pa[0]));
		h->nseg = 0;
		h->pieces = 1;
		while (off < n && h->nseg < max)
		{
			len = 0;
			pa = ScsiPortConvertPhysicalAddressToUlong(
			    ScsiPortGetPhysicalAddress(h, srb, (PUCHAR) srb->DataBuffer + off, &len));
			if (!len)
				break;
			if (len > n - off)
				len = n - off;
			if ((pa & (SDMA_BOUNDARY - 1)) + len > SDMA_BOUNDARY)
				len = SDMA_BOUNDARY - (pa & (SDMA_BOUNDARY - 1));
			if (len & 511)
				h->pieces = 0;
			h->seg_pa[h->nseg] = pa;
			h->seg_len[h->nseg++] = len;
			off += len;
		}
		if (off < n)
		{
			logf("kexsdhc: buffer pieces: %u of %u bytes\n", off, n);
			fail_sense(h, srb, SCSI_SENSE_HARDWARE_ERROR, 0x44);
			return;
		}
	}
	h->seg = 0;
	h->cur_lba = lba;
	h->cur_count = count;
	h->cur_done = 0;
	h->cur_write = write;
	if (xfer_start(h))
	{
		xfer_done(h, srb, count, write, 0);
		return;
	}
	if (h->irq_mode)
	{
		h->cur = srb;   /* finishes in the interrupt */
		return;
	}
	for (i = 0; i < 200000 && !(r = xfer_poll(h, r16(h, R_NIS))); i++)   /* 2 s */
		ScsiPortStallExecution(10);
	if (!r)
	{
		logf("kexsdhc: transfer timed out\n");
		sd_reset(h, RESET_CMD | RESET_DAT);
		if (r32(h, R_STATE) & (ST_CMD_INHIBIT | ST_DAT_INHIBIT))
			host_recover(h);
	}
	xfer_done(h, srb, count, write, r == 1);
}

/* ---- SCSI ------------------------------------------------------------------------------ */
static void scsi(SDH *h, PSCSI_REQUEST_BLOCK srb)
{
	UCHAR *cdb = srb->Cdb;
	UCHAR b[40];
	int wp = !(r32(h, R_STATE) & ST_WRITABLE);
	memset(b, 0, sizeof(b));
	switch (cdb[0])
	{
	case SCSIOP_TEST_UNIT_READY:
	case SCSIOP_START_STOP_UNIT:
	case SCSIOP_MEDIUM_REMOVAL:
	case SCSIOP_RESERVE_UNIT:
	case SCSIOP_RELEASE_UNIT:
	case SCSIOP_VERIFY:
	case SCSIOP_SEEK:
	case SCSIOP_REZERO_UNIT:
	case SCSIOP_SYNCHRONIZE_CACHE:
		srb->DataTransferLength = 0;
		finish(h, srb, SRB_STATUS_SUCCESS);
		return;
	case SCSIOP_READ_CAPACITY:
		put_be32(b, h->blocks - 1);
		put_be32(b + 4, 512);
		reply(srb, b, 8);
		finish(h, srb, SRB_STATUS_SUCCESS);
		return;
	case SCSIOP_MODE_SENSE:
		b[0] = 3;
		b[2] = (UCHAR) (wp ? 0x80 : 0);
		reply(srb, b, 4);
		finish(h, srb, SRB_STATUS_SUCCESS);
		return;
	case SCSIOP_MODE_SENSE10:
		b[1] = 6;
		b[3] = (UCHAR) (wp ? 0x80 : 0);
		reply(srb, b, 8);
		finish(h, srb, SRB_STATUS_SUCCESS);
		return;
	case SCSIOP_READ6:
	case SCSIOP_WRITE6:
		rw(h, srb, ((ULONG) (cdb[1] & 0x1f) << 16) | ((ULONG) cdb[2] << 8) | cdb[3], cdb[4] ? cdb[4] : 256,
		   cdb[0] == SCSIOP_WRITE6);
		return;
	case SCSIOP_READ:
	case SCSIOP_WRITE:
		rw(h, srb, be32(cdb + 2), ((ULONG) cdb[7] << 8) | cdb[8], cdb[0] == SCSIOP_WRITE);
		return;
	case SCSIOP_READ12:
	case SCSIOP_WRITE12:
		rw(h, srb, be32(cdb + 2), be32(cdb + 6), cdb[0] == SCSIOP_WRITE12);
		return;
	default:
		fail_sense(h, srb, SCSI_SENSE_ILLEGAL_REQUEST, 0x20);
		return;
	}
}

static void timer(PVOID ext);

/* is the card there and set up? Takes care of a card taken out or put in.
 * 1: go on with srb, 0: srb was answered or waits for the card */
static int card_ok(SDH *h, PSCSI_REQUEST_BLOCK srb)
{
	USHORT st = r16(h, R_NIS);
	int r;
	if (st & (NI_INSERT | NI_REMOVE))
	{
		w16(h, R_NIS, (USHORT) (st & (NI_INSERT | NI_REMOVE)));
		if (h->ready)
			logf("kexsdhc: card taken out\n");
		h->ready = 0;
	}
	if (!(r32(h, R_STATE) & ST_CARD_IN))
	{
		h->ready = 0;
		fail_sense(h, srb, SCSI_SENSE_NOT_READY, 0x3A);   /* no medium */
		return 0;
	}
	if (!h->ready)
	{
		if (!h->irq_mode)
		{
			if (card_setup_now(h))
			{
				fail_sense(h, srb, SCSI_SENSE_NOT_READY, 0x3A);
				return 0;
			}
		}
		else
		{
			/* ACMD41 on a timer; the request waits */
			card_begin(h);
			r = card_acmd41(h);
			if (r == 0)
			{
				h->initing = 1;
				h->pending = srb;
				ScsiPortNotification(RequestTimerCall, h, timer, 10000);
				return 0;
			}
			if (r < 0 || card_finish(h))
			{
				fail_sense(h, srb, SCSI_SENSE_NOT_READY, 0x3A);
				return 0;
			}
		}
	}
	if (h->changed)
	{
		/* a new card: Windows reads it afresh */
		h->changed = 0;
		fail_sense(h, srb, SCSI_SENSE_UNIT_ATTENTION, 0x28);
		return 0;
	}
	return 1;
}

static void execute(SDH *h, PSCSI_REQUEST_BLOCK srb)
{
#ifdef KEX_DEBUGCON
	static int nlog;
	if (nlog < 60)
	{
		nlog++;
		logf("kexsdhc: op %x len %u\n", srb->Cdb[0], srb->DataTransferLength);
	}
#endif
	UCHAR *cdb = srb->Cdb;
	UCHAR b[40];
	int i;
	if (srb->PathId != 0 || srb->TargetId != 0 || srb->Lun != 0)
	{
		finish(h, srb, SRB_STATUS_SELECTION_TIMEOUT);
		return;
	}
	memset(b, 0, sizeof(b));
	if (cdb[0] == SCSIOP_INQUIRY)
	{
		if (cdb[1] & 1)
		{
			fail_sense(h, srb, SCSI_SENSE_ILLEGAL_REQUEST, 0x24);
			return;
		}
		b[1] = 0x80;   /* removable */
		b[2] = 2;
		b[3] = 2;
		b[4] = 31;
		memcpy(b + 8, "SD      ", 8);
		memcpy(b + 16, "Card Reader     ", 16);
		memcpy(b + 32, "1.0 ", 4);
		reply(srb, b, 36);
		finish(h, srb, SRB_STATUS_SUCCESS);
		return;
	}
	if (cdb[0] == SCSIOP_REQUEST_SENSE)
	{
		b[0] = 0x70;
		b[2] = h->sense_key;
		b[7] = 10;
		b[12] = h->asc;
		b[13] = h->ascq;
		set_sense(h, 0, 0, 0);
		reply(srb, b, 18);
		finish(h, srb, SRB_STATUS_SUCCESS);
		return;
	}
	(void) i;
	if (card_ok(h, srb))
		scsi(h, srb);
}

static void timer(PVOID ext)
{
	SDH *h = (SDH *) ext;
	PSCSI_REQUEST_BLOCK srb = h->pending;
	int r;
	enter(h);
	if (h->initing && srb)
	{
		r = (r32(h, R_STATE) & ST_CARD_IN) ? card_acmd41(h) : -1;
		if (r == 0 && ++h->tries < 100)
			ScsiPortNotification(RequestTimerCall, h, timer, 10000);
		else
		{
			h->initing = 0;
			h->pending = NULL;
			if (r != 1 || card_finish(h))
			{
				logf("kexsdhc: card did not come up\n");
				fail_sense(h, srb, SCSI_SENSE_NOT_READY, 0x3A);
			}
			else
			{
				/* the card is new: this request gets UNIT ATTENTION */
				h->changed = 0;
				fail_sense(h, srb, SCSI_SENSE_UNIT_ATTENTION, 0x28);
			}
		}
	}
	leave(h);
}

static BOOLEAN NTAPI hw_startio(PVOID ext, PSCSI_REQUEST_BLOCK srb)
{
	SDH *h = (SDH *) ext;
	enter(h);
	switch (srb->Function)
	{
	case SRB_FUNCTION_EXECUTE_SCSI:
		execute(h, srb);
		break;
	case SRB_FUNCTION_SHUTDOWN:
	case SRB_FUNCTION_FLUSH:
	case SRB_FUNCTION_RESET_BUS:
	case SRB_FUNCTION_RESET_DEVICE:
		finish(h, srb, SRB_STATUS_SUCCESS);
		break;
	case SRB_FUNCTION_ABORT_COMMAND:
		finish(h, srb, SRB_STATUS_ABORT_FAILED);
		break;
	default:
		finish(h, srb, SRB_STATUS_INVALID_REQUEST);
		break;
	}
	leave(h);
	return TRUE;
}

static BOOLEAN NTAPI hw_interrupt(PVOID ext)
{
	SDH *h = (SDH *) ext;
	USHORT st;
	int r;
	if (!h->irq_mode)
		return FALSE;
	st = r16(h, R_NIS);
	if (st == 0xFFFF || !(st & (NI_XFER | NI_DMA | NI_ERROR | NI_INSERT | NI_REMOVE)))
		return FALSE;
	enter(h);
	if (st & (NI_INSERT | NI_REMOVE))
	{
		/* noted, not cleared: the next request sees it (card_ok) */
		w16(h, R_NSIG, (USHORT) (r16(h, R_NSIG) & ~(NI_INSERT | NI_REMOVE)));
		if (st & NI_REMOVE)
			h->ready = 0;
	}
	if (h->cur)
	{
		r = xfer_poll(h, st);
		if (r)
			xfer_done(h, h->cur, h->cur_count, h->cur_write, r == 1);
	}
	else if (st & (NI_XFER | NI_DMA | NI_ERROR))
	{
		/* nothing of ours in flight: clear it */
		w16(h, R_EIS, 0xFFFF);
		w16(h, R_NIS, (USHORT) (st & (NI_XFER | NI_DMA | NI_ERROR)));
	}
	leave(h);
	return TRUE;
}

static BOOLEAN NTAPI hw_reset(PVOID ext, ULONG path)
{
	SDH *h = (SDH *) ext;
	logf("kexsdhc: bus reset\n");
	h->cur = NULL;
	h->pending = NULL;
	h->initing = 0;
	sd_reset(h, RESET_CMD | RESET_DAT);
	if (r32(h, R_STATE) & (ST_CMD_INHIBIT | ST_DAT_INHIBIT))
		host_recover(h);
	ScsiPortCompleteRequest(h, (UCHAR) path, SP_UNTAGGED, SP_UNTAGGED, SRB_STATUS_BUS_RESET);
	ScsiPortNotification(NextRequest, h, NULL);
	return TRUE;
}

static BOOLEAN NTAPI hw_initialize(PVOID ext)
{
	SDH *h = (SDH *) ext;
	/* from here on Windows takes the interrupt: transfers complete there, and a
	 * card going in or out raises it (noted for the next request) */
	if (!h->no_irq)
	{
		h->irq_mode = 1;
		host_irqs(h);
	}
	logf("kexsdhc: %s\n", h->irq_mode ? "interrupts on" : "polled");
	return TRUE;
}

/* ---- finding the controller ---------------------------------------------------------- */
static int found_before;

static ULONG find_controller(SDH *h)
{
	ULONG bus, slot;
	int k = 0;
	for (bus = 0; bus < 16; bus++)
		for (slot = 0; slot < 256; slot++)
		{
			UCHAR cfg[0x44];
			ULONG bar, pcmd;
			int bi;
			PCI_SLOT_NUMBER sn;
			sn.u.AsULONG = 0;
			sn.u.bits.DeviceNumber = slot >> 3;
			sn.u.bits.FunctionNumber = slot & 7;
			if (ScsiPortGetBusData(h, PCIConfiguration, bus, sn.u.AsULONG, cfg, sizeof(cfg)) < sizeof(cfg) ||
			    *(PUSHORT) cfg == 0xffff || *(PUSHORT) cfg == 0)
				continue;
			/* SD host controller: standard (00) or with DMA (01); 02 is vendor-specific */
			if (cfg[0x0b] != 0x08 || cfg[0x0a] != 0x05 || cfg[0x09] > 1)
				continue;
			if (k++ != found_before)
				continue;
			found_before++;
			h->ven = *(PUSHORT) cfg;
			h->dev = *(PUSHORT) (cfg + 2);
			/* slot information: the first slot's BAR */
			bi = cfg[0x40] & 7;
			if (bi > 5)
				bi = 0;
			bar = *(PULONG) (cfg + 0x10 + bi * 4);
			logf("kexsdhc: SD host %x:%x at %u:%u.%u, interface %x, BAR%u %x\n", h->ven, h->dev, bus, slot >> 3,
			     slot & 7, cfg[0x09], bi, bar);
			if ((bar & 1) || !(bar & ~0xFFu))
			{
				logf("kexsdhc: no memory BAR\n");
				return 0;
			}
			pcmd = *(PUSHORT) (cfg + 4);
			if ((pcmd & 6) != 6)
			{
				pcmd |= 6;
				ScsiPortSetBusDataByOffset(h, PCIConfiguration, bus, sn.u.AsULONG, &pcmd, 4, 2);
			}
			return bar & ~0xFFu;
		}
	return 0;
}

static ULONG NTAPI hw_find(PVOID ext, PVOID ctx, PVOID bus, PCHAR args, PPORT_CONFIGURATION_INFORMATION ci,
                           PBOOLEAN again)
{
	SDH *h = (SDH *) ext;
	ULONG bar_pa, caps;
	PHYSICAL_ADDRESS p;
	(void) ctx;
	(void) bus;
	*again = FALSE;
	memset(h, 0, sizeof(*h));
	{
		/* AdapterSettings: POLL (no interrupts) */
		PCHAR a = args;
		for (; a && *a; a++)
			if ((a[0] | 0x20) == 'p' && (a[1] | 0x20) == 'o' && (a[2] | 0x20) == 'l' && (a[3] | 0x20) == 'l')
				h->no_irq = 1;
	}
	bar_pa = find_controller(h);
	if (!bar_pa)
		return SP_RETURN_NOT_FOUND;
	/* as on AHCI and NVMe: map the registers ourselves */
	p.QuadPart = bar_pa;
	h->bar = (PUCHAR) MmMapIoSpace(p, 0x100, MmNonCached);
	if (!h->bar)
		return SP_RETURN_ERROR;
	h->version = (UCHAR) (r16(h, R_VERSION) & 0xFF);
	caps = r32(h, R_CAPS);
	h->ricoh = h->ven == 0x1180;
	if (h->ricoh)
	{
		/* Ricoh: capabilities not to be trusted; 33 MHz, 3.3 V, SDMA */
		caps = (33u << 8) | (1u << 24) | (1u << 22);
		/* (and the clock has to run for a reset to work: sd_reset) */
	}
	h->base_khz = (h->version >= 2 ? (caps >> 8) & 0xFF : (caps >> 8) & 0x3F) * 1000;
	if (!h->base_khz)
		h->base_khz = 50000;   /* "get it elsewhere": the usual value */
	h->power = (UCHAR) ((caps & (1u << 24)) ? 0x0F : (caps & (1u << 25)) ? 0x0D : 0x0B);
	logf("kexsdhc: spec %u.00, caps %x, base clock %u kHz\n", h->version + 1, caps, h->base_khz);
	if (!(caps & (1u << 22)))
		logf("kexsdhc: caps say no SDMA; trying it anyway\n");
	sd_reset(h, RESET_ALL);
	host_irqs(h);
	w16(h, R_NIS, 0xFFFF);
	w16(h, R_EIS, 0xFFFF);
	if (r32(h, R_STATE) & ST_CARD_IN)
		card_setup_now(h);
	else
		logf("kexsdhc: no card\n");
	logf("kexsdhc: irq level %u vector %u\n", ci->BusInterruptLevel, ci->BusInterruptVector);
	if (!ci->BusInterruptLevel)
		h->no_irq = 1;
#ifdef KEX_TEST_POLL
	h->no_irq = 1;
#endif
	ci->MaximumTransferLength = MAX_XFER;
	ci->NumberOfPhysicalBreaks = MAX_XFER / PAGE;
	ci->ScatterGather = TRUE;
	ci->Master = TRUE;
	ci->Dma32BitAddresses = TRUE;
	ci->AlignmentMask = 3;
	ci->NumberOfBuses = 1;
	ci->InitiatorBusId[0] = 7;
	ci->MaximumNumberOfTargets = 1;
	ci->CachesData = FALSE;
	ci->InterruptMode = LevelSensitive;
	return SP_RETURN_FOUND;
}

ULONG NTAPI DriverEntry(PVOID drv, PVOID arg2)
{
	HW_INITIALIZATION_DATA hi;
	ULONG r;
	memset(&hi, 0, sizeof(hi));
	hi.HwInitializationDataSize = FIELD_OFFSET(HW_INITIALIZATION_DATA, HwAdapterControl);
	hi.AdapterInterfaceType = Isa;
	hi.HwInitialize = hw_initialize;
	hi.HwStartIo = hw_startio;
	hi.HwInterrupt = hw_interrupt;
	hi.HwFindAdapter = hw_find;
	hi.HwResetBus = hw_reset;
	hi.DeviceExtensionSize = sizeof(SDH);
	hi.NumberOfAccessRanges = 6;
	hi.MapBuffers = TRUE;
	hi.NeedPhysicalAddresses = TRUE;
	logf("kexsdhc: KernelExEx SD card reader driver\n");
	r = ScsiPortInitialize(drv, arg2, &hi, NULL);
	logf("kexsdhc: ScsiPortInitialize %x\n", r);
	return r;
}
