# kexsdhc.mpd: SD card readers

Built-in SD card readers on PCI: standard SD host controllers (PCI class
08 05, interface 00 or 01), such as Ricoh (the Latitude E6510's R5U822,
1180:E822), O2Micro, JMicron, Texas Instruments and Intel. SD (up to 2 GB),
SDHC and SDXC cards; not MMC cards, not SDIO.

Written from the SD Association's simplified specifications (SD Host
Controller 3.00, Physical Layer). Ricoh controllers report capabilities that
cannot be trusted: for them the driver uses a 33 MHz base clock, 3.3 V and
SDMA, the values Linux's sdhci-pci uses for these chips (facts, no code).

## How it works

An NT SCSI miniport for Windows 98's SCSIPORT.PDR, like kexnvme. The card is a
removable SCSI disk (target 0, 512-byte sectors); Windows' disk driver and
file systems sit on top, so a card is a drive letter like a USB stick.

- Card set-up: power, 400 kHz, CMD0, CMD8 (version 2 cards), ACMD41 until the
  card is ready (SDHC/SDXC: block addressing), CMD2 (name), CMD3 (address),
  CMD9 (size from the CSD), CMD7, ACMD6 (4-bit bus), CMD16 for old cards,
  then 25 MHz. ACMD41 can take up to a second: while Windows runs, the
  retries go on a 10 ms SCSIPORT timer and the request waits, so nothing
  spins with interrupts off. At start-up it is done in one go.
- Data: SDMA straight to the request's physical pages, one SD command per
  physical piece of the buffer (pieces split at 512 KB SDMA boundaries, so
  SDMA never has to stop): scatter/gather without ADMA, which Ricoh's
  controllers lack. Only a buffer whose pieces are not whole sectors (not
  sector-aligned in memory) is sent as one command with the SDMA boundary at
  4 KB, the driver computing each next address as Linux does.
  The buffer's linear address is never used: a DOS box's buffer is not mapped
  in the context the driver runs in (a first version copied through a bounce
  buffer and returned zeros or garbage for DOS-box copies). Boundary stops
  are avoided because QEMU 8.2 cannot resume them at all, and current QEMU
  stops late on writes that start inside a page. Multi-block transfers use
  Auto CMD12. Once Windows enables the interrupt, a transfer completes in it
  (the next piece starts there); before that it is waited for.
- A transfer that never ends leaves the data line busy; if a CMD/DAT reset
  does not clear it, the whole controller is reset and the card set up again.
- Card changes: the controller's latched insert/removal status is checked at
  each request. No card: NOT READY, medium not present. A new card answers
  its first request with UNIT ATTENTION (medium changed), so Windows reads
  it afresh. The write-protect switch gives DATA PROTECT on writes and the
  write-protect bit in MODE SENSE.
- Debug builds (KEX_DEBUGCON) write their messages to QEMU's debug console.
  `AdapterSettings` = `POLL` turns interrupts off.

## Testing

`tests/storage/sdtest.py`: QEMU's sdhci-pci with a 64 MB FAT16 card, the
driver installed with the Add New Hardware wizard, files copied off the card
and one written to it, everything compared on the host and the card checked
with fsck.fat. Passes on QEMU 8.2 and on QEMU master (2026-11-29):
14.8 MB read back identical, a 176 KB file written identical, file system
clean. Run it with `QEMU=/path/to/qemu-system-i386` for another QEMU.
