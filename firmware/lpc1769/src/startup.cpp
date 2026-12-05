/**
 * @file startup.cpp
 * @brief Arranque mínimo para el LPC1769 (Cortex-M3).
 *
 * @details Tabla de vectores de excepciones del sistema, copia de .data desde
 * flash, puesta a cero de .bss y salto a main(). El firmware no habilita
 * interrupciones, por lo que la tabla solo cubre las excepciones del núcleo.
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
}

int app_main();

extern "C" void _init(void) {}
extern "C" void _fini(void) {}

using Vector = void (*)(void);

/**
 * @brief Tabla de vectores: SP inicial + 15 excepciones del sistema.
 * @details No se usan IRQ del periférico, así que la tabla no las incluye.
 */
__attribute__((section(".isr_vector"), used))
const Vector g_vectors[16] = {
    reinterpret_cast<Vector>(&_estack),
    Reset_Handler,
    Default_Handler,  // NMI
    Default_Handler,  // HardFault
    Default_Handler,  // MemManage
    Default_Handler,  // BusFault
    Default_Handler,  // UsageFault
    Default_Handler,
    Default_Handler,
    Default_Handler,
    Default_Handler,
    Default_Handler,  // SVCall
    Default_Handler,  // DebugMonitor
    Default_Handler,
    Default_Handler,  // PendSV
    Default_Handler,  // SysTick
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
