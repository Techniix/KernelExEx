/*
 *  KernelExEx - KEXIDLE.VXD: lets the CPU rest when Windows has nothing to do.
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 *
 *  Windows 95 and 98 (without ACPI power management) never halt the CPU when idle:
 *  their idle loop spins, so a laptop runs hot and drains its battery, and an
 *  emulator uses a whole host core. HLT is a privileged instruction, so the usual
 *  fix (Rain, Waterfall, CpuIdle, AmnHLT) is a ring-0 helper called from a thread
 *  that runs only when nothing else wants the CPU. This is that, our own: kexidle.exe
 *  runs a THREAD_PRIORITY_IDLE thread that calls KEXIDLE_IOCTL_HALT in a loop; the
 *  VxD halts the CPU until the next interrupt (the timer at the latest), with
 *  interrupts enabled.
 */
typedef unsigned int kx_u32;
typedef unsigned short kx_u16;
typedef unsigned char kx_u8;

#define KEXIDLE_IOCTL_HALT 0x4B490001u

typedef struct
{
	kx_u32 Internal1, VMHandle, Internal2, dwIoControlCode, lpvInBuffer, cbInBuffer, lpvOutBuffer, cbOutBuffer,
	    lpcbBytesReturned, lpoOverlapped, hDevice, tagProcess;
} DIOCPARAMS;

static kx_u32 n_halts;

static kx_u32 ioctl(DIOCPARAMS *p)
{
	switch (p->dwIoControlCode)
	{
	case 0:
	case (kx_u32) -1:
		return 0;
	case KEXIDLE_IOCTL_HALT:
		n_halts++;
		__asm__ __volatile__("sti\n\thlt" : : : "memory");
		if (p->lpvOutBuffer && p->cbOutBuffer >= 4)
		{
			*(kx_u32 *) p->lpvOutBuffer = n_halts;
			if (p->lpcbBytesReturned)
				*(kx_u32 *) p->lpcbBytesReturned = 4;
		}
		return 0;
	default:
		return 50;
	}
}

#define SYS_DYNAMIC_DEVICE_INIT 0x1B
#define SYS_DYNAMIC_DEVICE_EXIT 0x1C
#define W32_DEVICEIOCONTROL 0x23

__attribute__((used)) kx_u32 __stdcall kexidle_dispatch(kx_u32 msg, kx_u32 ebx, kx_u32 ecx, kx_u32 edx, kx_u32 esi,
                                                        kx_u32 edi)
{
	(void) ebx;
	(void) ecx;
	(void) edx;
	(void) edi;
	/* 0: success (KEXIDLE_CTRL turns it into carry clear); W32_DEVICEIOCONTROL
	   returns its error code instead */
	if (msg == W32_DEVICEIOCONTROL)
		return ioctl((DIOCPARAMS *) esi);
	return 0;   /* init, exit (nothing to undo) and the rest */
}

__attribute__((naked)) void KEXIDLE_CTRL(void)
{
	__asm__("pushl %eax\n\t"
	        "pushl %edi\n\t"
	        "pushl %esi\n\t"
	        "pushl %edx\n\t"
	        "pushl %ecx\n\t"
	        "pushl %ebx\n\t"
	        "pushl %eax\n\t"
	        "call _kexidle_dispatch@24\n\t"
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

struct VxD_Desc_Block KEXIDLE_DDB = {
	0, 0x030A, 0x0000, 1, 0, 0,
	{ 'K', 'E', 'X', 'I', 'D', 'L', 'E', ' ' }, 0x80000000u, (kx_u32) KEXIDLE_CTRL, 0, 0,
	0, 0, 0, 0, 0, 0, 0x50726576, sizeof(struct VxD_Desc_Block),
	0x52737631, 0x52737632, 0x52737633,
};
