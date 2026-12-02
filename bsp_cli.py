#!/usr/bin/env python3
"""lean-bsp entry point of the NUCLEO-L011K4 BSP, made of lean-bsp's board helpers (leanbsp.backends).

build compiles the vendor-generated board support (Core/, Drivers/), src/ and the application with
the arm-none-eabi toolchain named by CROSS_COMPILE (default: arm-none-eabi- from PATH), with the
CPU flags of bsp.toml, and links with linker/default.ld (or the application's own script). load
and run go through lean-hwbridge; the board is the usbman nickname in HWBRIDGE_BOARD, default
nucleo-l011.
"""

import json
import sys
from pathlib import Path

try:
    from leanbsp.backends import board, gcc
except ImportError:
    print(json.dumps({'status': 'error', 'message': 'this BSP needs a lean-bsp with leanbsp.backends: update lean-bsp'}))
    sys.exit(1)

ROOT = Path(__file__).resolve().parent

HAL = ['', 'cortex', 'dma', 'exti', 'flash', 'flash_ex', 'flash_ramfunc', 'gpio', 'pwr', 'pwr_ex', 'rcc', 'rcc_ex']
LL = ['gpio', 'rcc', 'usart']  # USART2 is on the LL drivers (nucleo-l011.ioc): the HAL's UART code does not fit
SOURCES = [
    *sorted((ROOT / 'Core' / 'Src').glob('*.c')),
    *(ROOT / 'Drivers' / 'STM32L0xx_HAL_Driver' / 'Src' / f'stm32l0xx_hal{"_" + m if m else ""}.c' for m in HAL),
    *(ROOT / 'Drivers' / 'STM32L0xx_HAL_Driver' / 'Src' / f'stm32l0xx_ll_{m}.c' for m in LL),
    *sorted((ROOT / 'src').glob('*.c')),
    ROOT / 'startup_stm32l011xx.s',
]
INCLUDE_DIRS = [
    ROOT / 'include',
    ROOT / 'Core' / 'Inc',
    ROOT / 'Drivers' / 'STM32L0xx_HAL_Driver' / 'Inc',
    ROOT / 'Drivers' / 'STM32L0xx_HAL_Driver' / 'Inc' / 'Legacy',
    ROOT / 'Drivers' / 'CMSIS' / 'Device' / 'ST' / 'STM32L0xx' / 'Include',
    ROOT / 'Drivers' / 'CMSIS' / 'Include',
]
# 2 KiB of RAM: room for 8 live blocks in the heap counter's table (bsp_heap.c), 64 bytes
DEFINES = ['USE_FULL_LL_DRIVER', 'USE_HAL_DRIVER', 'STM32L011xx', 'LEAN_BSP_HEAP_MAX_BLOCKS=8']

# The BSP's own sources (HAL, LL, CMSIS, src/) are built for size: 16 KiB of flash. The application's
# keep lean-bsp's -Og -g, or its own flags (contract 1.7).
BOARD_FLAGS = ['-Os']


def build(app: dict, target, bdir: Path) -> dict:
    return gcc.build(app, target, bdir, root=ROOT, sources=SOURCES, include_dirs=INCLUDE_DIRS, defines=DEFINES,
                     linker_script=ROOT / 'linker' / 'default.ld', link_flags=[f'-L{ROOT / "linker"}', *gcc.HEAP_WRAP_FLAGS],
                     board_flags=BOARD_FLAGS)


BOARD = board.Board(
    root=ROOT,
    title='NUCLEO-L011K4',
    flash_by_hand='STM32_Programmer_CLI --connect port=swd mode=UR --download {hex} -rst',
    run_by_hand='Press the RESET button (B1) and read the ST-LINK virtual COM port',
)

if __name__ == '__main__':
    sys.exit(board.main(BOARD, build))
