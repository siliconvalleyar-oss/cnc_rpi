/**
 * @file board.cpp
 * @brief HAL del LPC1769: PLL a 96 MHz, GPIO rápido, Timer0 y UART0.
 *
 * @details Se asume el cristal habitual de 12 MHz del LPC1769. El PLL0 se
 * configura con M=8 y N=1 (Fcco = 192 MHz) y P=1, dejando CCLK en 96 MHz y
 * PCLK en 24 MHz. El Timer0, con prescaler 23, entrega un contador de 1 µs.
 */

#include "board.hpp"

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <sys/stat.h>
#include <sys/types.h>

#include "lpc176x.h"

namespace {

constexpr uint32_t kCclkHz = 96000000u;
constexpr uint32_t kPclkHz = kCclkHz / 4u;

// Buffer de recepción llenado por la interrupción de UART0. Permite seguir
// escribiendo comandos mientras el intérprete está bloqueado en un movimiento
// largo o en G28.
constexpr uint16_t kRxSize = 256;
constexpr uint16_t kRxMask = kRxSize - 1;
volatile uint8_t g_rx_buffer[kRxSize];
volatile uint16_t g_rx_head = 0;
volatile uint16_t g_rx_tail = 0;
// Caracteres que se descartaron por estar el buffer lleno. Se cuenta dentro
// de la interrupción y se lee desde el bucle principal.
volatile uint32_t g_rx_dropped = 0;

void rx_push(uint8_t byte) {
    const uint16_t next = static_cast<uint16_t>((g_rx_head + 1u) & kRxMask);
    if (next != g_rx_tail) {
        g_rx_buffer[g_rx_head] = byte;
        g_rx_head = next;
    } else {
        ++g_rx_dropped;
    }
}

/** @brief Secuencia obligatoria de alimentación del PLL. */
void pll0_feed() {
    LPC_PLL0FEED = LPC_PLL_FEED1;
    LPC_PLL0FEED = LPC_PLL_FEED2;
}

/** @brief Configura el pin como GPIO de entrada con pull-up. */
void configure_input_pullup(board::Pin pin) {
    if (pin.port == 0) {
        LPC_PINSEL0 &= ~(3u << (pin.bit * 2u));
        LPC_PINMODE0 &= ~(3u << (pin.bit * 2u));  // 00 = pull-up
    } else if (pin.port == 2) {
        LPC_PINSEL4 &= ~(3u << (pin.bit * 2u));
        LPC_PINMODE4 &= ~(3u << (pin.bit * 2u));
    }
}

/** @brief Configura el pin como GPIO de salida. */
void configure_output(board::Pin pin) {
    if (pin.port == 0) {
        LPC_PINSEL0 &= ~(3u << (pin.bit * 2u));
    } else if (pin.port == 2) {
        LPC_PINSEL4 &= ~(3u << (pin.bit * 2u));
    }
    LPC_FIO_DIR(pin.port) |= (1u << pin.bit);
}

}  // namespace

/**
 * @brief Inicialización del reloj, llamada desde Reset_Handler.
 * @details Pasa de IRC (4 MHz) al oscilador principal y al PLL a 96 MHz.
 */
extern "C" void SystemInit(void) {
    LPC_SCS |= LPC_SCS_OSCEN;
    while ((LPC_SCS & LPC_SCS_OSCSTAT) == 0) {
    }

    LPC_CLKSRCSEL = 1;            // PLL desde el oscilador principal
    LPC_FLASHCFG = (4u << 12);    // 5 ciclos de acelerador para 96 MHz

    LPC_PLL0CFG = 7;              // M = 8, N = 1
    LPC_PLL0CON = 1;              // PLL0 enable
    pll0_feed();

    while ((LPC_PLL0STAT & LPC_PLL0STAT_PLOCK) == 0) {
    }

    LPC_PLL0CON = 3;              // PLL0 enable + connect
    pll0_feed();
    LPC_CCLKCFG = 0;              // P = 1 -> CCLK = 96 MHz
    LPC_PCLKSEL0 = 0;             // PCLK = CCLK / 4 = 24 MHz
}

namespace board {

void init() {
    LPC_PCONP |= LPC_PCONP_GPIO | LPC_PCONP_TIM0 | LPC_PCONP_UART0;

    // UART0 en P0.2 (TXD0) y P0.3 (RXD0), función 01.
    LPC_PINSEL0 = (LPC_PINSEL0 & ~0xF0u) | 0x50u;

    configure_output(PIN_STEP);
    configure_output(PIN_DIR);
    configure_output(PIN_EN);
    configure_input_pullup(PIN_SENSOR_RIGHT);
    configure_input_pullup(PIN_SENSOR_LEFT);

    // Driver desactivado (EN activo en bajo), STEP y DIR en bajo.
    LPC_FIO_CLR(0) = (1u << PIN_STEP.bit) | (1u << PIN_DIR.bit);
    LPC_FIO_SET(0) = (1u << PIN_EN.bit);

    // Timer0: contador libre de 1 µs.
    LPC_T0_TCR = 0;
    LPC_T0_PR = (kPclkHz / 1000000u) - 1u;
    LPC_T0_MCR = 0;
    LPC_T0_CTCR = 0;
    LPC_T0_IR = 0xFF;
    LPC_T0_TCR = 1;

    // UART0: 115200 8N1. PCLK 24 MHz / (16 * 115200) = 13.02 -> DL = 13.
    LPC_U0_LCR = 0x83;
    LPC_U0_DLL = kPclkHz / (16u * 115200u);
    LPC_U0_DLM = 0;
    LPC_U0_LCR = 0x03;
    LPC_U0_FCR = 0x07;

    // Recepción por interrupción: el FIFO de 16 B se vacía solo aunque el
    // bucle principal esté esperando entre pasos.
    LPC_U0_IER = LPC_U0_IER_RBR | LPC_U0_IER_RLS;
    LPC_NVIC_ISER0 = (1u << LPC_UART0_IRQN);
}

void write(Pin pin, bool high) {
    if (high) {
        LPC_FIO_SET(pin.port) = (1u << pin.bit);
    } else {
        LPC_FIO_CLR(pin.port) = (1u << pin.bit);
    }
}

bool read(Pin pin) {
    return (LPC_FIO_PIN(pin.port) & (1u << pin.bit)) != 0;
}

void delay_us(uint32_t us) {
    const uint32_t start = LPC_T0_TC;
    while ((LPC_T0_TC - start) < us) {
    }
}

void delay_ms(uint32_t ms) {
    while (ms-- > 0) {
        delay_us(1000);
    }
}

void console_putc(char c) {
    while ((LPC_U0_LSR & LPC_U0_LSR_THRE) == 0) {
    }
    LPC_U0_THR = static_cast<uint32_t>(static_cast<uint8_t>(c));
}

void console_write(const char* text, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        console_putc(text[i]);
    }
}

bool console_read_char(char* out) {
    if (g_rx_tail == g_rx_head) {
        return false;
    }
    *out = static_cast<char>(g_rx_buffer[g_rx_tail]);
    g_rx_tail = static_cast<uint16_t>((g_rx_tail + 1u) & kRxMask);
    return true;
}

uint32_t console_dropped_count() {
    // Lectura de 32 bits alineada: atómica en el Cortex-M3, no hace falta
    // desactivar la interrupción que la incrementa.
    return g_rx_dropped;
}

}  // namespace board

extern "C" void UART0_IRQHandler(void) {
    for (;;) {
        const uint32_t iir = LPC_U0_IIR;
        if (iir & LPC_U0_IIR_PENDING) {
            break;
        }
        const uint32_t cause = (iir >> 1) & 0x7u;
        if (cause == 0x2u || cause == 0x6u) {  // dato disponible o timeout
            while (LPC_U0_LSR & LPC_U0_LSR_RDR) {
                rx_push(static_cast<uint8_t>(LPC_U0_RBR & 0xFFu));
            }
        } else if (cause == 0x3u) {  // error de línea: leer LSR lo limpia
            (void)LPC_U0_LSR;
            while (LPC_U0_LSR & LPC_U0_LSR_RDR) {
                (void)LPC_U0_RBR;
            }
        } else {
            break;
        }
    }
}

// ============================================================================
// Retarget de newlib
// ============================================================================

extern "C" int _write(int, char* buf, int len) {
    board::console_write(buf, static_cast<size_t>(len));
    return len;
}

extern "C" int _isatty(int) {
    return 1;
}

extern "C" void* _sbrk(ptrdiff_t incr) {
    extern char _end;
    extern char _estack;
    static char* heap_end = nullptr;
    constexpr ptrdiff_t kStackReserve = 2048;

    if (heap_end == nullptr) {
        heap_end = &_end;
    }
    char* const limit = reinterpret_cast<char*>(
        reinterpret_cast<uintptr_t>(&_estack) -
        static_cast<uintptr_t>(kStackReserve));
    if (heap_end + incr > limit) {
        errno = ENOMEM;
        return reinterpret_cast<void*>(-1);
    }
    char* const previous = heap_end;
    heap_end += incr;
    return previous;
}

// Stubs de archivo: el firmware solo usa la consola, pero newlib los enlaza
// al usar printf.
extern "C" int _read(int, char*, int) {
    return 0;
}

extern "C" int _close(int) {
    return -1;
}

extern "C" off_t _lseek(int, off_t, int) {
    return 0;
}

extern "C" int _fstat(int, struct stat* status) {
    status->st_mode = S_IFCHR;
    return 0;
}

extern "C" int _getpid(void) {
    return 1;
}

extern "C" int _kill(int, int) {
    return -1;
}
