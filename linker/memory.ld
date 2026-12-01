/* NUCLEO-L011K4 memory map (STM32L011K4), from the STM32CubeMX-generated STM32L011xx_FLASH.ld.
 * The one board-specific fragment: see default.ld for how the fragments fit together. An
 * application's own linker script may override the sizes below by assigning them again after
 * INCLUDE memory.ld. */

ENTRY(Reset_Handler)

MEMORY
{
  RAM   (xrw) : ORIGIN = 0x20000000, LENGTH = 2K
  FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 16K
}

/* Highest address of the user mode stack */
_estack = ORIGIN(RAM) + LENGTH(RAM);

/* 2 KiB in all: the stack gets what printf needs, the heap at least a little; _sbrk grows the
 * heap up to the stack's reserve, so it also gets whatever the data leaves. */
_Min_Heap_Size = 0x100;   /* required amount of heap */
_Min_Stack_Size = 0x300;  /* required amount of stack */
