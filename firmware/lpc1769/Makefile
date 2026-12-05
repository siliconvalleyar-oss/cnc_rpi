#=============================================================================
# Firmware LPC1769 - controlador de un eje calibrado
#
# Compilación cruzada con arm-none-eabi. Genera un ELF enlazado y un .bin
# listo para flashear. El sector 29 de la flash queda reservado para los
# límites de la máquina (ver lpc1769.ld y machine_limits.cpp).
#=============================================================================

CROSS    ?= arm-none-eabi-
CXX      := $(CROSS)g++
OBJCOPY  := $(CROSS)objcopy
SIZE     := $(CROSS)size
PYTHON   ?= python3

BUILD    := build
TARGET   := $(BUILD)/cnc_lpc1769
LDSCRIPT := lpc1769.ld

CXXFLAGS := -mcpu=cortex-m3 -mthumb -std=c++17 -O2 -g3 \
            -Wall -Wextra -Wpedantic \
            -fno-exceptions -fno-rtti -fno-threadsafe-statics \
            -ffunction-sections -fdata-sections \
            -Iinclude

LDFLAGS  := -mcpu=cortex-m3 -mthumb -T $(LDSCRIPT) -nostartfiles \
            -specs=nano.specs -specs=nosys.specs \
            -Wl,--gc-sections -Wl,-Map=$(BUILD)/map.txt -Wl,-u,_printf_float
LDLIBS   := -lm

SRCS := $(wildcard src/*.cpp)
OBJS := $(patsubst src/%.cpp,$(BUILD)/%.o,$(SRCS))
DEPS := $(OBJS:.o=.d)

.PHONY: all clean size flash-test check-env

all: $(TARGET).elf $(TARGET).bin size

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/%.o: src/%.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(TARGET).elf: $(OBJS) $(LDSCRIPT) | $(BUILD)
	$(CXX) $(LDFLAGS) $(OBJS) -o $@ $(LDLIBS)

$(TARGET).bin: $(TARGET).elf
	$(OBJCOPY) -O binary $< $@
	$(PYTHON) scripts/patch_checksum.py $@

size: $(TARGET).elf
	$(SIZE) $<

# Flashea y prueba la placa (ver scripts/flash_and_test.py).
flash-test: all
	$(PYTHON) scripts/flash_and_test.py --home --persist

# Comprueba herramientas, binario y puerto sin tocar la placa.
check-env: all
	$(PYTHON) scripts/flash_and_test.py --check

clean:
	rm -rf $(BUILD)

-include $(DEPS)
