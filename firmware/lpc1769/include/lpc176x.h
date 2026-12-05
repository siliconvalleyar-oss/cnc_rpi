/**
 * @file lpc176x.h
 * @brief Registros mínimos del NXP LPC1769 usados por este firmware.
 *
 * @details No se depende de CMSIS ni de mbed: solo direcciones del manual
 * UM10360 (System Control, GPIO rápido, UART0, Timer0).
 */

#ifndef LPC176X_H
#define LPC176X_H

#include <cstdint>

#define LPC_REG32(addr) (*reinterpret_cast<volatile uint32_t*>(addr))

// ============================================================================
// System Control (UM10360, capítulo 4)
// ============================================================================
#define LPC_SC_BASE 0x400FC000u
#define LPC_FLASHCFG LPC_REG32(LPC_SC_BASE + 0x000)
#define LPC_PLL0CON LPC_REG32(LPC_SC_BASE + 0x080)
#define LPC_PLL0CFG LPC_REG32(LPC_SC_BASE + 0x084)
#define LPC_PLL0STAT LPC_REG32(LPC_SC_BASE + 0x088)
#define LPC_PLL0FEED LPC_REG32(LPC_SC_BASE + 0x08C)
#define LPC_PCON LPC_REG32(LPC_SC_BASE + 0x0C0)
#define LPC_PCONP LPC_REG32(LPC_SC_BASE + 0x0C4)
#define LPC_CCLKCFG LPC_REG32(LPC_SC_BASE + 0x104)
#define LPC_CLKSRCSEL LPC_REG32(LPC_SC_BASE + 0x10C)
#define LPC_SCS LPC_REG32(LPC_SC_BASE + 0x1A0)
#define LPC_PCLKSEL0 LPC_REG32(LPC_SC_BASE + 0x1A8)
#define LPC_PCLKSEL1 LPC_REG32(LPC_SC_BASE + 0x1AC)

// Bits de SCS
#define LPC_SCS_OSCEN (1u << 5)
#define LPC_SCS_OSCSTAT (1u << 6)
// Bit de PLL0STAT
#define LPC_PLL0STAT_PLOCK (1u << 26)
// Secuencia de feed de PLL
#define LPC_PLL_FEED1 0xAAu
#define LPC_PLL_FEED2 0x55u

// PCONP
#define LPC_PCONP_TIM0 (1u << 0)
#define LPC_PCONP_UART0 (1u << 2)
#define LPC_PCONP_GPIO (1u << 15)

// ============================================================================
// Pines (PINSEL / PINMODE)
// ============================================================================
#define LPC_PINSEL0 LPC_REG32(0x4002C000u)
#define LPC_PINSEL4 LPC_REG32(0x4002C010u)
#define LPC_PINMODE0 LPC_REG32(0x4002C040u)
#define LPC_PINMODE4 LPC_REG32(0x4002C050u)

// ============================================================================
// GPIO rápido (UM10360, capítulo 9)
// ============================================================================
#define LPC_FIO_BASE 0x2009C000u
#define LPC_FIO_DIR(port) LPC_REG32(LPC_FIO_BASE + (port) * 0x20u + 0x00u)
#define LPC_FIO_MASK(port) LPC_REG32(LPC_FIO_BASE + (port) * 0x20u + 0x10u)
#define LPC_FIO_PIN(port) LPC_REG32(LPC_FIO_BASE + (port) * 0x20u + 0x14u)
#define LPC_FIO_SET(port) LPC_REG32(LPC_FIO_BASE + (port) * 0x20u + 0x18u)
#define LPC_FIO_CLR(port) LPC_REG32(LPC_FIO_BASE + (port) * 0x20u + 0x1Cu)

// ============================================================================
// UART0 (UM10360, capítulo 14)
// ============================================================================
#define LPC_UART0_BASE 0x4000C000u
#define LPC_U0_RBR LPC_REG32(LPC_UART0_BASE + 0x00)
#define LPC_U0_THR LPC_REG32(LPC_UART0_BASE + 0x00)
#define LPC_U0_DLL LPC_REG32(LPC_UART0_BASE + 0x00)
#define LPC_U0_DLM LPC_REG32(LPC_UART0_BASE + 0x04)
#define LPC_U0_FCR LPC_REG32(LPC_UART0_BASE + 0x08)
#define LPC_U0_IIR LPC_REG32(LPC_UART0_BASE + 0x08)
#define LPC_U0_LCR LPC_REG32(LPC_UART0_BASE + 0x0C)
#define LPC_U0_IER LPC_REG32(LPC_UART0_BASE + 0x04)
#define LPC_U0_LSR LPC_REG32(LPC_UART0_BASE + 0x14)

#define LPC_U0_LSR_RDR (1u << 0)
#define LPC_U0_LSR_THRE (1u << 5)
#define LPC_U0_IER_RBR (1u << 0)
#define LPC_U0_IER_RLS (1u << 2)
#define LPC_U0_IIR_PENDING (1u << 0)

// ============================================================================
// NVIC (Cortex-M3): UART0 es la IRQ 5 del LPC176x (offset 0x54 de la tabla).
// ============================================================================
#define LPC_NVIC_ISER0 LPC_REG32(0xE000E100u)
#define LPC_UART0_IRQN 5u

// ============================================================================
// Timer0 (UM10360, capítulo 21)
// ============================================================================
#define LPC_TIM0_BASE 0x40004000u
#define LPC_T0_IR LPC_REG32(LPC_TIM0_BASE + 0x00)
#define LPC_T0_TCR LPC_REG32(LPC_TIM0_BASE + 0x04)
#define LPC_T0_TC LPC_REG32(LPC_TIM0_BASE + 0x08)
#define LPC_T0_PR LPC_REG32(LPC_TIM0_BASE + 0x0C)
#define LPC_T0_PC LPC_REG32(LPC_TIM0_BASE + 0x10)
#define LPC_T0_MCR LPC_REG32(LPC_TIM0_BASE + 0x14)
#define LPC_T0_CTCR LPC_REG32(LPC_TIM0_BASE + 0x1C)

// ============================================================================
// IAP (In-Application Programming), usado para guardar los límites
// ============================================================================
#define LPC_IAP_ENTRY 0x1FFF1FF1u
#define LPC_IAP_CMD_PREPARE 50u
#define LPC_IAP_CMD_COPY 51u
#define LPC_IAP_CMD_ERASE 52u
#define LPC_IAP_SUCCESS 0u

#endif  // LPC176X_H
