ENTRY(_start)
SECTIONS {
  . = 1M;
  .text   : { KEEP(*(.multiboot)) *(.text*) }
  .rodata : { *(.rodata*) }
  .init_array : { __init_start = .; KEEP(*(SORT(.init_array*))) __init_end = .; }
  .data   : { *(.data*) }
  .bss    : { *(COMMON) *(.bss*) }
  /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note*) }
}
