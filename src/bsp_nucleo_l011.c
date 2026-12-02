/* NUCLEO-L011K4: the lean-bsp contract on top of the STM32L0 HAL.
 *
 * The vendor-generated main() (Core/Src/main.c) brings the board up: 32 MHz from HSI16 through the
 * PLL, the LED pin and USART2, the ST-LINK virtual COM port. Its USER CODE 2 section then calls
 * bsp_init() and the application. The part has 16 KiB of flash and 2 KiB of RAM, which shapes
 * what follows: nothing here uses newlib's stdio, which only an application that calls it then
 * links (about 2.4 KiB of flash, 500 bytes of RAM), USART2 is on the LL drivers, the BSP's
 * sources are built for size and the heap-counter table is small (bsp_cli.py). */
#include "main.h"
#include "bsp_api.h"
#include "bsp_board.h"

static const bsp_capabilities_t capabilities = {
    .board_name = "nucleo-l011",
    .n_uarts = 1,
    .n_leds = 1,
    .n_buttons = 0,
    .has_cycle_counter = true,
    .n_nvm_regions = 0,
    .nvm_regions = NULL,
};

const bsp_capabilities_t *bsp_get_capabilities(void) { return &capabilities; }

/* ---- the application hooks' defaults ---- */

__attribute__((weak)) void app_init(void) {}

__attribute__((weak)) void app_tick(uint32_t tick_ms) { (void)tick_ms; }

__attribute__((weak)) void app_on_fault(uint32_t reason, uintptr_t pc) {
    (void)reason;
    (void)pc;
}

__attribute__((weak)) void app_on_exit(int code) { (void)code; }  /* main() then parks the CPU */

/* ---- faults ----
 * The Cortex-M0+ has one fault exception, HardFault, and it is this file's, not CubeMX's
 * ("Generate IRQ handler" unticked in nucleo-l011.ioc): a handler in C cannot find the frame the
 * core stacked. The frame is on the main or the process stack, as bit 2 of EXC_RETURN (lr) says,
 * and its word 6 is the address of the faulting instruction. ARMv6-M has no IT blocks, hence the
 * branches. The NMI stays CubeMX's. */

void __attribute__((used, noreturn)) bsp_fault_stacked(const uint32_t *frame) {
    app_on_fault(APP_FAULT_HARD, frame[6]);
    for (;;) {
    }
}

void __attribute__((naked)) HardFault_Handler(void) {
    __asm volatile(
        "movs r0, #4\n\t"
        "mov r1, lr\n\t"
        "tst r0, r1\n\t"
        "bne 1f\n\t"
        "mrs r0, msp\n\t"
        "b 2f\n"
        "1:\n\t"
        "mrs r0, psp\n"
        "2:\n\t"
        "ldr r1, =bsp_fault_stacked\n\t"
        "bx r1\n\t"
        ".ltorg\n");
}

/* ---- time: a 32-bit cycle counter made of two 16-bit timers ----
 * The Cortex-M0+ has no DWT cycle counter. TIM2 counts the timer clock, which is HCLK with this
 * board's clock configuration (APB1 and APB2 prescalers 1): one tick per CPU cycle. Each of its
 * overflows is its trigger output, which TIM21 counts as its external clock (TIM21's ITR0 is
 * TIM2: RM0377, Table 81). TIM21 then holds the upper 16 bits. Nothing needs an interrupt, so the
 * count goes on with interrupts masked. */

static void cycle_counter_start(void) {
    __HAL_RCC_TIM2_CLK_ENABLE();
    __HAL_RCC_TIM21_CLK_ENABLE();
    TIM21->SMCR = (0u << TIM_SMCR_TS_Pos) | (7u << TIM_SMCR_SMS_Pos);  /* ITR0 (TIM2), external clock mode 1 */
    TIM21->ARR = 0xFFFFu;
    TIM21->CNT = 0;
    TIM21->CR1 = TIM_CR1_CEN;
    TIM2->CR2 = 2u << TIM_CR2_MMS_Pos;  /* the update event is the trigger output */
    TIM2->PSC = 0;
    TIM2->ARR = 0xFFFFu;
    TIM2->EGR = TIM_EGR_UG;             /* loads PSC; the update it makes counts one in TIM21 */
    TIM2->CNT = 0;
    TIM21->CNT = 0;
    TIM2->CR1 = TIM_CR1_CEN;
}

/* TIM21 counts an overflow of TIM2 a few cycles after it: a low half below the guard may belong
 * to an overflow TIM21 has not counted yet, so it is read again (at most guard cycles later). */
#define CYCLE_GUARD 32u

uint32_t bsp_cycle_count(void) {
    for (;;) {
        const uint32_t high = TIM21->CNT;
        const uint32_t low = TIM2->CNT;
        if (low >= CYCLE_GUARD && TIM21->CNT == high) return (high << 16) | low;
    }
}

uint32_t bsp_cpu_freq_hz(void) { return SystemCoreClock; }

/* On the cycle counter rather than HAL_Delay: works with interrupts masked, and is bounded. */
void bsp_delay_ms(uint32_t ms) {
    const uint32_t per_ms = SystemCoreClock / 1000u;
    while (ms--) {
        const uint32_t start = bsp_cycle_count();
        while (bsp_cycle_count() - start < per_ms) {
        }
    }
}

void bsp_init(void) {
    cycle_counter_start();
    bsp_heap_usage_reset();
}

/* ---- UART 0: USART2, the ST-LINK virtual COM port; stdin and stdout too ----
 * USART2 is on ST's LL drivers (nucleo-l011.ioc), not the HAL: the HAL's UART code is 1.7 KiB
 * and pulls in libgcc's 64-bit division, half a KiB, for its baud-rate computation. */

/* Returns once the last byte has left the shift register, as HAL_UART_Transmit did: what is
 * printed just before bsp_reset() is not cut. Bounded by the baud rate. */
void bsp_uart_tx(unsigned port, const void *buf, size_t len) {
    if (port != 0) return;
    const uint8_t *p = buf;
    while (len--) {
        while (!LL_USART_IsActiveFlag_TXE(USART2)) {
        }
        LL_USART_TransmitData8(USART2, *p++);
    }
    while (!LL_USART_IsActiveFlag_TC(USART2)) {
    }
}

/* Polled: what arrives while nobody calls this can overrun the one-byte data register. */
size_t bsp_uart_rx(unsigned port, void *buf, size_t len) {
    if (port != 0) return 0;
    if (LL_USART_IsActiveFlag_ORE(USART2)) LL_USART_ClearFlag_ORE(USART2);
    uint8_t *p = buf;
    size_t n = 0;
    while (n < len && LL_USART_IsActiveFlag_RXNE(USART2)) p[n++] = LL_USART_ReceiveData8(USART2);
    return n;
}

/* newlib's stdout and stdin, overriding the weak ones of Core/Src/syscalls.c. On its first use a
 * stream asks the heap for a buffer of BUFSIZ (1 KiB); with the default heap, smaller than that,
 * newlib makes it unbuffered instead. */
int _write(int file, char *ptr, int len) {
    (void)file;
    if (len > 0) bsp_uart_tx(0, ptr, (size_t)len);
    return len;
}

int _read(int file, char *ptr, int len) {
    (void)file;
    if (len <= 0) return 0;
    size_t n;
    while ((n = bsp_uart_rx(0, ptr, (size_t)len)) == 0) {
    }
    return (int)n;
}

/* ---- the LED (LD3, green); the board has no user button: B1 is its reset ---- */

void bsp_led_set(unsigned id, bool on) {
    if (id != 0) return;
    HAL_GPIO_WritePin(LD3_GPIO_Port, LD3_Pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

bool bsp_button_get(unsigned id) {
    (void)id;
    return false;
}

void bsp_reset(void) { NVIC_SystemReset(); }

/* The flash has no cache to clear: its prefetch and read buffers stay as the HAL leaves them. */
void bsp_clear_caches(void) {}
