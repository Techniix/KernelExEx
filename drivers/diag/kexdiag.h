/*
 *  KernelExEx - KEXDIAG.VXD's interface (kexinfo and other diagnostics).
 *  Copyright (C) 2026, KernelExEx contributors. GPLv2.
 *
 *  Read only: physical memory in dwords, and PCI configuration space.
 */
#ifndef KEXDIAG_H
#define KEXDIAG_H

#define KEXDIAG_IOCTL_READ 0x4B580001u     /* in: kexdiag_read; out: count dwords */
#define KEXDIAG_IOCTL_PCICFG 0x4B580002u   /* in: kexdiag_pci; out: 1 dword */

struct kexdiag_read
{
	unsigned long phys;    /* dword aligned, below 4 GB */
	unsigned long count;   /* dwords, at most KEXDIAG_MAX */
};

struct kexdiag_pci
{
	unsigned long bus, dev, fn, reg;   /* reg dword aligned, < 256 */
};

#define KEXDIAG_MAX 4096

#endif
