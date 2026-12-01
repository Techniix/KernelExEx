/* kexehci.sys: the isochronous scheduler's structures (ehci_iso.c). GPLv2. */
#define NITD 512
#define ITD_ACTIVE 0x80000000u
#define ITD_ERRMASK 0x70000000u   /* buffer error, babble, transaction error */
#define ITD_IOC 0x00008000u

typedef struct
{
	volatile ULONG next, tr[8], pg[7], pghi[7];   /* pghi: 64-bit controllers read these */
	ULONG pad[9];
} ITDHW;   /* 128 bytes */

/* the same 128-byte slot as an siTD: a full-speed packet split by a hub's TT (EHCI 3.4) */
typedef struct
{
	volatile ULONG next, caps, sched, state, bp0, bp1, back, bphi[2];
	ULONG pad[23];
} SITDHW;
#define SITD_ACTIVE 0x80u
#define SITD_ERRMASK 0x7cu   /* ERR, buffer error, babble, transaction error, missed microframe */

typedef struct
{
	int next;        /* free list, or the next iTD of the same transfer */
	int sitd;        /* this slot is an siTD (pkt[0] its packet, req its length) */
	USHORT req;
	int fnext;       /* the next of our iTDs in the same frame list entry */
	ULONG frame;     /* full frame number */
	short pkt[8];    /* packet index per microframe, -1 none */
	int linked;
} ITDSW;

