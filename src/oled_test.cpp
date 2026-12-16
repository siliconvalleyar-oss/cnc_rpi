// Programa de prueba aislado del OLED SSD1306 (sin motores, límites ni menú).
// Compilar:  make oled_test
// Ejecutar:  ./bin/oled_test
// Dibuja texto, una línea y un rectángulo para validar I2C y el driver.

#include "oled.hpp"
#include <cstdio>
#include <cstring>
#include <unistd.h>

static void dibujar_prueba(OledDriver& oled, int contador) {
    oled.clear();

    // Fila 0: título
    oled.print_row("OLED TEST 128x64", 0);

    // Fila 1: contador
    char buf[32];
    snprintf(buf, sizeof(buf), "Frame: %d", contador);
    oled.print_row(buf, 1);

    // Filas 2-3: fuente completa (mayúsculas, minúsculas, símbolos)
    oled.print_row("AaBbCc 0123456789", 2);
    oled.print_row("!@#$%&*()-+=<>?", 3);

    // Marco rectangular en la mitad inferior
    oled.draw_rect(2, 34, 60, 26, false, true);
    oled.draw_rect(70, 34, 56, 26, true, true);

    // Línea diagonal dentro del rectángulo relleno (color apagado)
    oled.draw_line(70, 34, 125, 59, false);
    oled.draw_line(125, 34, 70, 59, false);

    // Texto centrado abajo
    oled.print_row("If you see this, OK", 7);

    oled.update();
}

int main() {
    OledDriver oled;

    if (!oled.init()) {
        std::printf("OLED TEST: init FAILED (revisa I2C, cableado y direccion 0x3C)\n");
        return 1;
    }

    std::printf("OLED TEST: init OK. Dibujando...\n");
    for (int i = 0; i < 5; i++) {
        dibujar_prueba(oled, i);
        usleep(1000000);  // 1 s entre refrescos
    }

    std::printf("OLED TEST: terminado.\n");
    return 0;
}
