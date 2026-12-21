# Informe: PCF8574 / LCD 20x4 en 0x27

Fecha: 2026-12-21
Proyecto: `cnc_controller_rpi`
Referencia comparada: `/mnt/disk/src/raspberry_src/LCDH4478_CFAH2004A_PCF8574`

## 1. Resumen

El proyecto no usa la clase `PCF8574` para el LCD de 20x4. El LCD se maneja con la
clase `LCD` (`src/lcd.cpp`), que es una copia exacta del `lcd.cpp` de la referencia
(solo cambia el `#include` a `lcd/lcd.hpp`). La clase `PCF8574`
(`src/pcf8574.cpp`) solo la usa el driver OLED.

La direccion I2C del display es `0x27`. En `include/config.h`:

- `LCD_I2C_ADDR 0x27`
- `DISPLAY_TYPE 0` (0 = LCD, 1 = OLED, 2 = OLED con PCF8574)

Con `DISPLAY_TYPE 0` el programa usa `LCD` y la direccion correcta.

Conclusion: la clase `PCF8574` no puede manejar el LCD. Es solo un puerto de 8
bits (escribe y lee un byte). No tiene comandos, ni pulso de EN, ni envio en 4
bits, ni secuencia de inicio del HD44780.

## 2. Diferencia con el codigo de referencia

La referencia `LCDH4478_CFAH2004A_PCF8574` no tiene clase `PCF8574`. Todo el
control del LCD esta dentro de `LCD` en `lcd.cpp`:

- Abre `/dev/i2c-1` con `open()`.
- Selecciona el esclavo con `ioctl(fd, I2C_SLAVE, 0x27)`.
- Envia cada byte del HD44780 en dos nibbles con `write4bits()`.
- Genera el pulso de Enable con `pulseEnable()` (EN alto, espera 1 us, EN bajo,
  espera 1 us).
- Mantiene el backlight con `backlight_mask_` y hace OR con `0x80` en cada
  escritura (`expanderWrite`).

Comparacion de archivos:

| Archivo del proyecto | Archivo de referencia | Diferencia |
|---|---|---|
| `src/lcd.cpp` | `src/lcd.cpp` | Solo `#include "lcd/lcd.hpp"` |
| `include/lcd/lcd.hpp` | `include/lcd.hpp` | Ninguna |
| `src/pcf8574.cpp` | (no existe) | Codigo nuevo, no usado por LCD |
| `include/pcf8574.hpp` | (no existe) | Codigo nuevo, no usado por LCD |

## 3. Fallos de la clase PCF8574

Archivos: `include/pcf8574.hpp`, `src/pcf8574.cpp`.

1. `init()` escribe `0x00`. Eso apaga todos los pines. No es la secuencia de
   inicio del HD44780: `0x03, 0x03, 0x03, 0x02`, luego modo 4 bits, control de
   display, clear y modo de entrada.
2. `setBacklight(bool)` y `isBacklightOn()` hacen `read()` y luego `write()`.
   El PCF8574 devuelve el nivel real de los pines, no el ultimo valor escrito.
   Si se reescribe ese byte se pueden cambiar RS, EN y los datos. La referencia
   no lee: guarda `backlight_mask_` y hace OR con `0x80` en cada escritura.
3. `write(uint8_t)` escribe un byte crudo. No sirve para el LCD porque el
   HD44780 necesita la secuencia RS/EN y dos nibbles por byte.
4. El mensaje de error usa `std::to_string(address_)` y muestra `39` en vez de
   `0x27`.
5. No tiene mutex.

Si se quiere usar la clase `PCF8574` con el LCD, hay que convertirla en driver
HD44780 (metodos `init`, `command`, `write`, `writeChar`, `setCursor`, `clear`,
backlight por mascara). Lo mas simple es no usarla y usar `LCD` como en la
referencia.

## 4. Ruta OLED con PCF8574 (DISPLAY_TYPE 2): esta rota

Archivos: `src/main.cpp`, `src/oled_driver.cpp`, `include/oled/oled.hpp`,
`src/display.cpp`.

1. `main.cpp:54`: `bool use_oled = (DISPLAY_TYPE == 1);`. Con `DISPLAY_TYPE 2`
   `use_oled` es `false`. El programa entra a la rama del LCD y llama
   `lcd.init()`.
2. `main.cpp:213`: el refresco usa
   `bool use_oled = (DISPLAY_TYPE == 1 || DISPLAY_TYPE == 2);`. Para tipo 2
   entra a la rama OLED, pero el bloque `#if DISPLAY_TYPE == 1` no genera
   codigo para tipo 2. Nunca dibuja nada.
3. `oled_driver.cpp:118-124`: el constructor descarta los parametros:
   `(void)i2c_device; (void)i2c_address; (void)pcf8574_address;`. Usa valores
   fijos: `OLED_I2C_DEV`, `OLED_ADDR` (0x3C), `PCF8574_ADDR` (0x27). Los
   parametros que pasa `display.cpp` no tienen efecto.
4. `oled_driver.cpp:197-220`: si en 0x27 solo esta el backpack del LCD, el
   PCF8574 responde, pero luego busca un SSD1306 en 0x3C o 0x3D y falla. El
   display no se inicia.
5. El mapeo de pines del OLED no coincide con el del LCD:
   - OLED: DC = bit 0 (`0x01`), RES = bit 1 (`0x02`).
   - LCD: RS = `0x10`, RW = `0x20`, EN = `0x40`, BL = `0x80`.

Conclusion: con un LCD de 20x4 en 0x27 hay que usar `DISPLAY_TYPE 0`. La ruta
tipo 2 solo aplica a un OLED SSD1306 con un PCF8574 separado para DC y RES.

## 5. Fallos de diagnostico en main.cpp (LCD)

1. `main.cpp:12`: `LCD lcd("/dev/i2c-1", LCD_I2C_ADDR);` es un objeto global. Se
   construye antes de `main()`. Si falla `open()` o `ioctl()`, lanza una
   excepcion no capturada y el programa termina con `std::terminate` sin
   mensaje.
2. `main.cpp:103`: `lcd.init()` no esta en `try/catch`. La referencia si
   captura e imprime `"Error: ..."`. Un fallo I2C en la primera escritura
   aborta el programa.
3. `ioctl(fd, I2C_SLAVE, 0x27)` no comprueba si el esclavo existe. El error
   real (ENXIO / EREMOTEIO) aparece en el primer `write()`, dentro de
   `lcd.init()`.
4. El hilo de refresco (`main.cpp:120-128`) hace `lcd.clear()` y reescribe
   todo cada 100 ms. El LCD parpadea. No impide que funcione, pero parece un
   fallo.
5. `menu.cpp:547-548` escribe en `lcd` sin tomar `g_lcd_mutex`. Hay carrera
   entre el hilo de refresco y el menu.

## 6. Posible error de mapeo de pines en lcd.cpp

El `lcd.cpp` y su `README.md` de la referencia no coinciden:

- README y `docs/DESIGN.md`: P0-P3 = D4-D7, P4 = RS, P5 = RW, P6 = EN,
  P7 = backlight.
- `lcd.hpp`: `LCD_RS = 0x10` (P4), `LCD_RW = 0x20` (P5), `LCD_EN = 0x40` (P6),
  `LCD_BACKLIGHT = 0x80` (P7).
- `lcd.cpp`: `write4bits((value & 0xF0) | mode)` envia el nibble en los bits
  4 a 7.

Problema: RS (bit 4) se superpone con D4 (bit 4). En una escritura de datos
(`mode = LCD_RS`), el bit 4 vale 1 siempre. El bit D4 del dato se pierde.

Backpacks comunes PCF8574 para HD44780 usan:
RS = 0x01, RW = 0x02, EN = 0x04, BL = 0x08, datos en bits 4 a 7.

Si el display en 0x27 es un backpack estandar, el `lcd.cpp` actual no puede
funcionar. Si el modulo CFAH2004A/H4478 usa el mapeo del README (D4-D7 en
P0-P3), el nibble debe ir en los bits bajos, no en `0xF0`.

Comprobar con el datasheet o la placa del display antes de cambiar los
constantes.

## 7. Correcciones propuestas (para aplicar)

1. Usar `DISPLAY_TYPE 0` para el LCD en 0x27. Dejar la clase `PCF8574` solo
   para la ruta OLED.
2. En `main.cpp`:
   - Crear el LCD dentro de `main()` (o dentro de un `try/catch`), no como
     global que lanza excepcion.
   - Envolver la inicializacion y el uso del display en `try/catch` e imprimir
     el error con `e.what()`.
   - Hacer que el hilo de refresco no llame `lcd.clear()` en cada vuelta.
     Escribir solo las lineas con `setCursor()` y rellenar espacios al final.
   - Tomar `g_lcd_mutex` en `menu.cpp` o quitar la escritura directa del menu.
3. Ruta OLED (tipo 1 y 2):
   - Tratar `DISPLAY_TYPE == 2` en la inicializacion de `main.cpp`.
   - Agregar el bloque de refresco OLED bajo `#if DISPLAY_TYPE == 2` o
     reescribirlo sin `#if`.
   - Guardar los parametros del constructor en miembros de `OledDriver` en vez
     de descartarlos con `(void)`.
   - Definir un mapeo de pines por constante y no suponer DC=bit0, RES=bit1
     sin confirmar el cableado.
4. Clase `PCF8574`:
   - No usar `read()` para el backlight. Guardar `backlight_mask_` y hacer OR
     en cada `write()`.
   - Corregir el mensaje de direccion en hex (`std::hex`).
   - No llamar `init()` con `0x00` si se usa con LCD. Si se usa con el LCD,
     implementar la secuencia HD44780 o eliminar la clase como "driver LCD".
5. Revisar el mapeo de pines del `lcd.cpp` (seccion 6) contra el hardware real.

## 8. Como verificar

En la Raspberry Pi:

```bash
sudo i2cdetect -y 1          # debe mostrar 27
ls -l /dev/i2c-1
sudo ./bin/App
```

Debe imprimir:

```
Display type config: LCD
Initializing LCD display (PCF8574 at 0x27)...
LCD display initialized
```

Si no responde en 0x27, revisar cables SDA (GPIO2, pin 3), SCL (GPIO3, pin 5),
VCC, GND y el jumper de contraste del modulo.

Si responde en 0x27 pero no muestra texto, revisar el mapeo de pines de la
seccion 6.

Nota: estas verificaciones no se pudieron ejecutar en la Raspberry. Solo se
comprobo que `make` compila con el estado actual.

## 9. Archivos revisados

- `include/config.h` (LCD_I2C_ADDR 0x27, DISPLAY_TYPE 0)
- `include/lcd/lcd.hpp`, `src/lcd.cpp`
- `include/pcf8574.hpp`, `src/pcf8574.cpp`
- `include/oled/oled.hpp`, `include/oled_driver.h`, `src/oled_driver.cpp`
- `include/display.hpp`, `src/display.cpp`
- `src/main.cpp`, `src/menu.cpp`, `Makefile`
- Referencia: `src/lcd.cpp`, `include/lcd.hpp`, `src/main.cpp`, `README.md`,
  `docs/DESIGN.md`, `Makefile`
