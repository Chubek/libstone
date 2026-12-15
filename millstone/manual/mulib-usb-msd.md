# USB mass storage (`mulib-usb-msd.h`)

Define `MULIB_IMPL_USB` and `MULIB_IMPL_USB_MSD` once. Implements Bulk-Only
Transport (BOT), not UASP. The application supplies a claimed storage interface,
Bulk IN/OUT endpoint addresses, and LUN. `mulib_msd_command` serializes a 31-byte
CBW, executes the optional data stage, checks the 13-byte CSW signature, tag,
residue and status. A failed SCSI command has a distinct status. A transport or
phase error marks the session recovery-required; `mulib_msd_recover` performs
class reset followed by clearing both endpoint halts. A stalled status read is
retried once after clearing halt. Data-stage stalls with unreported partial
counts may conservatively require recovery; Windows may report stalls as generic
I/O errors. Timeouts apply per stage, not to the total transaction.

`mulib_msd_max_lun`, `mulib_msd_inquiry`, `mulib_msd_capacity10`, and
`mulib_msd_read10` provide common read-only operations. READ CAPACITY(10) last
LBA 0xffffffff means use READ CAPACITY(16), which is not supplied as a helper.
Generic CDB transactions can be destructive; do not use them against mounted
or OS-managed disks. There is no partition/filesystem layer, write helper,
automatic SCSI REQUEST SENSE or device authentication. Use only a device you
own and have explicitly reserved for raw access. Mock BOT tests exercise real
packet encoding and recovery transitions, not a physical storage device.

Reference: https://www.usb.org/document-library/mass-storage-bulk-only-10
