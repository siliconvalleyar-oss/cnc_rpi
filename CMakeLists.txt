cmake_minimum_required(VERSION 3.13)

# Default SDK path - can be overridden with -DPICO_SDK_PATH=...
if(NOT PICO_SDK_PATH)
    set(PICO_SDK_PATH "/mnt/disk/src/rpico/pico-sdk")
endif()

# pico_sdk_init.cmake MUST be included before project() so it sets the ARM toolchain
include(${PICO_SDK_PATH}/pico_sdk_init.cmake)

project(pico_bridge C CXX ASM)

pico_sdk_init()

# Define our executable target
add_executable(pico_bridge
    src/main.cpp
)

target_include_directories(pico_bridge PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/include
    ${CMAKE_CURRENT_LIST_DIR}/src
)

# Link required libraries
target_link_libraries(pico_bridge
    pico_stdlib
    pico_unique_id
    hardware_uart
    hardware_i2c
    hardware_gpio
    tinyusb_device
)

# Enable USB CDC and stdio
pico_enable_stdio_usb(pico_bridge 1)

# Add extra outputs - this will generate app.elf, app.uf2, etc.
pico_add_extra_outputs(pico_bridge)

# Build pico_bridge as the default target