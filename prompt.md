╔══════════════════════════════════════════════════════════════════════════════╗
║                                                                              ║
║    GENERACIÓN DE FIRMWARE CNC EN C++ PARA RASPBERRY PI       ║
║   ────────────────────────────────────────────────────────────────────────   ║
║   Versión:  2.0 (adaptación unificada)                                       ║
║   Modo:     ASCII / CLI-text                                                 ║
║   Destino:  Agente AI generador de código                                    ║
║   Salida:   Proyecto completo, compilable, autocontenido                     ║
║                                                                              ║
╚══════════════════════════════════════════════════════════════════════════════╝

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 0 — OBJETIVO Y CONTEXTO
══════════════════════════════════════════════════════════════════════════════

  Nombre del proyecto : CNC_Firmware_RPi
  Plataforma destino  : Raspberry Pi (32 y 64 bits, Raspberry Pi OS)
  Lenguaje            : C++17
  Sistema de build    : Makefile + scripts/install_deps.sh
  Librería base       : bcm2835 (GPIO, SPI, I2C)
  Código de referencia: /mnt/disk/src/desktop_src/CNC_Firmware/LPC176x
                        (grblHAL portado a LPC176x — SOLO como
                         inspiración de diseño; NO copiar directamente)
  Directorio de salida: PWD (el directorio actual donde se ejecuta el prompt)
  Binario final       : bin/App

  El agente DEBE generar TODOS los archivos y carpetas descritos en la
  Sección 1, con contenido funcional, compilable con `make` sin errores,
  y ejecutable en Raspberry Pi con `./bin/App` o `./bin/App --version`.

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 1 — ESTRUCTURA OBLIGATORIA DEL PROYECTO
══════════════════════════════════════════════════════════════════════════════

  Proyecto/
  ├── bin/
  │   └── App                          (binario final, generado por make)
  ├── config/
  │   ├── config.cfg                   (configuración general, ejemplos)
  │   └── hardware.cfg                 (mapeo de pines y calibración)
  ├── docs/
  │   ├── API.md                       (referencia API)
  │   ├── ARCHITECTURE.md              (arquitectura en inglés)

  │   ├── DEPLOY.md                    (despliegue en RPi)
  │   ├── DIAGRAMS.md                  (diagramas ASCII de módulos)
  │   ├── HARDWARE.md                  (TB6600, motores, OLED, límites)
  │   ├── INSTALL.md                   (instalación paso a paso)
  │   ├── LEARNINGS.md                 (aprendizajes — LEER si existe, COMPLETAR)
  │   ├── MEMORY_MAP.md                (mapa de memoria / pines)
  │   ├── RULES.md                     (reglas del proyecto)
  │   ├── SKILLS.md                    (habilidades/conocimiento requerido)
  │   ├── TODO.md                      (pendientes)
  │   ├── TROUBLESHOOTING.md           (resolución de problemas)
  │   ├── USAGE.md                     (uso del menú y G-code)
  │   └── WORKFLOW.md                  (flujo de trabajo — LEER si existe, COMPLETAR)
  ├── examples/                        (vacío, ejemplos futuros)
  ├── generate_basic_src.sh            (script auxiliar; puede estar vacío)
  ├── include/
  │   ├── core/                        (cabeceras del núcleo CNC)
  │   │   └── Device_t.hpp             (clase principal)
  │   ├── drivers/                     (cabeceras de TB6600 / GPIO / límites)
  │   │   ├── TB6600.hpp
  │   │   ├── GPIO_Mapper.hpp
  │   │   └── LimitSwitch.hpp
  │   ├── engine/                      (cabeceras del motor / planner)
  │   │   ├── Stepper.hpp
  │   │   ├── Planner.hpp
  │   │   └── Interpolator.hpp
  │   ├── libraries/                   (wrappers bcm2835)
  │   │   └── Bcm2835Wrapper.hpp
  │   ├── nlohmann/
  │   │   └── json.hpp                 (header oficial o stub válido)
  │   ├── oled/                        (YA EXISTE — NO sobrescribir)
  │   │   ├── SSD1306_OLED.hpp
  │   │   ├── SSD1306_OLED_font.hpp
  │   │   ├── SSD1306_OLED_graphics.hpp
  │   │   └── SSD1306_OLED_Print.hpp
  │   └── security/                    (cabeceras de seguridad; puede estar vacío)
  ├── LICENSE                          (MIT recomendada)
  ├── Makefile                         (lee VERSION y la inyecta como macro)
  ├── nc_files/                        (YA EXISTE — NO modificar contenido)
  │   ├── *.nc
  │   ├── *.gbr
  │   └── *.drl
  ├── obj/                             (se crea durante la compilación)
  ├── README.md                        (DEBE completarse íntegramente)
  ├── scripts/
  │   ├── install_deps.sh              (instala bcm2835 + toolchain + i2c-tools)
  │   └── setup_git.sh                 (configura repo Git interactivamente)
  ├── src/
  │   ├── core/                        (parser G-code, planner, límites)
  │   │   └── Device_t.cpp
  │   ├── drivers/
  │   │   ├── TB6600.cpp
  │   │   ├── GPIO_Mapper.cpp
  │   │   └── LimitSwitch.cpp
  │   ├── engine/
  │   │   ├── Stepper.cpp
  │   │   ├── Planner.cpp
  │   │   └── Interpolator.cpp
  │   ├── main.cpp                     (ver Sección 9 para formato EXACTO)
  │   └── oled/                        (YA EXISTE — NO sobrescribir)
  │       ├── SSD1306_OLED.cpp
  │       ├── SSD1306_OLED_font.cpp
  │       ├── SSD1306_OLED_graphics.cpp
  │       └── SSD1306_OLED_Print.cpp
  └── VERSION                          (contenido inicial: "0.1.0")

  NOTA CRÍTICA: los directorios marcados como "YA EXISTE" no deben ser
  modificados ni sobrescritos. Si no existen, el agente los creará con
  implementaciones mínimas válidas.

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 2 — MAPEO DE HARDWARE (OBLIGATORIO)
══════════════════════════════════════════════════════════════════════════════

  ── EJE X (TB6600) ──────────────────────────────────────────────────────────
    STEP (PUL+)        : GPIO 20      PUL-  → GND
    DIR  (DIR+)        : GPIO 21      DIR-  → GND
    ENA  (ENA+)        : GPIO 26      ENA-  → GND
    LIMIT_MIN (X=0)    : GPIO 4
    LIMIT_MAX (X=máx)  : GPIO 18

  ── EJE Y (TB6600, configurable) ────────────────────────────────────────────
    STEP               : default GPIO 12
    DIR                : default GPIO 16
    ENA                : default GPIO 6
    LIMIT_MIN          : default GPIO 5
    LIMIT_MAX          : default GPIO 13

  ── EJE Z (TB6600, configurable) ────────────────────────────────────────────
    STEP               : default GPIO 19
    DIR                : default GPIO 17
    ENA                : default GPIO 27
    LIMIT_MIN          : default GPIO 22
    LIMIT_MAX          : default GPIO 23

  ── SPI / I2C (OLED) ────────────────────────────────────────────────────────
    OLED SSD1306 128x64 : I2C, dirección 0x3C (configurable)
    Bus I2C             : /dev/i2c-1 (configurable)

  ── Spindle (opcional) ──────────────────────────────────────────────────────
    SPINDLE_PWM         : configurable (default GPIO 24, M3/M5)

  Todos los pines se leen de `config/config.cfg` (JSON) al arrancar, con
  valores por defecto si el archivo no existe. Cambiar un pin no debe
  requerir recompilar.

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 3 — CONFIGURACIÓN MECÁNICA (CÁLCULO DE PASOS)
══════════════════════════════════════════════════════════════════════════════

  MICROSTEPPING     : 1/8 (TB6600: llaves S2 y S4 en ON, resto OFF)
  PULSOS / VUELTA   : 1600  (= 200 pasos × 8 microsteps)
  CORRIENTE         : 2.0 A  (peak 2.2 A)
  MOTOR             : NEMA 17 (típico impresora 3D, ~1.68 A nominal)

  ── EJE X (correa GT2) ──────────────────────────────────────────────────────
    Polea GT2         : 20 dientes (default; configurable)
    Paso correa       : 2 mm
    Avance / vuelta   : 20 × 2 = 40 mm/rev
    Pasos/mm          : 1600 / 40 = 40.0 pasos/mm

  ── EJE Y (correa GT2) ──────────────────────────────────────────────────────
    Igual que X. Valor por defecto: 40.0 pasos/mm.

  ── EJE Z (tornillo 8 mm/vuelta) ────────────────────────────────────────────
    Avance / vuelta   : 8 mm
    Pasos/mm          : 1600 / 8 = 200.0 pasos/mm

  ── LÍMITES DE RECORRIDO ────────────────────────────────────────────────────
    X_MAX_MM              : default 300
    Y_MAX_MM              : default 200
    Z_MAX_MM              : default 80
    VELOCIDAD_MAX_MM_S    : default 60
    ACELERACIÓN_MM_S2     : default 500

  Fórmula genérica de pasos/mm (debe leerse desde config):
      STEPS_PER_MM = (PULSOS_VUELTA) / (dientes_polea × paso_correa)
      STEPS_PER_MM(Z) = (PULSOS_VUELTA) / (avance_tornillo_mm)

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 4 — PANTALLA OLED SSD1306 (128×64)
══════════════════════════════════════════════════════════════════════════════

  Usar EXCLUSIVAMENTE las librerías ya presentes en:
    include/oled/SSD1306_OLED.hpp
    include/oled/SSD1306_OLED_graphics.hpp
    include/oled/SSD1306_OLED_Print.hpp
    include/oled/SSD1306_OLED_font.hpp
  y sus .cpp correspondientes en src/oled/.

  Interfaz I2C, dirección 0x3C por defecto (configurable).

  Contenido mínimo por estado:

    ┌────────────────────────────────┐
    │ CNC RPi  v0.1.0                │
    │ Estado: IDLE                   │
    │ X:  12.345 mm                  │
    │ Y:   0.000 mm                  │
    │ Z:   5.000 mm                  │
    │ Archivo: test.nc               │
    │ Línea: 42/120                  │
    └────────────────────────────────┘

  Pantallas dedicadas obligatorias:
    - Pantalla de inicio (logo ASCII + versión)
    - Pantalla de homing ("HOMING X..." / "HOMING Y..." / "HOMING Z...")
    - Pantalla de ejecución (coordenadas vivas + barra de progreso)
    - Pantalla de menú (reflejo del menú CLI)
    - Pantalla de error (código + descripción breve)

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 5 — HOMING Y SETEO DE CERO (OBLIGATORIO AL INICIO)
══════════════════════════════════════════════════════════════════════════════

  Al iniciar el programa:
    1. Mostrar pantalla de arranque con versión ("App v0.1.0").
    2. Ejecutar secuencia de HOMING en orden estricto: Z → X → Y.
       a. Mover el eje hacia LIMIT_MIN hasta activar el interruptor.
          · Detección por flanco con debounce ≥ 5 ms.
       b. Retroceder 2 mm (back-off).
       c. Aproximación lenta hasta reactivar el interruptor.
       d. Fijar posición actual = 0.0 mm para ese eje.
       e. Verificar LIMIT_MAX: si está activo durante el homing, error
          "LIMIT_MAX alcanzado antes de MIN" y abortar con código != 0.
    3. Mostrar en OLED: "HOMING OK — Presione SET para fijar cero".
    4. Esperar confirmación del usuario (tecla 'S' en consola o botón
       físico configurable).
    5. Solo tras la confirmación se habilita la lectura y ejecución de
       archivos en nc_files/.

  Los interruptores deben leerse con bcm2835_gpio_lev() y configurarse con:
    bcm2835_gpio_fsel(pin, BCM2835_GPIO_FSEL_INPT)
    bcm2835_gpio_set_pud(pin, BCM2835_GPIO_PUD_UP)   // pull-up interno

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 6 — CONSOLA INTERACTIVA (MENÚ CLI)
══════════════════════════════════════════════════════════════════════════════

  Tras el homing, mostrar el siguiente menú ASCII y aceptar entrada
  por stdin sin bloquear la actualización de la OLED:

    ╔════════════════════════════════════════════════════════╗
    ║   CNC RPi  ─  Menú Principal                           ║
    ╠════════════════════════════════════════════════════════╣
    ║  1) Listar archivos en nc_files/                       ║
    ║  2) Seleccionar archivo (.nc / .gbr / .drl)            ║
    ║  3) Ejecutar archivo seleccionado                      ║
    ║  4) Ver estado de ejes (X/Y/Z + límites)               ║
    ║  5) Homing manual                                      ║
    ║  6) Setear cero en posición actual                     ║
    ║  7) Mover eje (jog)  →  pide eje y distancia           ║
    ║  8) Configuración (ver config/config.cfg)              ║
    ║  9) Ayuda                                              ║
    ║  0) Salir                                              ║
    ╚════════════════════════════════════════════════════════╝

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 7 — INTÉRPRETE DE ARCHIVOS Y G-CODE
══════════════════════════════════════════════════════════════════════════════

  Formatos soportados (leídos de nc_files/):
    .nc    → G-code estándar (RS-274 / ISO 6983)
    .gbr   → Gerber RS-274X (contornos, flashes, arcos)
    .drl   → Excellon drill → mapear a G81/G83

  ── G-codes OBLIGATORIOS ────────────────────────────────────────────────────
    G0    movimiento rápido
    G1    movimiento lineal interpolado
    G2    arco circular horario (I/J o R)
    G3    arco circular antihorario (I/J o R)
    G4    dwell (espera en segundos)
    G17   plano XY
    G18   plano XZ
    G19   plano YZ
    G20   unidades en pulgadas
    G21   unidades en milímetros
    G28   home (usar secuencia homing)
    G90   coordenadas absolutas
    G91   coordenadas relativas
    G92   setear posición actual como origen
    G94   feed en mm/min
    G81   taladrado simple (drill)
    G83   taladrado con picoteo (peck drill)
    G80   cancelar ciclo de taladrado
    M2    fin de programa
    M3    spindle ON (GPIO configurable)
    M5    spindle OFF
    M30   fin de programa + reset

  ── Comentarios y metadatos ─────────────────────────────────────────────────
    · `;` hasta fin de línea       → comentario
    · `( ... )`                    → comentario
    · `N###`                       → número de línea (ignorar)
    · `%` al inicio y al fin       → delimitan programa
    · Normalizar todo a MAYÚSCULAS antes de parsear

  ── Trazabilidad ────────────────────────────────────────────────────────────
    Por cada línea ejecutada, imprimir en consola y reflejar en OLED:
      [L###] Gxx X.. Y.. Z.. F..

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 8 — MOTOR / PLANNER / INTERPOLADOR (src/engine/)
══════════════════════════════════════════════════════════════════════════════

  · El motor de pasos se gestiona con bcm2835_gpio_write() para STEP,
    DIR y ENA, y bcm2835_delayMicroseconds() para los tiempos de pulso.
  · Planner de movimiento con buffer de N bloques y look-ahead.
  · Interpolación lineal Bresenham para X/Y/Z simultáneo.
  · Interpolación de arcos por segmentos de línea (tolerancia 0.01 mm).
  · Control de velocidad máxima y aceleración leídos de config.
  · Los pasos/mm se calculan con los valores de la Sección 3.
  · Eje Z con tornillo 8 mm/vuelta respeta 200 pasos/mm.

  ── Protección de límites ───────────────────────────────────────────────────
    · Antes de mover, verificar que el destino esté dentro de
      [0, MAX_MM] en cada eje.
    · Si LIMIT_MIN o LIMIT_MAX se activa fuera del homing →
      detener inmediatamente y mostrar:
        "ALARM: LIMIT SWITCH" en consola + OLED
    · Estado interno debe pasar a ALARM y requerir reset manual.

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 9 — src/main.cpp (FORMATO EXACTO OBLIGATORIO)
══════════════════════════════════════════════════════════════════════════════

    #include <memory>
    #include "core/Device_t.hpp"

    int main(int argc, char** argv) {
        auto device = std::make_unique<Device::Device_t>(argc, argv);
        device->run();
        return 0;
    }

  Reglas de la clase Device::Device_t:
    · Namespace "Device".
    · Constructor recibe argc/argv y soporta:
        --version         → imprime "App vX.Y.Z" y termina con exit(0)
        --config <path>   → ruta a config.cfg (default: ./config/config.cfg)
        --nc-dir <path>   → ruta a nc_files/  (default: ./nc_files)
        --no-home         → omite homing (modo debug)
    · Método run() contiene el bucle principal.
    · Sin `new` / `delete` explícitos: usar std::unique_ptr,
      std::shared_ptr y contenedores STL.
    · Código ampliamente comentado (clase, métodos, parámetros, lógica).

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 10 — MAKEFILE Y SCRIPTS
══════════════════════════════════════════════════════════════════════════════

  ── Makefile ────────────────────────────────────────────────────────────────
    · Lee versión:      VERSION := $(shell cat VERSION)
    · Inyecta macro:    -DVERSION=\"$(VERSION)\"
    · Compila todos los .cpp de src/ y subdirectorios → obj/ con jerarquía
      (ej: obj/src/oled/SSD1306_OLED.o)
    · Enlaza con:       -lbcm2835
    · Binario final:    bin/App
    · Soporta 32/64 bits (detección por `uname -m`)
    · Objetivos:        all, clean, distclean, install, run, version
    · Flags:            -std=c++17 -O2 -Wall -Wextra -Iinclude

  ── scripts/install_deps.sh ─────────────────────────────────────────────────
    · Instala: g++, make, git, i2c-tools
    · Instala libbcm2835-dev (o compila desde
      https://www.airspayce.com/mikem/bcm2835/)
    · Habilita I2C en Raspberry Pi (raspi-config o /boot/config.txt)
    · Detecta 32/64 bits automáticamente
    · Marcar ejecutable (chmod +x)




══════════════════════════════════════════════════════════════════════════════
  SECCIÓN — VERSIÓN Y --version
══════════════════════════════════════════════════════════════════════════════

  · Archivo VERSION: contenido inicial "0.1.0".
  · La versión se pasa como macro en tiempo de compilación:
        -DVERSION=\"0.1.0\"
  · Al arrancar, imprimir: "App v0.1.0"
  · Argumento --version imprime la versión y termina con exit(0).

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 12 — DOCUMENTACIÓN (.md)
══════════════════════════════════════════════════════════════════════════════

  README.md DEBE incluir:
    · Nombre del proyecto y descripción general
    · Requisitos (RPi, bcm2835, Git, gh opcional)
    · Compilación e instalación (make + install_deps.sh)
    · Compatibilidad explícita 32/64 bits
    · Ejemplo básico de uso
    · Mención de la versión al inicio y de --version
    · Instrucciones para crear el repo Git (setup_git.sh o pasos manuales)

  docs/*.md — TODOS deben tener contenido coherente con su nombre:
    · ARCHITECTURE.md / ARQUITECTURA.md → diagrama de módulos y flujo
    · API.md → referencia de clases/funciones principales
    · INSTALL.md → instalación paso a paso
    · LEARNINGS.md → leer si existe, completar con aprendizajes
    · WORKFLOW.md → leer si existe, completar con flujo de trabajo
    · HARDWARE.md → TB6600, NEMA 17, OLED, límites, cableado
    · TROUBLESHOOTING.md → problemas comunes y soluciones
    · CHANGELOG.md → historial con v0.1.0 al inicio
    · ROADMAP.md, TODO.md, RULES.md, SECURITY.md, TESTING.md,
      SETUP.md, DEPLOY.md, CONTRIBUTING.md, DIAGRAMS.md,
      MEMORY_MAP.md, SKILLS.md, BLUETOOTH.md,
      PROMPT.md → contenido coherente con cada tema

  NINGÚN archivo .md debe quedar vacío.

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 13 — COMENTARIOS Y BUENAS PRÁCTICAS
══════════════════════════════════════════════════════════════════════════════

  · Todos los .cpp y .hpp ampliamente comentados (español o inglés
    consistente; se recomienda español).
  · Documentar: propósito, parámetros, retornos, decisiones de diseño.
  · Comentarios Doxygen opcionales (útiles para docs/doxygen/).
  · Nombres descriptivos, const-correctness.
  · Manejo de errores con excepciones o códigos de retorno; siempre
    mostrar mensaje en consola + OLED.
  · No usar `new`/`delete` explícitos.

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 14 — ENTREGABLES FINALES
══════════════════════════════════════════════════════════════════════════════

  Al terminar, el agente DEBE haber generado:

    [x] Todos los archivos listados en la Sección 1
        (respetando los YA EXISTENTES: include/oled/*, src/oled/*, nc_files/*)
    [x] Código compilable con `make` sin errores ni warnings críticos.
    [x] Binario bin/App funcional que:
          - Muestra "App vX.Y.Z" al iniciar
          - Soporta --version
          - Inicializa bcm2835, OLED, GPIOs y límites
          - Ejecuta homing Z→X→Y al inicio
          - Espera SET para fijar cero
          - Presenta menú CLI (Sección 6)
          - Lee y ejecuta .nc/.gbr/.drl de nc_files/
          - Interpreta G0–G4, G17–G21, G28, G80–G83, G90–G92, G94,
            M2/M3/M5/M30
          - Muestra coordenadas vivas y progreso en OLED 128×64
          - Respeta límites y detiene por colisión
    [x] Documentación completa en README.md y docs/*.md.
    [x] Scripts ejecutables (chmod +x) en scripts/.
    [x] LICENSE (MIT recomendada), VERSION ("0.1.0"),
        config/config.cfg, config/hardware.cfg.

══════════════════════════════════════════════════════════════════════════════
  SECCIÓN 15 — INSTRUCCIONES DE EJECUCIÓN PARA EL AGENTE AI
══════════════════════════════════════════════════════════════════════════════

  1. Leer el código de referencia en:
        /mnt/disk/src/desktop_src/CNC_Firmware/LPC176x
     para comprender la arquitectura de grblHAL, el parser G-code y el
     planner. NO copiar directamente; adaptar la lógica a bcm2835.

  2. Verificar y NO modificar:
        include/oled/*.hpp
        src/oled/*.cpp
        nc_files/*
     Si no existen, crearlos con implementaciones mínimas válidas.

  3. Crear el resto de la estructura de la Sección 1 en el PWD.

  4. Generar el código fuente en src/ e include/ siguiendo las
     Secciones 2 a 9.

  5. Generar Makefile, scripts/, README.md, docs/*.md, LICENSE,
     VERSION, config/config.cfg, config/hardware.cfg.

  6. Compilar con `make` y corregir errores hasta que compile limpio.

  7. Ejecutar `./bin/App --version` y verificar salida "App v0.1.0".

  8. Reportar al usuario:
       - Lista de archivos creados
       - Salida de `make`
       - Salida de `./bin/App --version`
       - Comandos para ejecutar:
           ./bin/App
           ./bin/App --config config/config.cfg
           ./bin/App --no-home


══════════════════════════════════════════════════════════════════════════════
  NOTAS FINALES
══════════════════════════════════════════════════════════════════════════════

  · Este prompt es la versión unificada y definitiva; reemplaza cualquier
    versión anterior.
  · El agente DEBE ejecutar cada sección en orden y NO omitir ninguna.
  · Ante ambigüedad: priorizar la compilación limpia y la funcionalidad
    mínima del binario por encima de la exhaustividad de features.
  · Toda decisión de diseño relevante debe quedar registrada en
    docs/DESING.md y docs/LEARNINGS.md.

══════════════════════════════════════════════════════════════════════════════
  FIN DEL PROMPT MAESTRO v2.0
══════════════════════════════════════════════════════════════════════════════
