# lean-bsp-nucleo-l011

The [lean-bsp](https://github.com/sebastien-riou/lean-bsp) BSP for the ST NUCLEO-L011K4 board
(STM32L011K4, Cortex-M0+, 16 KiB of flash, 2 KiB of RAM). Any lean-bsp application small enough
builds and runs on it:

````
lbsp build-load-run --bsp nucleo-l011 --until 'hello-world done' --timeout 60
````

## What it needs

- The arm-none-eabi toolchain. `CROSS_COMPILE` selects it, e.g.
  `CROSS_COMPILE=/opt/toolchains/arm-none-eabi-gcc/xpack-arm-none-eabi-gcc-14.2.1-1.1/bin/arm-none-eabi-`;
  without it, `arm-none-eabi-gcc` is taken from `PATH`.
- For `load` and `run`, [lean-hwbridge](https://github.com/sebastien-riou/lean-hwbridge) serving the
  board: `hwbridge` on `PATH`, or the command in `HWBRIDGE` (e.g. `HWBRIDGE="python3 -m hwbridge"`).
  The board is its usbman nickname, `HWBRIDGE_BOARD`, by default `nucleo-l011`. Without a bridge,
  `load` prints the STM32CubeProgrammer command to flash the board by hand.

## How the contract maps to the board

| Primitive | On NUCLEO-L011K4 |
|---|---|
| UART 0 (and `printf`, `stdin`) | USART2, the ST-LINK virtual COM port (PA2 TX, PA15 RX), 115200 8N1, on ST's LL drivers rather than the HAL, whose UART code would take 1.7 KiB of flash and pull in libgcc's 64-bit division (half a KiB more). `bsp_uart_tx()` returns once the last byte has left the shift register. Reception is polled: bytes arriving while nobody reads can overrun. The BSP itself uses no stdio, so an application that does not call it links none of it. One that does gets newlib's: on first use a stream asks the heap for a 1 KiB buffer, and with the default heap, smaller than that, newlib writes it unbuffered instead |
| LEDs | 0 is the green LED (LD3, PB3) |
| Button | none: the board's only push-button, B1, is its reset |
| CPU clock | 32 MHz, HSI16 through the PLL (×4, ÷2), one flash wait state, as the STM32CubeMX project configures it |
| Cycle counter, CPU frequency | the Cortex-M0+ has no DWT cycle counter: TIM2 counts the CPU clock (APB prescalers 1) and each of its overflows clocks TIM21, which holds the upper 16 bits (TIM21's internal trigger 0 is TIM2, RM0377 Table 81). No interrupt is involved, so it counts with interrupts masked. A reading taken just after TIM2 wrapped is taken again, until TIM21 has counted the wrap |
| Delay | busy loop on the cycle counter: works with interrupts masked |
| Cache clear | not offered: the flash has no cache; `bsp_clear_caches()` does nothing |
| Heap usage | lean-bsp's heap counter (contract 1.4), `src/bsp_heap.c`: the bytes requested from `malloc`, `calloc` and `realloc` and not freed yet, at most since the last reset. Its table holds 8 live blocks (`LEAN_BSP_HEAP_MAX_BLOCKS`, in `bsp_cli.py`): beyond that, `bsp_heap_usage()` says it does not know. The heap itself is newlib's, grown by `_sbrk` (`Core/Src/sysmem.c`) up to the stack's reserve |
| Application's compiler flags (contract 1.7) | `cflags` from the application (`app.toml`), on its own sources only, after the BSP's (`-Og -g`, the target's, the warnings and the section flags: lean-bsp's `gcc` build), so that they win. The BSP's own sources (vendor code and `src/`) are built with `-Os` on top (`BOARD_FLAGS` in `bsp_cli.py`), for the flash; the application's are not |
| 64-bit cycle count (contract 1.8) | not offered |
| Part numbers (contract 1.5) | `bsp.toml` names the MCU as the STM32CubeMX project (`Mcu.CPN`) and ST's board manual (UM1956) do: STM32L011K4T6. Declared only |
| Reset | `NVIC_SystemReset()` |
| Cycle timer (contract 1.1) | not offered |
| `app_tick` | from `SysTick_Handler`, every millisecond |
| `app_on_fault` | from the HardFault handler, the Cortex-M0+'s one fault exception, `pc` the address of the faulting instruction (the PC the core stacked) |
| `app_on_exit` | default does nothing: `main()` then parks the CPU |
| Flash/NVM | not yet (the part also has 512 bytes of data EEPROM) |

## Memory

| | Size | Holds |
|---|---|---|
| Flash | 16 KiB | the image. hello-world takes 11.6 KiB of it, HAL bring-up and newlib's `printf` included; an application that writes through `bsp_uart_tx` alone and calls no stdio, 4.9 KiB, of which the BSP about 4.4 KiB (the HAL's clock setup, 2.1 KiB, is the largest part) |
| RAM | 2 KiB | data and bss, then the heap up to the stack's reserve of 768 bytes (`linker/memory.ld`). hello-world's data and bss take 556 bytes, most of them newlib's stdio state; without stdio, 60 bytes |

hello-world's heap check asks for 1000 bytes, more than the heap its stdio leaves (about 720 bytes),
so its report on this board reads `heap: malloc(1000) failed`. An application that needs more heap
can lower `_Min_Stack_Size` in its own linker script, at the risk of a stack overflow nothing
detects: the stack then grows into the heap.

## Layout

The board support is an STM32CubeMX project (`nucleo-l011.ioc`), made with STM32CubeMX 6.18.1 for
this board (STM32Cube FW_L0 V1.12.4, Makefile toolchain), with the LL drivers for USART2 and the HAL
for the rest (Project Manager, Advanced Settings), and kept regeneration-safe: lean-bsp code
is only in `USER CODE` sections of the generated files (the glue in `main()` and `app_tick` in
`stm32l0xx_it.c`) and in files CubeMX does not generate. The HardFault handler is
`src/bsp_nucleo_l011.c`'s ("Generate IRQ handler" unticked in the `.ioc`): a handler in C cannot
find the frame the core stacked.

- `Core/`, `Drivers/`, `startup_stm32l011xx.s`: the vendor-generated bring-up (HAL, LL and CMSIS; device
  headers for this part only), as STM32CubeMX copies it from STM32Cube FW_L0 V1.12.4.
- `src/bsp_nucleo_l011.c`: the primitives, `bsp_init()` and the default application hooks.
- `include/bsp_api.h`: the contract header, identical to lean-bsp's canonical copy (`lbsp check` verifies it).
- `linker/`: `memory.ld` (this board's memory map), and the Cortex-M `sections_head/data/tail.ld` and
  `default.ld`, identical to the other Cortex-M lean-bsp BSPs'. An application needing its own
  sections copies `default.ld`.
- `bsp.toml`, `bsp_cli.py`: what lean-bsp reads and runs. `bsp_cli.py` is this board's data on top of lean-bsp's
  board helpers (`leanbsp.backends`), which lean-bsp runs it with.

To change the board support itself in STM32CubeMX, open `nucleo-l011.ioc`; lean-bsp code survives
regeneration.
