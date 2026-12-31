# Makefile for Raspberry Pi Pico USB-UART Bridge
# Requires pico-sdk installed
#
# Build using cmake (recommended):
#   make cmake
#
# Or compile directly with arm-none-eabi-g++:
#   make direct
#
# To flash:
#   make flash

# Pico SDK path - can be overridden via environment variable
PICO_SDK_PATH ?= /mnt/disk/src/rpico/pico-sdk

# Project name
PROJECT = pico_bridge

# Source files
SRCS = src/main.cpp

# Object files directory
OBJ_DIR = obj

# Binary output directory
BIN_DIR = bin

# Compiler - use arm-none-eabi-g++ from the Raspberry Pi Pico toolchain
CXX = arm-none-eabi-g++

# Compiler flags - C++17 for Cortex-M0+
CXXFLAGS = -std=c++17 -O2 -g -Wall -Wextra \
    -mthumb -mcpu=cortex-m0plus \
    -mfloat-abi=hard -mfpu=fpv4-sp-d16 \
    -ffunction-sections -fdata-sections

# Include paths
CXXFLAGS += -Iinclude
CXXFLAGS += -Isrc
CXXFLAGS += -I$(PICO_SDK_PATH)/src/rp2_common/pico_base_headers/include
CXXFLAGS += -I$(PICO_SDK_PATH)/src/rp2_common/pico_stdio/include
CXXFLAGS += -I$(PICO_SDK_PATH)/src/rp2040/pico_platform/include
CXXFLAGS += -I$(PICO_SDK_PATH)/src
CXXFLAGS += -I$(PICO_SDK_PATH)/lib/tinyusb/src

# Pico SDK configuration
PICO_STDIO_USB = 1

# Build targets
all: $(BIN_DIR)/app.elf

# cmake-based build (recommended - handles SDK integration)
cmake:
	@mkdir -p $(BIN_DIR) .build
	@echo "Configuring project with PICO_SDK_PATH=$(PICO_SDK_PATH)..."
	cmake -S . -B .build \
		-DPICO_SDK_PATH=$(PICO_SDK_PATH) \
		-DPICO_STDIO_USB=1
	@echo "Building project..."
	cmake --build .build

# Direct compilation (may have GCC version compatibility issues with SDK assembly)
direct: $(OBJ_DIR)/main.o
	@echo "Linking application..."
	$(CXX) $(CXXFLAGS) -T $(PICO_SDK_PATH)/src/rp2040/rom/target/boot2.ld \
		-o $(BIN_DIR)/app.elf \
		$(OBJ_DIR)/main.o \
		-L$(PICO_SDK_PATH)/build \
		$(PICO_SDK_PATH)/src/rp2040/crt0.S \
		-lgcc -lc -lnosys \
		-Wl,--gc-sections
	@echo "Binary created: $(BIN_DIR)/app.elf"

$(OBJ_DIR)/main.o: src/main.cpp | $(OBJ_DIR)
	@echo "Compiling main.cpp..."
	$(CXX) $(CXXFLAGS) -c src/main.cpp -o $(OBJ_DIR)/main.o

$(OBJ_DIR):
	@mkdir -p $(OBJ_DIR)

# Generate the final binary using cmake build
$(BIN_DIR)/app.elf: cmake
	@echo "Build complete. Binary at $(BIN_DIR)/app.elf"

# Flash to Pico using picotool (usar el construido localmente)
PICOTOOL_PATH ?= /mnt/disk/src/rpico/picotool/build/picotool

flash: $(BIN_DIR)/app.elf
	@if [ -f $(BIN_DIR)/app.elf ]; then \
		$(PICOTOOL_PATH) -x $(BIN_DIR)/app.elf; \
		echo "Firmware flashed to Pico"; \
	fi

# Clean build artifacts
clean:
	rm -rf $(BUILD_DIR) $(OBJ_DIR) $(BIN_DIR) .build
	@echo "Cleaned build artifacts"

# Show help
help:
	@echo "Targets:"
	@echo "  all       - Build the project (default)"
	@echo "  cmake     - Build using cmake (recommended)"
	@echo "  direct    - Compile directly with g++"
	@echo "  flash     - Flash the binary to Pico"
	@echo "  clean     - Remove build artifacts"
	@echo "  help      - Show this help message"
	@echo ""
	@echo "Environment variables:"
	@echo "  PICO_SDK_PATH  - Path to pico-sdk (default: /mnt/disk/src/rpico/pico-sdk)"
	@echo "  CXX            - C++ compiler (default: arm-none-eabi-g++)"
	@echo ""
	@echo "Note: The 'cmake' target is recommended as it properly integrates"
	@echo "with the pico-sdk. The 'direct' target may have compatibility issues"
	@echo "with newer GCC versions and the SDK's assembly files."

.PHONY: all cmake direct flash clean help