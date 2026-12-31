#include "pico_bridge.h"
#include <stdio.h>
#include <pico/stdio.h>
#include <pico/stdlib.h>
#include <hardware/uart.h>
#include <hardware/i2c.h>
#include <hardware/gpio.h>
#include <usb/cdc.h>
#include <string.h>

// Buffer circular para UART -> USB
static uint8_t uart_to_cdc_buffer[UART_BUFFER_SIZE];
static volatile uint8_t uart_to_cdc_head = 0;
static volatile uint8_t uart_to_cdc_tail = 0;

// Buffer circular para USB -> UART
static uint8_t cdc_to_uart_buffer[CDC_BUFFER_SIZE];
static volatile uint8_t cdc_to_uart_head = 0;
static volatile uint8_t cdc_to_uart_tail = 0;

// Estado del puente
static bridge_state_t state = {
    .uart_in_count = 0,
    .uart_out_count = 0,
    .cdc_in_count = 0,
    .cdc_out_count = 0,
    .dtr_enabled = false,
    .cts_state = true,
    .usb_connected = false
};

// Inicialización GPIO DTR/CTS
static void gpio_init_dtr_cts(void) {
    gpio_init(GPIO_DTR);
    gpio_set_dir(GPIO_DTR, GPIO_OUT);
    gpio_init(GPIO_CTS);
    gpio_set_dir(GPIO_CTS, GPIO_IN);
    gpio_pull_up(GPIO_CTS);
    gpio_put(GPIO_DTR, 0);
}

// Inicialización UART0
static void uart0_init_115200(void) {
    gpio_set_function(GPIO_UART0_TX, GPIO_FUNC_UART0);
    gpio_set_function(GPIO_UART0_RX, GPIO_FUNC_UART0);
    uart_init(uart0, BAUD_RATE);
    uart_set_hw_flow(UART0, false, true);
    uart_set_format(uart0, 8, 1, UART_PARITY_NONE);
    uart_set_baudrate(uart0, BAUD_RATE);
    // Enable RX interrupt via busy wait polling (non-blocking)
    uarts0_hw->intr_enable = UART0_RX_FIFO_FULL_THRESHOLD_IRQ_BITS | UART0_RX_FIFO_TIMEOUT_IRQ_BITS;
}

// Inicialización I2C1 para OLED
static void i2c1_init_oled(void) {
    i2c_init(I2C1, 400 * 1000);
    gpio_set_function(GPIO_OLED_SDA, GPIO_FUNC_I2C);
    gpio_set_function(GPIO_OLED_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(GPIO_OLED_SDA);
    gpio_pull_up(GPIO_OLED_SCL);
}

// Escritura simple en I2C
static void i2c_write_byte(uint8_t addr, uint8_t reg, uint8_t data) {
    i2c_start(I2C1);
    i2c_write(I2C1, addr << 1 | I2C_WRITE);
    if (reg >= 0) {
        i2c_write(I2C1, reg);
    }
    i2c_write(I2C1, data);
    i2c_stop(I2C1);
}

// Lectura en I2C
static uint8_t i2c_read_byte(uint8_t addr, uint8_t reg) {
    uint8_t data = 0;
    i2c_start(I2C1);
    i2c_write(I2C1, addr << 1 | I2C_WRITE);
    if (reg >= 0) {
        i2c_write(I2C1, reg);
    }
    i2c_start(I2C1);
    i2c_write(I2C1, addr << 1 | I2C_READ);
    data = i2c_read(I2C1, true);
    i2c_stop(I2C1);
    return data;
}

// Verificar si OLED está presente
static bool oled_detect(void) {
    return i2c_read_byte(0x3c, 0) == 0xEE;
}

// Escribir comando en OLED
static void oled_write_cmd(uint8_t cmd) {
    i2c_write_byte(0x3c, 0x00, cmd);
}

// Escribir datos en OLED
static void oled_write_data(uint8_t *data, uint8_t len) {
    i2c_write_byte(0x3c, 0x40, 0); // modo data
    for (uint8_t i = 0; i < len; i++) {
        i2c_write_byte(0x3c, 0x40, data[i]);
    }
}

// Inicializar OLED SSD1306
static void oled_init(void) {
    if (!oled_detect()) return;
    // Secuencia de inicialización SSD1306
    oled_write_cmd(0xAE); // display off
    oled_write_cmd(0xD5); // set display clock divide ratio/oscillator frequency
    oled_write_cmd(0x80);
    oled_write_cmd(0xA8); // set multiplex ratio
    oled_write_cmd(0x3F);
    oled_write_cmd(0xD3); // set display offset
    oled_write_cmd(0x00);
    oled_write_cmd(0x40); // set start line
    oled_write_cmd(0x8D); // charge pump setting
    oled_write_cmd(0x14);
    oled_write_cmd(0x20); // set memory addressing mode
    oled_write_cmd(0x00);
    oled_write_cmd(0xA1); // set segment re-map
    oled_write_cmd(0xC8); // set com output scan direction
    oled_write_cmd(0xDA); // set com pins hardware configuration
    oled_write_cmd(0x12);
    oled_write_cmd(0x81); // set contrast control
    oled_write_cmd(0xCF);
    oled_write_cmd(0xD9); // set pre-charge period
    oled_write_cmd(0xF1);
    oled_write_cmd(0xDB); // set vcomh
    oled_write_cmd(0x40);
    oled_write_cmd(0xA4); // output RAM to display
    oled_write_cmd(0xA6); // set normal display
    oled_write_cmd(0x8D); // charge pump enabled
    oled_write_cmd(0x14);
    oled_write_cmd(0xAF); // display on
}

// Limpiar pantalla OLED
static void oled_clear(void) {
    uint8_t buf[128];
    memset(buf, 0, sizeof(buf));
    oled_write_data(buf, sizeof(buf));
}

// Escribir texto en OLED (formato simple)
static void oled_print(const char *text) {
    uint8_t data[128];
    memset(data, 0, sizeof(data));
    while (*text && (data[strlen((const char*)data)] = *text++)) {
        // Simulación simple - en implementación real usarías una fuente
    }
    oled_write_data(data, sizeof(data));
}

// Actualizar estado en OLED
static void oled_update_state(void) {
    if (!oled_detect()) return;
    
    char line1[32] = {0};
    char line2[32] = {0};
    char line3[32] = {0};
    char line4[32] = {0};
    char line5[32] = {0};
    char line6[32] = {0};
    
    snprintf(line1, sizeof(line1), "USB: %s", state.usb_connected ? "CONECTADO" : "DESCONECTADO");
    snprintf(line2, sizeof(line2), "DTR: %s", state.dtr_enabled ? "ON" : "OFF");
    snprintf(line3, sizeof(line3), "CTS: %s", state.cts_state ? "LOW" : "HIGH");
    snprintf(line4, sizeof(line4), "Baud: 115200");
    snprintf(line5, sizeof(line5), "RX_U:%04d TX_U:%04d", state.uart_in_count, state.uart_out_count);
    snprintf(line6, sizeof(line6), "RX_C:%04d TX_C:%04d", state.cdc_in_count, state.cdc_out_count);
    
    // En implementación real se escribirían los bytes de cada línea
    // usando la lógica del driver OLED
    oled_clear();
}

// Transferir un byte de UART a CDC
static void uart_to_cdc_putchar(char c) {
    // Almacenar en buffer
    uart_to_cdc_buffer[uart_to_cdc_head++ % UART_BUFFER_SIZE] = (uint8_t)c;
    state.uart_out_count++;
}

// Transferir un byte de CDC a UART
static void cdc_to_uart_putchar(char c) {
    // Almacenar en buffer
    cdc_to_uart_buffer[cdc_to_uart_head++ % CDC_BUFFER_SIZE] = (uint8_t)c;
    state.cdc_out_count++;
}

// Obtener byte del buffer UART->CDC (no bloqueante)
static int uart_to_cdc_getchar(void) {
    if (uart_to_cdc_head == uart_to_cdc_tail) return PICO_ERROR_TIMEOUT;
    uint8_t c = uart_to_cdc_buffer[uart_to_cdc_tail++ % UART_BUFFER_SIZE];
    return (int)c;
}

// Obtener byte del buffer CDC->UART (no bloqueante)
static int cdc_to_uart_getchar(void) {
    if (cdc_to_uart_head == cdc_to_uart_tail) return PICO_ERROR_TIMEOUT;
    uint8_t c = cdc_to_uart_buffer[cdc_to_uart_tail++ % CDC_BUFFER_SIZE];
    return (int)c;
}

// Manejo de interrupción UART0
void uart0_irq_handler(void) {
    // Procesar datos recibidos del UART
    while (uart_is_readable(uart0)) {
        char c = uart_getc(uart0);
        cdc_to_uart_putchar(c);
        state.uart_in_count++;
    }
    // Verificar estado CTS
    state.cts_state = !gpio_get(GPIO_CTS);
}

// Manejo de conexión USB CDC
void tud_cdc_cb_line_coding_changed(uint8_t itf) {
    // Línea de código cambiada - actualizar configuración
    state.usb_connected = true;
}

void tud_cdc_rx_start(uint8_t itf) {
    // Iniciar recepción
}

// Process CDC data - llamada desde el bucle principal o callback
void tud_cdc_rx_cb(uint8_t itf) {
    // Datos recibidos por USB, poner en buffer
    uint8_t buf[CDC_BUFFER_SIZE];
    int32_t count = tud_cdc_read(buf, sizeof(buf));
    if (count > 0) {
        for (int32_t i = 0; i < count; i++) {
            cdc_to_uart_putchar((char)buf[i]);
        }
        state.cdc_in_count += count;
    }
}

// Inicialización principal
void bridge_init(void) {
    stdio_init_usb();
    while (!stdio_usb_enabled()) {
        sleep_ms(100);
    }
    
    // Inicializar GPIO DTR/CTS
    gpio_init_dtr_cts();
    
    // Inicializar UART0
    uart0_init_115200();
    
    // Configurar interrupción UART0
    irq_set_exclusive_handler(UART0_IRQ_0, uart0_irq_handler);
    irq_set_enabled(UART0_IRQ_0, true);
    
    // Inicializar I2C1 OLED
    i2c1_init_oled();
    oled_init();
    
    // Estado inicial
    state.usb_connected = tud_ready();
    
    // Iniciir recepción CDC
    tud_cdc_rx_start(0);
    tud_cdc_rx_cb(0);
}

// Bucle principal - llamar periódicamente
void bridge_poll(void) {
    // Transferir UART -> CDC (si hay espacio en buffer CDC)
    while (uart_is_readable(uart0)) {
        char c = uart_getc(uart0);
        cdc_to_uart_putchar(c);
        state.uart_in_count++;
    }
    
    // Transferir CDC -> UART (si hay datos disponibles)
    if (tud_cdc_available()) {
        uint8_t buf[CDC_BUFFER_SIZE];
        int32_t count = tud_cdc_read(buf, sizeof(buf));
        if (count > 0) {
            for (int32_t i = 0; i < count; i++) {
                uart_putc(buf[i]);
                state.cdc_out_count++;
            }
        }
    }
    
    // Actualizar GPIO DTR (basado en estado de la línea)
    // DTR suele ser activo alto cuando el host abre la terminal
    // Simulación: mantener GPIO18 alto cuando hay conexión
    gpio_put(GPIO_DTR, state.usb_connected ? 1 : 0);
    
    // Leer GPIO CTS y actualizar estado
    state.cts_state = !gpio_get(GPIO_CTS);
    
    // Actualizar OLED periódicamente (cada 100ms)
    static uint32_t last_oled = 0;
    if (to_ms_since_boot(get_absolute_time()) - last_oled > 100) {
        oled_update_state();
        last_oled = to_ms_since_boot(get_absolute_time());
    }
}

bridge_state_t bridge_get_state(void) {
    return state;
}

#ifdef __cplusplus
extern "C" {
#endif

// Funciones de compatibilidad stdio
int __stdout_putchar(char c) {
    uart_putc(c);
    return c;
}

int __stdin_getchar(void) {
    return uart_getc(uart0);
}

#ifdef __cplusplus
}
#endif