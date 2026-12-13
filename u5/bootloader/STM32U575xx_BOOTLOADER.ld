ENTRY(Reset_Handler)

MEMORY
{
  ROM (rx)  : ORIGIN = 0x08000000, LENGTH = 128K
  RAM (xrw) : ORIGIN = 0x20000000, LENGTH = 64K
}

_estack = ORIGIN(RAM) + LENGTH(RAM);
_Min_Heap_Size = 0x000;
_Min_Stack_Size = 0x800;

ASSERT(ORIGIN(ROM) == 0x08000000, "U5 bootloader origin changed")
ASSERT(LENGTH(ROM) == 128K, "U5 bootloader partition changed")
ASSERT(ORIGIN(ROM) + LENGTH(ROM) <= 0x08020000, "U5 bootloader overlaps Primary")

PHDRS
{
  flash PT_LOAD FLAGS(5);
  ram_init PT_LOAD FLAGS(6);
  ram_zero PT_LOAD FLAGS(6);
}

SECTIONS
{
  .isr_vector :
  {
    . = ALIGN(8);
    KEEP(*(.isr_vector))
    . = ALIGN(8);
  } >ROM :flash

  .text :
  {
    . = ALIGN(8);
    *(.text .text*)
    *(.glue_7 .glue_7t)
    *(.eh_frame)
    KEEP(*(.init))
    KEEP(*(.fini))
    . = ALIGN(8);
    _etext = .;
  } >ROM :flash

  .rodata :
  {
    . = ALIGN(8);
    *(.rodata .rodata*)
    . = ALIGN(8);
  } >ROM :flash

  .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } >ROM :flash
  .ARM :
  {
    __exidx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
  } >ROM :flash

  .preinit_array :
  {
    PROVIDE_HIDDEN(__preinit_array_start = .);
    KEEP(*(.preinit_array*))
    PROVIDE_HIDDEN(__preinit_array_end = .);
  } >ROM :flash
  .init_array :
  {
    PROVIDE_HIDDEN(__init_array_start = .);
    KEEP(*(SORT(.init_array.*)))
    KEEP(*(.init_array*))
    PROVIDE_HIDDEN(__init_array_end = .);
  } >ROM :flash
  .fini_array :
  {
    PROVIDE_HIDDEN(__fini_array_start = .);
    KEEP(*(SORT(.fini_array.*)))
    KEEP(*(.fini_array*))
    PROVIDE_HIDDEN(__fini_array_end = .);
  } >ROM :flash

  _sidata = LOADADDR(.data);
  .data :
  {
    . = ALIGN(8);
    _sdata = .;
    *(.data .data*)
    . = ALIGN(8);
    _edata = .;
  } >RAM AT>ROM :ram_init

  .bss (NOLOAD) :
  {
    . = ALIGN(8);
    _sbss = .;
    *(.bss .bss* COMMON)
    . = ALIGN(8);
    _ebss = .;
  } >RAM :ram_zero

  ._user_heap_stack (NOLOAD) :
  {
    . = ALIGN(8);
    end = .;
    _end = .;
    . = . + _Min_Heap_Size;
    . = . + _Min_Stack_Size;
    . = ALIGN(8);
  } >RAM :ram_zero

  /DISCARD/ : { *(.note.GNU-stack) }
}
