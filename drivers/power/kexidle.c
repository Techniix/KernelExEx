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
#define KEXIDLE_IOCTL_PSTATE_INFO 0x4B490002u   /* out: struct kexidle_pstate */
#define KEXIDLE_IOCTL_PSTATE_SET 0x4B490003u    /* in: ratio (kx_u32) */

/* ---- SpeedStep (Enhanced Intel SpeedStep, Intel SDM vol. 3 ch. 14) ----
 * Windows 98 never changes the CPU's performance state, so a laptop runs at full clock
 * (and heat) all the time. kexidle.exe measures the load and asks for a ratio here.
 * Only on processors whose MSRs we know: Intel family 6 from Nehalem on (MSR_PLATFORM_INFO
 * 0xCE: maximum non-turbo ratio 15:8, minimum ratio 47:40), with EIST in CPUID, and never
 * under a hypervisor (an emulator may not have these MSRs: a #GP here is fatal). Their
 * TSC runs at a constant rate, so programs timing with RDTSC are not affected. */
struct kexidle_pstate
{
	kx_u32 supported, min_ratio, max_ratio, cur_ratio, bus_mhz;
	kx_u32 turbo;      /* Turbo Boost available: asking for max_ratio + 1 engages it */
	kx_u32 temp_c;     /* core temperature, degrees C (0: not known) */
};

static struct kexidle_pstate ps;
static int ps_checked, dts;   /* dts: digital thermal sensor (CPUID.6 EAX bit 0) */

static void cpuid(kx_u32 leaf, kx_u32 *a, kx_u32 *b, kx_u32 *c, kx_u32 *d)
{
	__asm__ __volatile__("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(leaf), "c"(0));
}

static void rdmsr(kx_u32 msr, kx_u32 *lo, kx_u32 *hi)
{
	__asm__ __volatile__("rdmsr" : "=a"(*lo), "=d"(*hi) : "c"(msr));
}

static void wrmsr(kx_u32 msr, kx_u32 lo, kx_u32 hi)
{
	__asm__ __volatile__("wrmsr" : : "a"(lo), "d"(hi), "c"(msr) : "memory");
}

static int known_model(kx_u32 model)
{
	/* Nehalem, Westmere (Arrandale/Clarkdale 0x25), Sandy/Ivy Bridge, Haswell, Broadwell,
	 * Skylake and later client parts */
	static const kx_u8 m[] = { 0x1A, 0x1E, 0x1F, 0x2E, 0x25, 0x2C, 0x2F, 0x2A, 0x2D, 0x3A, 0x3E, 0x3C, 0x3F,
		                   0x45, 0x46, 0x3D, 0x47, 0x4F, 0x56, 0x4E, 0x5E, 0x8E, 0x9E, 0xA5, 0xA6 };
	unsigned i;
	for (i = 0; i < sizeof(m); i++)
		if (m[i] == model)
			return 1;
	return 0;
}

static void ps_probe(void)
{
	kx_u32 a, b, c, d, lo, hi, model;
	if (ps_checked)
		return;
	ps_checked = 1;
	cpuid(0, &a, &b, &c, &d);
	if (b != 0x756E6547 || d != 0x49656E69 || c != 0x6C65746E || a < 1)   /* GenuineIntel */
		return;
	cpuid(1, &a, &b, &c, &d);
	model = ((a >> 4) & 0xF) | ((a >> 12) & 0xF0);
	if (((a >> 8) & 0xF) != 6 || !known_model(model) || !(c & (1u << 7)) || (c & (1u << 31)))
		return;   /* not family 6, unknown model, no EIST, or a hypervisor */
	rdmsr(0xCE, &lo, &hi);
	ps.max_ratio = (lo >> 8) & 0xFF;
	ps.min_ratio = (hi >> 8) & 0xFF;
	if (!ps.max_ratio || !ps.min_ratio || ps.min_ratio > ps.max_ratio)
		return;
	rdmsr(0x1A0, &lo, &hi);   /* IA32_MISC_ENABLE: EIST enable (16), its lock (20) */
	if (!(lo & (1u << 16)))
	{
		if (lo & (1u << 20))
			return;   /* the BIOS switched it off and locked it */
		wrmsr(0x1A0, lo | (1u << 16), hi);
	}
	/* Turbo Boost: CPUID.6 EAX bit 1, and not disabled in IA32_MISC_ENABLE (bit 38) */
	cpuid(6, &a, &b, &c, &d);
	rdmsr(0x1A0, &lo, &hi);
	ps.turbo = (a & 2) && !(hi & (1u << 6));
	dts = a & 1;
	ps.bus_mhz = model == 0x1A || model == 0x1E || model == 0x1F || model == 0x2E || model == 0x25 ||
	                     model == 0x2C || model == 0x2F
	                 ? 133
	                 : 100;
	ps.supported = 1;
}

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
	case KEXIDLE_IOCTL_PSTATE_INFO:
	{
		kx_u32 lo, hi;
		ps_probe();
		if (ps.supported)
		{
			kx_u32 tj;
			rdmsr(0x198, &lo, &hi);   /* IA32_PERF_STATUS: current ratio 15:8 */
			ps.cur_ratio = (lo >> 8) & 0xFF;
			/* IA32_THERM_STATUS: degrees below TjMax (22:16) when valid (31); TjMax from
			 * MSR_TEMPERATURE_TARGET 23:16 (Nehalem on) */
			ps.temp_c = 0;
			if (dts)
			{
				rdmsr(0x1A2, &lo, &hi);
				tj = (lo >> 16) & 0xFF;
				rdmsr(0x19C, &lo, &hi);
				if ((lo & 0x80000000u) && tj)
					ps.temp_c = tj - ((lo >> 16) & 0x7F);
			}
		}
		if (!p->lpvOutBuffer || p->cbOutBuffer < sizeof(ps))
			return 122;   /* ERROR_INSUFFICIENT_BUFFER */
		*(struct kexidle_pstate *) p->lpvOutBuffer = ps;
		if (p->lpcbBytesReturned)
			*(kx_u32 *) p->lpcbBytesReturned = sizeof(ps);
		return 0;
	}
	case KEXIDLE_IOCTL_PSTATE_SET:
	{
		kx_u32 r, lo, hi;
		ps_probe();
		if (!ps.supported || !p->lpvInBuffer || p->cbInBuffer < 4)
			return 50;   /* ERROR_NOT_SUPPORTED */
		r = *(kx_u32 *) p->lpvInBuffer;
		if (r < ps.min_ratio)
			r = ps.min_ratio;
		if (r > ps.max_ratio + (ps.turbo ? 1 : 0))
			r = ps.max_ratio + (ps.turbo ? 1 : 0);   /* above the maximum: Turbo Boost */
		rdmsr(0x199, &lo, &hi);   /* IA32_PERF_CTL: target ratio 15:8 */
		wrmsr(0x199, (lo & ~0xFF00u) | (r << 8), hi);
		return 0;
	}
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
