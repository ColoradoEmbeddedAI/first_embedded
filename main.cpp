/* main.cpp — STM32F4DISCOVERY bare-metal blink demo
 *
 * Part 1 (always): Green LED (PD12) blinks at 0.5 Hz — 1 s ON, 1 s OFF.
 * Part 2 (ENABLE_UART_TX): Prints a message over USART2 on each toggle.
 * Part 3 (ENABLE_UART_RX): Accepts "rate <ms>" commands via USART2 to change
 *         the blink period.  Works with picocom at 115200 8N1.
 *
 * Hardware (STM32F4DISCOVERY):
 *   LED  → PD12  (green, active high)
 *   UART → USART2: PA2 = TX, PA3 = RX, AF7
 *   Clock: HSI 16 MHz (reset default, no PLL)
 *   APB1 = 16 MHz  →  USART2 clock = 16 MHz
 *
 * Compile-time flags:
 *   -DENABLE_UART_TX   enables Part 2
 *   -DENABLE_UART_RX   enables Part 3 (also requires ENABLE_UART_TX)
 */

#include "stm32f407.h"
#include <stdint.h>
#ifdef ENABLE_UART_TX
#include <stdio.h>      /* snprintf from newlib-nano */
#endif

/* ── Constants ──────────────────────────────────────────────────────────── */
#define SYSCLK_HZ       16000000UL
#define SYSTICK_1MS     (SYSCLK_HZ / 1000U - 1U)   /* reload = 15999 */

/* BRR for 115200 baud, 16× oversampling (OVER8=0), APB1 = 16 MHz:
 *   USARTDIV = fCK / (16 × baud) = 16 000 000 / (16 × 115 200) = 8.680
 *   Mantissa = 8  (integer part)          → BRR[15:4]
 *   Fraction = round(0.680 × 16) = 11     → BRR[3:0]
 *   BRR = (8 << 4) | 11 = 0x8B
 *   Actual baud = 16 000 000 / (16 × 8.6875) = 115 108 (<0.1% error) */
#define USART2_BRR_VAL  ((8U << 4) | 11U)

#define LED_PIN         12U     /* PD12 = green LED */
#define UART_TX_PIN     2U      /* PA2  = USART2 TX, AF7 */
#define UART_RX_PIN     3U      /* PA3  = USART2 RX, AF7 */
#define UART_AF         7U

/* Default blink period: 2000 ms total → 0.5 Hz (half-period = 1000 ms) */
#define DEFAULT_PERIOD_MS       2000U
#define MIN_PERIOD_MS           200U
#define MAX_PERIOD_MS           20000U

/* ── Globals ────────────────────────────────────────────────────────────── */
static volatile uint32_t g_ticks = 0;          /* ms counter, set by SysTick ISR */
static volatile uint32_t g_half_period_ms = DEFAULT_PERIOD_MS / 2U;

/* ── SysTick interrupt handler ──────────────────────────────────────────── */
/* extern "C": this file is C++, and C++ mangles function names. The startup
 * code's vector table refers to the plain C name SysTick_Handler, so without
 * extern "C" this function would not replace the default handler. */
extern "C" void SysTick_Handler(void) {
    g_ticks++;
}

/* ── Peripheral init: SysTick ───────────────────────────────────────────── */
static void systick_init(void) {
    SYSTICK->LOAD = SYSTICK_1MS;
    SYSTICK->VAL  = 0;
    SYSTICK->CTRL = SYSTICK_CTRL_CLKSOURCE
                  | SYSTICK_CTRL_TICKINT
                  | SYSTICK_CTRL_ENABLE;
}

/* ── Peripheral init: LED ───────────────────────────────────────────────── */
static void led_init(void) {
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIODEN;
    (void)RCC->AHB1ENR;     /* read-back to ensure clock is on before access */

    GPIOD->MODER   &= ~(0x3U << (LED_PIN * 2));
    GPIOD->MODER   |=  (GPIO_MODER_OUTPUT << (LED_PIN * 2));
    GPIOD->OTYPER  &= ~(1U << LED_PIN);            /* push-pull */
    GPIOD->OSPEEDR &= ~(0x3U << (LED_PIN * 2));    /* low speed */
    GPIOD->PUPDR   &= ~(0x3U << (LED_PIN * 2));    /* no pull */
    GPIOD->BSRR = (1U << (LED_PIN + 16));          /* LED off */
}

static inline void led_on(void)     { GPIOD->BSRR = (1U << LED_PIN); }
static inline void led_off(void)    { GPIOD->BSRR = (1U << (LED_PIN + 16)); }

/* ── UART TX ─────────────────────────────────────────────────────────────
 * Compiled only when ENABLE_UART_TX is defined.
 * ─────────────────────────────────────────────────────────────────────── */
#ifdef ENABLE_UART_TX

static void uart_init(void) {
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
    RCC->APB1ENR |= RCC_APB1ENR_USART2EN;
    (void)RCC->APB1ENR;

    /* PA2 — TX: AF7, push-pull, high speed */
    GPIOA->MODER   &= ~(0x3U << (UART_TX_PIN * 2));
    GPIOA->MODER   |=  (GPIO_MODER_AF << (UART_TX_PIN * 2));
    GPIOA->OTYPER  &= ~(1U << UART_TX_PIN);
    GPIOA->OSPEEDR |=  (0x2U << (UART_TX_PIN * 2));
    GPIOA->AFR[0]  &= ~(0xFU << (UART_TX_PIN * 4));
    GPIOA->AFR[0]  |=  (UART_AF << (UART_TX_PIN * 4));

#ifdef ENABLE_UART_RX
    /* PA3 — RX: AF7, pull-up (idle high) */
    GPIOA->MODER  &= ~(0x3U << (UART_RX_PIN * 2));
    GPIOA->MODER  |=  (GPIO_MODER_AF << (UART_RX_PIN * 2));
    GPIOA->PUPDR  &= ~(0x3U << (UART_RX_PIN * 2));
    GPIOA->PUPDR  |=  (GPIO_PUPDR_PU << (UART_RX_PIN * 2));
    GPIOA->AFR[0] &= ~(0xFU << (UART_RX_PIN * 4));
    GPIOA->AFR[0] |=  (UART_AF << (UART_RX_PIN * 4));
#endif

    USART2->CR1 = 0;
    USART2->BRR = USART2_BRR_VAL;
    USART2->CR2 = 0;    /* 1 stop bit */
    USART2->CR3 = 0;    /* no flow control */
#ifdef ENABLE_UART_RX
    USART2->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;
#else
    USART2->CR1 = USART_CR1_UE | USART_CR1_TE;
#endif
}

static void uart_putchar(char c) {
    while (!(USART2->SR & USART_SR_TXE));
    USART2->DR = (uint8_t)c;
}

static void uart_puts(const char *s) {
    while (*s)
        uart_putchar(*s++);
    while (!(USART2->SR & USART_SR_TC));    /* wait until last byte shifted out */
}

#endif /* ENABLE_UART_TX */

/* ── UART RX command parser ──────────────────────────────────────────────
 * Compiled only when ENABLE_UART_RX is defined (implies ENABLE_UART_TX).
 *
 * Protocol (picocom-friendly):
 *   Send: "rate <period_ms>" + Enter
 *         period_ms = full blink cycle in ms (200–20000)
 *   Recv: "OK: period=2000ms\r\n"   or   "ERR: ...\r\n"
 *
 * Characters are echoed back; backspace (0x08 or 0x7F) is handled.
 * ─────────────────────────────────────────────────────────────────────── */
#ifdef ENABLE_UART_RX

static char    rx_buf[32];
static uint8_t rx_pos = 0;

static void parse_command(void) {
    const char *p = rx_buf;

    /* skip leading whitespace */
    while (*p == ' ') p++;

    /* match "rate " */
    if (p[0] == 'r' && p[1] == 'a' && p[2] == 't' && p[3] == 'e' && p[4] == ' ') {
        p += 5;
        while (*p == ' ') p++;

        uint32_t val = 0;
        if (*p < '0' || *p > '9') {
            uart_puts("\r\nERR: 'rate' needs a number\r\n> ");
            return;
        }
        while (*p >= '0' && *p <= '9')
            val = val * 10U + (uint32_t)(*p++ - '0');

        if (val < MIN_PERIOD_MS || val > MAX_PERIOD_MS) {
            char err[48];
            snprintf(err, sizeof(err), "\r\nERR: range %u-%u ms\r\n> ",
                     (unsigned)MIN_PERIOD_MS, (unsigned)MAX_PERIOD_MS);
            uart_puts(err);
            return;
        }

        g_half_period_ms = val / 2U;

        char ack[48];
        snprintf(ack, sizeof(ack), "\r\nOK: period=%lu ms\r\n> ", (unsigned long)val);
        uart_puts(ack);
    } else if (rx_buf[0] == '\0') {
        uart_puts("\r\n> ");   /* empty line — just re-print prompt */
    } else {
        uart_puts("\r\nERR: unknown command.  Try: rate 2000\r\n> ");
    }
}

static void uart_rx_poll(void) {
    if (!(USART2->SR & USART_SR_RXNE))
        return;

    char c = (char)(USART2->DR & 0xFFU);

    if (c == '\r' || c == '\n') {
        rx_buf[rx_pos] = '\0';
        rx_pos = 0;
        parse_command();
    } else if (c == '\b' || c == 127) {
        /* backspace / DEL */
        if (rx_pos > 0) {
            rx_pos--;
            uart_puts("\b \b");     /* erase character on terminal */
        }
    } else if (rx_pos < (uint8_t)(sizeof(rx_buf) - 1U)) {
        rx_buf[rx_pos++] = c;
        uart_putchar(c);            /* local echo */
    }
}

#endif /* ENABLE_UART_RX */

/* ── main ───────────────────────────────────────────────────────────────── */
int main(void) {
    systick_init();
    led_init();

#ifdef ENABLE_UART_TX
    uart_init();
    uart_puts("\r\n=== STM32F4DISCOVERY blink demo ===\r\n");
#ifdef ENABLE_UART_RX
    uart_puts("Type 'rate <period_ms>' + Enter to change blink speed.\r\n");
    uart_puts("  Example: rate 500   (2 Hz)\r\n");
    uart_puts("  Example: rate 2000  (0.5 Hz, default)\r\n");
    uart_puts("> ");
#endif
#endif

    uint32_t last_toggle = 0;
    uint8_t  led_state   = 0;

    while (1) {
        uint32_t now = g_ticks;

        if ((now - last_toggle) >= g_half_period_ms) {
            last_toggle = now;
            led_state ^= 1U;

            if (led_state) led_on(); else led_off();

#ifdef ENABLE_UART_TX
            char msg[64];
            snprintf(msg, sizeof(msg),
                     "\r\nblink: LED %-3s  period=%lu ms\r\n",
                     led_state ? "ON" : "OFF",
                     (unsigned long)(g_half_period_ms * 2U));
            uart_puts(msg);
#ifdef ENABLE_UART_RX
            uart_puts("> ");    /* restore prompt after blink message */
#endif
#endif
        }

#ifdef ENABLE_UART_RX
        uart_rx_poll();
#endif
    }
}
