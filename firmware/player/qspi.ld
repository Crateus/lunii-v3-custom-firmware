/* fw-player : exécution en place (XIP) depuis la QSPI mappée @0x90000000.
 * Le bootloader custom mappe la QSPI puis saute ici (SP/Reset lus à 0x90000000). */
ENTRY(Reset_Handler)

MEMORY
{
  QSPI (rx)  : ORIGIN = 0x90000000, LENGTH = 8M      /* code + rodata + assets XIP */
  RAM  (rwx) : ORIGIN = 0x20000000, LENGTH = 192K    /* data + bss + pile */
}

_estack = 0x2003FE00;   /* pile sous la zone de signature 0x2003FF00 */

SECTIONS
{
  .isr_vector : { KEEP(*(.isr_vector)) } > QSPI

  .text : {
    *(.text*)
    *(.rodata*)
    . = ALIGN(4);
  } > QSPI

  _sidata = LOADADDR(.data);
  .data : {
    _sdata = .;
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } > RAM AT > QSPI

  .bss : {
    _sbss = .;
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
  } > RAM
}
