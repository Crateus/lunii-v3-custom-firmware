/* Variante d'exécution 100% RAM (comme le flasher) pour le test USB :
 * aucune dépendance QSPI -> on peut changer HCLK (PLL) sans risquer l'XIP.
 * Lancé par le ST-Link : image chargée @0x20000000, MSP/PC mis à la main. */
ENTRY(Reset_Handler)

MEMORY
{
  RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 240K
}

_estack = 0x2003FE00;   /* pile sous la zone de signature 0x2003FF00 */

SECTIONS
{
  .isr_vector : { KEEP(*(.isr_vector)) } > RAM

  .text : {
    *(.text*)
    *(.rodata*)
    . = ALIGN(4);
  } > RAM

  _sidata = LOADADDR(.data);
  .data : {
    _sdata = .;
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } > RAM

  .bss : {
    _sbss = .;
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
  } > RAM
}
