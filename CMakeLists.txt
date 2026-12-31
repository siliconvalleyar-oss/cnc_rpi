cmake_minimum_required(VERSION 3.13)
project(pico_bridge C CXX ASM)

# Directly include pico SDK init
set(PICO_SDK_PATH "/mnt/disk/src/rpico/pico-sdk")
include(${PICO_SDK_PATH}/pico_sdk_init.cmake)

pico_sdk_init()

# Define our executable target
add_executable(pico_bridge
    src/main.cpp
)

# Link required libraries
target_link_libraries(pico_bridge
    pico_stdlib
    pico_unique_id
    tinyusb_device
)

# Enable USB CDC and stdio
pico_enable_stdio_usb(pico_bridge 1)

# Add extra outputs - this will generate app.elf, app.uf2, etc.
pico_add_extra_outputs(pico_bridge)

# Build pico_bridge as the default target