/**
 * @file startup.cpp
 * @brief Arranque mínimo para el LPC1769 (Cortex-M3).
 *
 * @details Tabla de vectores de excepciones del sistema y de la IRQ de UART0,
 * copia de .data desde flash, puesta a cero de .bss y salto a main().
 */

#include <cstdint>

extern "C" {
extern uint32_t _estack;
extern uint32_t _sidata;
extern uint32_t _sdata;
extern uint32_t _edata;
extern uint32_t _sbss;
extern uint32_t _ebss;
extern void SystemInit(void);
extern void __libc_init_array(void);
void Reset_Handler(void);
void Default_Handler(void);
void UART0_IRQHandler(void);
}

int app_main();

extern "C" void _init(void) {}
extern "C" void _fini(void) {}

using Vector = void (*)(void);

/**
 * @brief Tabla de vectores: SP inicial, 15 excepciones y las IRQ 0-5.
 * @details La única IRQ usada es UART0 (IRQ 5, índice 21); el resto queda con
 * el manejador por defecto.
 */
__attribute__((section(".isr_vector"), used))
const Vector g_vectors[22] = {
    reinterpret_cast<Vector>(&_estack),
    Reset_Handler,
    Default_Handler,  // NMI
    Default_Handler,  // HardFault
    Default_Handler,  // MemManage
    Default_Handler,  // BusFault
    Default_Handler,  // UsageFault
    Default_Handler,  // reservado
    Default_Handler,  // reservado
    Default_Handler,  // reservado
    Default_Handler,  // reservado
    Default_Handler,  // SVCall
    Default_Handler,  // DebugMonitor
    Default_Handler,  // reservado
    Default_Handler,  // PendSV
    Default_Handler,  // SysTick
    Default_Handler,  // IRQ 0: WDT
    Default_Handler,  // IRQ 1: Timer0
    Default_Handler,  // IRQ 2: Timer1
    Default_Handler,  // IRQ 3: Timer2
    Default_Handler,  // IRQ 4: Timer3
    UART0_IRQHandler, // IRQ 5: UART0
};

extern "C" void Default_Handler(void) {
    for (;;) {
    }
}

extern "C" void Reset_Handler(void) {
    uint32_t* src = &_sidata;
    for (uint32_t* dst = &_sdata; dst < &_edata;) {
        *dst++ = *src++;
    }
    for (uint32_t* dst = &_sbss; dst < &_ebss;) {
        *dst++ = 0;
    }

    SystemInit();
    __libc_init_array();
    app_main();

    for (;;) {
    }
}
