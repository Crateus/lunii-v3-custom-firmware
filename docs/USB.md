# USB mass storage — the bring-up story and the ground truth

Getting USB working was the single hardest part of this port, so this file
doubles as "what we found and how". If you only want the working recipe, jump to
[The recipe that works](#the-recipe-that-works).

## The dead ends (and why they failed)

We spent a long time assuming the wrong PHY:

1. **48 MHz derived from HSI.** USB full-speed needs a ±0.25 % clock; the HSI is
   ±1 %. We saw a bus reset (`USBRST`) but **never a single received packet**
   (`RXFLVL = 0`) — the line-state detector tolerates the error, the packet
   decoder does not.
2. **Static analysis of the firmware dump said "embedded FS PHY + CDC".** It was
   wrong: the HAL writes the USB PHY registers *indirectly*, so a static scan
   missed them.

The breakthrough came from **reading the original app live while it was actually
enumerating on the host.** `lsusb` showed `0483:a341 "Lunii"`, **480 Mbit/s =
USB 2.0 HIGH SPEED**, bulk endpoints of 512 bytes (512 is impossible on FS, which
caps bulk at 64). So the original does **high speed through the internal HS PHY**
(USBPHYC), not the embedded FS PHY.

## Ground truth (registers read on the enumerating original app)

- **Clock:** SYSCLK = PLL **96 MHz** from **HSE 25 MHz** (`PLLCFGR = 0x24403019`).
  The USB HS PHY clocks *itself* from HSE 25 MHz via its own PLL — **ck48/PLLSAI
  is not needed for HS** (`DCKCFGR2 = 0`).
- **USBPHYC @ `0x40017C00`:** `PLL1 = 0x0000000B` (PLL1EN, **PLL1SEL = 5 = 25 MHz**),
  `TUNE = 0x07`, `LDO = 0x07`.
- **Clock enables:** `OTGPHYCEN` (APB2ENR bit 31), `OTGHSEN` + `OTGHSULPIEN`
  (AHB1ENR bits 29/30).
- **OTG_HS @ `0x40040000`:** `GUSBCFG = 0x40002400` (**PHYSEL=0** internal HS PHY,
  **FDMOD=1** force device, **TRDT=9**); `DCFG` DSPD=00 (HS); `GAHBCFG = 0x01`
  (slave/FIFO mode, no DMA).
- **FIFO (4 KiB = 1024 words):** `GRXFSIZ = 0x200`, `DIEPTXF0 = 0x00800200`,
  `DIEPTXF1 = 0x01740280`. EP1 IN/OUT = bulk, MPS 512.

The decisive takeaway: **the hardware (PHY, cable, port) was always fine — every
failure was our firmware using the wrong PHY and clock.**

## The recipe that works

1. Switch the core to 96 MHz (HSE PLL) in place — this is safe even though we run
   XIP from QSPI, because the original app does the same switch. Reprogram SysTick
   reload for the new clock so `delay_ms` stays correct, and recompute SDMMC CLKDIV
   / TIM6 audio dividers for 96 MHz.
2. Enable clocks: `OTGPHYCEN`, `OTGHSEN`, `OTGHSULPIEN`.
3. Bring up USBPHYC: `TUNE = 0x07`, `PLL1 = (5<<1)` then set PLL1EN, wait for lock.
4. `GUSBCFG = (1<<30) | (9<<10)` (PHYSEL=0, FDMOD, TRDT=9); soft-reset the core
   (`GRSTCTL.CSRST`), then `GCCFG = 0x00A00000`.
5. `DCFG` with DSPD=0 (HS); program the HS FIFO layout above; bulk MPS 512.
6. Soft-connect (`DCTL.SDIS = 0`). **No data GPIOs** — the HS PHY has dedicated pins.

### The one bug that cost the most

Enumeration got all the way to `SET_ADDRESS` and then looped on resets — Linux
reported *"device not accepting address, error -71"*. Cause: we applied the new
address **too late** (in the `IEPINT` of the status-stage ZLP). Fix, the ST way:
write `DCFG.DAD` **immediately when the `SET_ADDRESS` SETUP arrives**, *then* send
the status ZLP. A circular log of SETUP packets (`addr<<8 | bRequest`) made it
obvious — nothing was ever addressed to the new address.

## MSC / SCSI layer

Bulk-Only Transport with a synchronous polling model: a complete CBW arrives on
EP1 OUT (via `RXFLVL`, pktsts=3), we execute the command (including its data
phase), send the CSW, then re-arm EP1 OUT. Implemented SCSI commands: `INQUIRY`,
`READ_CAPACITY(10)`, `READ(10)`, `WRITE(10)`, `REQUEST_SENSE`, `MODE_SENSE(6)`,
`TEST_UNIT_READY`, `PREVENT/ALLOW`, `START_STOP`, `SYNCHRONIZE_CACHE`.

`READ(10)`/`WRITE(10)` bridge straight to `sd_read_block`/`sd_write_block`. Writing
is gated by a compile flag: the main `Makefile` defines `-DMSC_WRITABLE`, so the
drive mounts **read/write**. Build without it to expose the card **read-only**
(`MODE_SENSE` reports write-protect) — a good idea if you want to be sure you can
never touch the card by accident.

Result: `lsblk` shows `sda 7.4G vfat LABEL=LUNII`, the kernel's `usb-storage`
driver attaches, and the card mounts like any USB stick.
