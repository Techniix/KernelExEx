/*
 *  KernelExEx - KEXDIAG.VXD: read-only hardware access for diagnostics.
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 *
 *  A dynamic VxD that kexinfo opens with CreateFile("\\.\KEXDIAG.VXD") to
 *  read device registers and firmware tables a Win32 program cannot reach:
 *  physical memory in whole dwords (each 1 MB window mapped once and kept:
 *  _MapPhysToLinear mappings cannot be undone) and PCI configuration space.
 *  It writes nothing to any device. Which registers are read is the
 *  caller's choice: kexinfo reads only registers known to have no read side
 *  effects.
 */
#include "kexos.h"
#include "kexdiag.h"

/* ---- physical windows ---- */
#define WIN_SIZE 0x100000u
#define NWIN 16
static kx_u32 win_base[NWIN];
static volatile kx_u8 *win_lin[NWIN];
static int nwin;

static volatile kx_u8 *window(kx_u32 base)
{
	int i;
	for (i = 0; i < nwin; i++)
		if (win_base[i] == base)
			return win_lin[i];
	if (nwin == NWIN)
		return 0;
	win_lin[nwin] = (volatile kx_u8 *) kexos_mmio_map(base, 0, WIN_SIZE);
	if (!win_lin[nwin])
		return 0;
	win_base[nwin] = base;
	return win_lin[nwin++];
}

static int read_phys(kx_u32 phys, kx_u32 count, kx_u32 *out)
{
	kx_u32 i;
	if ((phys & 3) || count > KEXDIAG_MAX)
		return 87;
	for (i = 0; i < count; i++)
	{
		kx_u32 a = phys + i * 4;
		volatile kx_u8 *w;
		if (a < phys)
			return 87;   /* past 4 GB */
		w = window(a & ~(WIN_SIZE - 1));
		if (!w)
			return 8;
		out[i] = *(volatile kx_u32 *) (w + (a & (WIN_SIZE - 1)));
	}
	return 0;
}

/* ---- PCI configuration (mechanism 1) ---- */
static __inline void outl(kx_u16 port, kx_u32 v)
{
	__asm__ __volatile__("outl %0, %1" : : "a"(v), "Nd"(port));
}

static __inline kx_u32 inl(kx_u16 port)
{
	kx_u32 v;
	__asm__ __volatile__("inl %1, %0" : "=a"(v) : "Nd"(port));
	return v;
}

static kx_u32 pci_cfg(kx_u32 bus, kx_u32 dev, kx_u32 fn, kx_u32 reg)
{
	kx_u32 f = kexos_irq_save(), v;
	outl(0xCF8, 0x80000000u | (bus << 16) | (dev << 11) | (fn << 8) | (reg & 0xFC));
	v = inl(0xCFC);
	kexos_irq_restore(f);
	return v;
}

/* ---- IOCTLs ---- */
typedef struct
{
	kx_u32 Internal1, VMHandle, Internal2, dwIoControlCode, lpvInBuffer, cbInBuffer, lpvOutBuffer, cbOutBuffer,
	    lpcbBytesReturned, lpoOverlapped, hDevice, tagProcess;
} DIOCPARAMS;

static kx_u32 ioctl(DIOCPARAMS *p)
{
	kx_u32 n = 0, r;
	switch (p->dwIoControlCode)
	{
	case 0:
	case (kx_u32) -1:
		return 0;
	case KEXDIAG_IOCTL_READ:
	{
		const struct kexdiag_read *q = (const struct kexdiag_read *) p->lpvInBuffer;
		if (p->cbInBuffer < sizeof(*q) || p->cbOutBuffer < q->count * 4)
			return 122;
		r = (kx_u32) read_phys(q->phys, q->count, (kx_u32 *) p->lpvOutBuffer);
		if (r)
			return r;
		n = q->count * 4;
		break;
	}
	case KEXDIAG_IOCTL_PCICFG:
	{
		const struct kexdiag_pci *q = (const struct kexdiag_pci *) p->lpvInBuffer;
		if (p->cbInBuffer < sizeof(*q) || p->cbOutBuffer < 4)
			return 122;
		if (q->bus > 255 || q->dev > 31 || q->fn > 7 || q->reg > 252)
			return 87;
		*(kx_u32 *) p->lpvOutBuffer = pci_cfg(q->bus, q->dev, q->fn, q->reg);
		n = 4;
		break;
	}
	default:
		return 50;
	}
	if (p->lpcbBytesReturned)
		*(kx_u32 *) p->lpcbBytesReturned = n;
	return 0;
}

#define SYS_DYNAMIC_DEVICE_INIT 0x1B
#define SYS_DYNAMIC_DEVICE_EXIT 0x1C
#define W32_DEVICEIOCONTROL 0x23

__attribute__((used)) kx_u32 __stdcall kexdiag_dispatch(kx_u32 msg, kx_u32 ebx, kx_u32 ecx, kx_u32 edx, kx_u32 esi,
                                                        kx_u32 edi)
{
	(void) ebx;
	(void) ecx;
	(void) edx;
	(void) edi;
	/* 0: success (KEXDIAG_CTRL turns it into carry clear); W32_DEVICEIOCONTROL
	   returns its error code instead */
	switch (msg)
	{
	case W32_DEVICEIOCONTROL:
		return ioctl((DIOCPARAMS *) esi);
	case SYS_DYNAMIC_DEVICE_EXIT:
		return 1;   /* refused: its mappings cannot be undone, so it stays */
	case SYS_DYNAMIC_DEVICE_INIT:
	default:
		return 0;
	}
}

__attribute__((naked)) void KEXDIAG_CTRL(void)
{
	__asm__("pushl %eax\n\t"
	        "pushl %edi\n\t"
	        "pushl %esi\n\t"
	        "pushl %edx\n\t"
	        "pushl %ecx\n\t"
	        "pushl %ebx\n\t"
	        "pushl %eax\n\t"
	        "call _kexdiag_dispatch@24\n\t"
	        "popl %ecx\n\t"
	        "cmpl $0x23, %ecx\n\t"
	        "je 1f\n\t"
	        "cmpl $1, %eax\n\t"
	        "cmc\n\t"
	        "ret\n"
	        "1:\n\t"
	        "clc\n\t"
	        "ret");
}

struct VxD_Desc_Block
{
	kx_u32 DDB_Next;
	kx_u16 DDB_SDK_Version, DDB_Req_Device_Number;
	kx_u8 DDB_Dev_Major_Version, DDB_Dev_Minor_Version;
	kx_u16 DDB_Flags;
	kx_u8 DDB_Name[8];
	kx_u32 DDB_Init_Order, DDB_Control_Proc, DDB_V86_API_Proc, DDB_PM_API_Proc, DDB_V86_API_CSIP, DDB_PM_API_CSIP,
	    DDB_Reference_Data, DDB_Service_Table_Ptr, DDB_Service_Table_Size, DDB_Win32_Service_Table, DDB_Prev, DDB_Size,
	    DDB_Reserved1, DDB_Reserved2, DDB_Reserved3;
};

struct VxD_Desc_Block KEXDIAG_DDB = {
	0, 0x030A, 0x0000, 1, 0, 0,
	{ 'K', 'E', 'X', 'D', 'I', 'A', 'G', ' ' }, 0x80000000u, (kx_u32) KEXDIAG_CTRL, 0, 0,
	0, 0, 0, 0, 0, 0, 0x50726576, sizeof(struct VxD_Desc_Block),
	0x52737631, 0x52737632, 0x52737633,
};
