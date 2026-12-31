#ifndef PICO_BRIDGE_H
#define PICO_BRIDGE_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

// Configuración de pines
#define GPIO_UART0_TX 16
#define GPIO_UART0_RX 17
#define GPIO_DTR 18
#define GPIO_CTS 19
#define GPIO_OLED_SDA 14
#define GPIO_OLED_SCL 15

// Baud rate
#define BAUD_RATE 115200

// Tamaños de buffer
#define UART_BUFFER_SIZE 256
#define CDC_BUFFER_SIZE 256

// Estructuras de estado
typedef struct {
    uint uart_in_count;
    uint uart_out_count;
    uint cdc_in_count;
    uint cdc_out_count;
    bool dtr_enabled;
    bool cts_state;
    bool usb_connected;
} bridge_state_t;

// Prototypes
void bridge_init(void);
void bridge_poll(void);
bridge_state_t bridge_get_state(void);

#ifdef __cplusplus
}
#endif

#endif // PICO_BRIDGE_H