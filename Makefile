# =============================================================================
# Makefile - Aplicación BASIC para Raspberry Pi (pantalla OLED SSD1306)
# -----------------------------------------------------------------------------
# Uso:
#   make                -> compilación nativa (usa g++ del sistema)
#   make crossover      -> compilación cruzada ARM detectando arquitectura actual
#                          (x86_64 → ARM64 aarch64-linux-gnu)
#                          (aarch64 → ARM32 arm-linux-gnueabihf)
#   make crossover32    -> compilación cruzada ARM 32-bit (arm-linux-gnueabihf)
#   make crossover64    -> compilación cruzada ARM 64-bit (aarch64-linux-gnu)
#   make bbc            -> compilación cruzada para BeagleBone Black (ARM32)
#   make test           -> pruebas host-side (sin hardware, sin GPIO real)
#   make run            -> ejecuta el binario con sudo (requiere acceso al HW)
#                          (usa la app con --version: make run ARGS="--version")
#   make clean          -> elimina objetos y binario
#   make distclean      -> elimina objetos, binario y sysroot cruzado
#   make ARCH=cross CROSS_TRIPLE=aarch64-linux-gnu  -> cruce explícito
#   make ARCH=bbc CROSS_TRIPLE=arm-linux-gnueabihf  -> cruce para BBB (explicito)
#
# Nota sobre compilación cruzada:
#   Para compilar en cruz se necesita la librería bcm2835 para la arquitectura
#   de destino, o las headers/sysroot de BeagleBone Black.
#   Scripts disponibles en scripts/ directory.
# =============================================================================

# --- Versión (leída del archivo VERSION) ------------------------------------
VERSION := $(shell cat VERSION 2>/dev/null || echo "0.0.0")

# --- Directorios -------------------------------------------------------------
BUILD_DIR := obj
BIN_DIR   := bin
SRC_DIR   := src
INC_DIR   := include
SYSROOT_DIR := sysroot
TARGET    := App
BINARY    := $(BIN_DIR)/$(TARGET)

# --- Arquitección: native o cross --------------------------------------------
ARCH ?= native

# Triple del compilador cruzado
# ARM64 para Raspberry Pi de 64 bits por defecto
# ARM32 arm-linux-gnueabihf para BeagleBone Black por defecto
CROSS_TRIPLE ?= aarch64-linux-gnu

# --- Archivos fuente (todos los .cpp de src/ y subdirectorios) ---------------
SRCS := $(filter-out $(SRC_DIR)/oled_test.cpp,$(filter-out $(SRC_DIR)/oled_driver.cpp,$(shell find $(SRC_DIR) -name '*.cpp')))
OBJS := $(patsubst $(SRC_DIR)/%.cpp,$(BUILD_DIR)/$(SRC_DIR)/%.o,$(SRCS))

# --- Selección de compilador y flags según arquitectura ----------------------
ifeq ($(ARCH),cross)
  CC  := $(CROSS_TRIPLE)-g++
  # Sysroot de la Raspberry Pi (contiene libbcm2835.a y bcm2835.h)
  SYSROOT   := $(SYSROOT_DIR)/$(CROSS_TRIPLE)
  # Indicar al compilador dónde están include y libs de la arquitectura destino
  SYSROOT_FLAGS := --sysroot=$(abspath $(SYSROOT))
  SYSROOT_INC   := $(SYSROOT)/usr/include
  SYSROOT_LIB   := $(SYSROOT)/usr/lib/$(CROSS_TRIPLE)
  CPPFLAGS += -I$(SYSROOT_INC) $(SYSROOT_FLAGS)
  LDFLAGS  += -L$(SYSROOT_LIB) $(SYSROOT_FLAGS)
  # Marcar que es compilacion cruzada para flags posteriores
  IS_CROSS := 1
else ifeq ($(ARCH),bbc)
  # Compilación cruzada para BeagleBone Black (ARM32 hardfloat)
  CROSS_TRIPLE ?= arm-linux-gnueabihf
  CC  := $(CROSS_TRIPLE)-g++
  # Sysroot para BeagleBone Black (headers y libs del sistema objetivo)
  # Se obtiene ejecutando: scripts/fetch_sysroot.sh arm-linux-gnueabihf
  SYSROOT   := $(SYSROOT_DIR)/$(CROSS_TRIPLE)
  SYSROOT_FLAGS := --sysroot=$(abspath $(SYSROOT))
  SYSROOT_INC   := $(SYSROOT)/usr/include
  SYSROOT_LIB   := $(SYSROOT)/usr/lib/$(CROSS_TRIPLE)
  CPPFLAGS += -I$(SYSROOT_INC) $(SYSROOT_FLAGS)
  LDFLAGS  += -L$(SYSROOT_LIB) $(SYSROOT_FLAGS)
  IS_CROSS := 1
else
  # Compilación nativa: el compilador del sistema.
  # (En una Raspberry Pi nativa usa g++ y libbcm2835 instalada en el sistema.)
  CC := g++
  IS_CROSS := 0
endif

# --- Flags comunes ------------------------------------------------------------
# -DVERSION para mostrar la versión en tiempo de compilación (macro).
CPPFLAGS += -DVERSION="\"$(VERSION)\"" -I$(INC_DIR) -I$(INC_DIR)/core -I. -I$(SRC_DIR)

# Estándar C++17 y advertencias. sin -Werror para no romper el build.
CXXFLAGS += -std=c++17 -Wall -Wextra -O2

# Librerías necesarias: matemáticas (usada por los gráficos del OLED).
# Nota: el acceso I2C se realiza por /dev/i2c-N (ioctl), sin depender de bcm2835.
LIBS := -lm -pthread

# --- Detección de arquitectura local para compilación cruzada automática ------
# uname -m → aarch64 / armv7l / x86_64 / i686 / ...
HOST_ARCH := $(shell uname -m)

# Mapeo de arquitectura local → triple del compilador cruzado:
#   x86_64 / i686  → compila para ARM64 (RPi moderna de 64 bits)
#   aarch64        → compila para ARM32 (compatibilidad con RPi viejas o BBB)
#   armv7l / armhf → cruzar a 64 bits (cross de 32→64 bits)
#   Otros          → no soportado
ifeq ($(filter x86_64 i686,$(HOST_ARCH)),)
  # Estamos en ARM (32 o 64): cruzamos al otro tamaño.
  ifeq ($(HOST_ARCH),aarch64)
    CROSS_DETECT := arm-linux-gnueabihf
  else
    # armv7l / armhf → cruzar a 64 bits
    CROSS_DETECT := aarch64-linux-gnu
  endif
else
  # Estamos en x86: cruzamos a ARM64 (el más común para RPi moderna) o BBB.
  # Por defecto hacia ARM64, pero se puede overwride con ARCH=bbc
  CROSS_DETECT := aarch64-linux-gnu
endif

# --- Objetivos por defecto ---------------------------------------------------
.PHONY: all clean distclean fetch sysroot cross crossover crossover32 crossover64 bbc run runnosudo info oled_test test

all: $(BINARY)

# Crea los directorios de objetos antes de compilar (con mkdir -p dentro de la
# receta para ser robusto incluso con builds en paralelo).
# Regla de compilación: genera cada objeto desde su fuente manteniendo la ruta.
# Usa los flags IS_CROSS para aplicar los flags de sysroot correctamente.
$(BUILD_DIR)/$(SRC_DIR)/%.o: $(SRC_DIR)/%.cpp
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c $< -o $@

# Regla de enlazado: genera el binario final.
$(BINARY): $(OBJS)
	@mkdir -p $(BIN_DIR)
	$(CC) $(OBJS) $(LDFLAGS) $(LIBS) -o $(BINARY)
	@echo "Build completado: $(BINARY)"
	@echo "Versión: $(VERSION) | Arquitectura: $(ARCH)"

# --- Objetivos auxiliares -----------------------------------------------------

# Prueba aislada del OLED (sin motores, limites ni menu).
OLED_TEST_BIN := $(BIN_DIR)/oled_test
oled_test: $(SRC_DIR)/oled_test.cpp $(SRC_DIR)/oled_driver.cpp
	@mkdir -p $(BIN_DIR)
	$(CC) -I$(INC_DIR) -I$(INC_DIR)/oled -std=c++17 -Wall -Wextra -O2 $^ -lm -o $(OLED_TEST_BIN)
	@echo "Compilado: $(OLED_TEST_BIN)"

# Pruebas host-side del parser, configuracion y WCS (no usan GPIO real).
TEST_BIN := $(BIN_DIR)/test_runner
test:
	@mkdir -p $(BIN_DIR)
	$(CC) $(CPPFLAGS) $(CXXFLAGS) tests/test_main.cpp src/gcode.cpp src/config.cpp src/stepper.cpp src/gpio_hal.cpp src/cnc_limits.cpp $(LDFLAGS) $(LIBS) -o $(TEST_BIN)
	@echo "Ejecutando pruebas: $(TEST_BIN)"
	./$(TEST_BIN)

# Limpia objetos y binario.
clean:
	rm -rf $(BUILD_DIR) $(BINARY) $(TEST_BIN)
	@echo "Limpieza completada."

# Limpia objetos, binario y sysroot cruzado descargado.
distclean: clean
	rm -rf $(SYSROOT_DIR)
	@echo "Limpieza total completada."

# Trae la librería bcm2835 desde la Raspberry Pi para compilación cruzada local.
fetch:
	./scripts/fetch_sysroot.sh

# Alias de fetch para el objetivo mnemónico "sysroot".
sysroot: fetch

# Compilación cruzada detectando arquitectura automáticamente.
# En x86_64 → compila para ARM64 (aarch64-linux-gnu).
# En aarch64 → compila para ARM32 (arm-linux-gnueabihf, también para BBB).
crossover:
	$(MAKE) ARCH=cross CROSS_TRIPLE=$(CROSS_DETECT) all

# Compilación cruzada para ARM 32-bit (armv7/armhf).
crossover32:
	$(MAKE) ARCH=cross CROSS_TRIPLE=arm-linux-gnueabihf all

# Compilación cruzada para ARM 64-bit (aarch64).
crossover64:
	$(MAKE) ARCH=cross CROSS_TRIPLE=aarch64-linux-gnu all

# --- NEW: Compilación cruzada para BeagleBone Black ---
# Cruza a ARM32 hardfloat para AM335x (BeagleBone Black).
# Requiere sysroot con headers de BBB.
bbc:
	$(MAKE) ARCH=bbc CROSS_TRIPLE=arm-linux-gnueabihf all

# Compilación cruzada para BBB explícita.
crossover_bbc:
	$(MAKE) ARCH=bbc CROSS_TRIPLE=arm-linux-gnueabihf all

# Copia del binario a la Raspberry Pi mediante scp (requiere sshpass y $SSHPASS).
deploy:
	./scripts/deploy.sh

# Compila de forma remota en la Raspberry Pi (git pull + make clean + make).
remote:
	./scripts/build_remote.sh

# Ejecuta el binario local. La app necesita permisos de root para acceder al
# hardware (bcm2835 abre /dev/mem), por lo que se ejecuta con sudo.
# Soporta argumentos: make run ARGS="--version".
# Para ejecutar SIN sudo (solo --version, que no toca el HW): make runnosudo.
SUDO ?= sudo
run: $(BINARY)
	$(SUDO) $(BINARY) $(ARGS)

# Ejecuta sin sudo (útil solo para --version, que no accede al hardware).
runnosudo: $(BINARY)
	$(BINARY) $(ARGS)

# Muestra información de configuración.
info:
	@echo "VERSION=$(VERSION)"
	@echo "ARCH=$(ARCH)"
	@echo "CC=$(CC)"
	@echo "Objetos: $(OBJS)"
	@echo "GPIO_PLATFORM=$(GPIO_PLATFORM)"

# --- Inclusión de dependencias generadas (para rebuild incremental) ----------
-include $(OBJS:.o=.d)