/* Flasher 100% en RAM. Région code limitée à 124K pour laisser :
 *   0x20020000 = payload (posé par OpenOCD)
 *   0x2003FF00 = résultat, 0x2003FF08 = longueur */
ENTRY(Reset_Handler)

MEMORY
{
  RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 124K
}

_estack = 0x2001F000;

SECTIONS
{
  .isr_vector : { KEEP(*(.isr_vector)) } > RAM
  .text : { *(.text*) *(.rodata*) . = ALIGN(4); } > RAM
  _sidata = .;
  .data : { _sdata = .; *(.data*) . = ALIGN(4); _edata = .; } > RAM
  .bss : { _sbss = .; *(.bss*) *(COMMON) . = ALIGN(4); _ebss = .; } > RAM
}
