# Lunii v3 hardware — what's on the board

Everything here was measured on our own units with an ST-Link/OpenOCD (the MCU
has **no readout protection**, RDP level 0) and by disassembling the firmware we
dumped from our own device. Treat it as "what we found", not an official spec.

## MCU & memory map

- **STM32F730Z8T6**, Cortex-M7 r1p1, IDCODE `0x10006452` (DEV_ID `0x452`).
- 256 KiB SRAM, 64 KiB internal flash.
- Boots from **internal flash @ `0x08000000`** → Lunii bootloader (~48 KiB used),
  reset handler at `0x08007cf0`.
- Application lives in **external QUAD-SPI flash** (AT25SF161, 2 MiB) mapped
  **memory-mapped at `0x90000000`** and run execute-in-place (XIP).
  - Slot A (active) `0x90000000`–`0x90080000`
  - Slot B (staging) `0x90100000`–`0x90180000` — copied to A on OTA update.

### QUADSPI configuration (measured, must be cloned for a custom boot)

| Register | Address | Value | Notes |
|----------|---------|-------|-------|
| `QUADSPI_CR`  | `0xA0001000` | `0x00400F11` | EN, FTHRES=15, prescaler=0, SSHIFT |
| `QUADSPI_DCR` | `0xA0001004` | `0x00150000` | FSIZE=21 (4 MiB window), CSHT=0 |
| `QUADSPI_CCR` | `0xA0001014` | `0x0F20256B` | memory-mapped, instr `0x6B` (Fast Read Quad Output) |

QUADSPI pinout (from the bootloader's `HAL_QSPI_MspInit`):

| Signal | Pin | AF |
|--------|-----|----|
| CLK     | PB2 | AF9  |
| BK1_NCS | PB6 | AF10 |
| BK1_IO0 | PF8 | AF10 |
| BK1_IO1 | PF9 | AF10 |
| BK1_IO2 | PE2 | AF9  |
| BK1_IO3 | PF6 | AF9  |

## Clocks

- The **bootloader** leaves the core at **HSI 16 MHz** (no PLL).
- The **original app** switches to **PLL from a 25 MHz HSE crystal**:
  `PLLM=25, PLLN=192, PLLP=2, PLLQ=4` → **SYSCLK/HCLK = 96 MHz**, APB1=APB2=48 MHz.
  `PLLSAI` (N=192, P=4) provides a precise **48 MHz** for USB; `FLASH_ACR` latency = 3.
- Our firmware boots at 16 MHz and, **only when entering USB drive mode**, switches
  to 96 MHz in place (the QSPI prescaler is unchanged — the original app proves XIP
  survives the switch). See [USB.md](USB.md).

## Peripherals (pin map)

### Display — ILI9341 over SPI4 (320×240, RGB565)

| Signal | Pin | Notes |
|--------|-----|-------|
| SCK  | PE12 | AF5 |
| MOSI | PE14 | AF5 |
| DC   | PE11 | 0 = command, 1 = data |
| CS   | PE15 | active low |
| RST  | PE13 | low pulse ~50 ms |
| BL   | PE9  | backlight (TIM1) |
| AUX  | PE10 | enable? (unverified) |

Init needs command `0x11` (SLPOUT) before `0x29` (DISPON) or the panel stays
blank. MADCTL `0x40` (panel is wired RGB, not BGR).

### SD card — SDMMC2, 4-bit

| Signal | Pin | AF |
|--------|-----|----|
| CK  | PD6  | — |
| CMD | PD7  | — |
| D0  | PG9  | AF10 |
| D1  | PG10 | AF10 |
| D2  | PG11 | AF10 |
| D3  | PG12 | AF11 |

`SDMMC2EN` = APB2ENR bit 7; clock mux `DCKCFGR2` (offset `0x90`) bit 29
(`SDMMC2SEL`) = SYSCLK. CLKDIV is computed from the core clock at runtime, so the
same driver works at 16 MHz and 96 MHz. The card is a **FAT32 "superfloppy"**
(boot sector at LBA 0, no MBR) — mount `/dev/sdX` directly, not `sdX1`.

### Audio — internal DAC + DMA, PAM8019 amplifier

- **DAC channel 1 → PA4** (analog out) → PAM8019 amp → speaker.
- Fed by **DMA1 Stream 5, channel 7**, circular, triggered by **TIM6 TRGO**.
- Clocks: `DACEN` (APB1ENR bit 29), `DMA1EN` (AHB1ENR bit 21), TIM6.
- The amplifier is **always powered — there is no enable GPIO.** Just feed the DAC.
- WAV path: 16-bit PCM mono → 12-bit DAC (`sample>>4 + 0x800`) via `DAC_DHR12R1`
  (`0x40007408`). First sound after boot needs a DAC warm-up (hold mid-scale ~200 ms)
  or the cold amp swallows it.

### Buttons & wheel (all active-low, pull-up)

| Control | Pin | GPIO IDR |
|---------|-----|----------|
| OK    | PC13 | `0x40020810` |
| HOME  | PA2  | `0x40020010` |
| PAUSE | PC1  | `0x40020810` |
| Wheel A | PD10 | `0x40020C10` |
| Wheel B | PD12 | `0x40020C10` |

The wheel is a **quadrature rotary encoder** on PD10 (A) / PD12 (B): at rest
`(A,B)=(0,0)`, rotation walks `00→10→11→01`. Decoded in software with a 16-entry
quadrature table and a detent divider.

### Misc

- **VBUS sense = PB13** (input pull-down: 1 when USB power present).
- USB data uses the **internal HS PHY** (USBPHYC) — dedicated pins, not GPIO-muxed.
- ESP32 companion (WiFi) is an ESP-AT modem on **UART8 @ 115200** — not used by
  this firmware yet, but see the project notes for an upload-over-WiFi path.

## Boot chain (original)

```
reset → internal bootloader @0x08000000
      → init QUADSPI memory-mapped (CR/DCR/CCR above)
      → set VTOR = 0x90000000
      → jump to app reset vector (0x90024fd8) → app runs XIP from QSPI
```

Our firmware replaces only the QSPI app; the internal bootloader still runs first
and hands off to `0x90000000` exactly as before.
