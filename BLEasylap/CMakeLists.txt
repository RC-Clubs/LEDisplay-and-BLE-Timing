cmake_minimum_required(VERSION 3.13)

# Set the path to the Pico SDK if not set in environment
set(PICO_SDK_PATH "E:/DEV/projects/pico/pico-sdk")
set(PICO_TOOLCHAIN_PATH "E:/DEV/pico/arm_gnu_toolchain")

# Must be set BEFORE pico_sdk_init() so the correct board files are loaded
set(PICO_BOARD pico_w)

include(pico_sdk_import.cmake)

project(BLEasylap C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(BLEasylap
        main.cpp
        ble_server.cpp
)

# Generate the C header from the PIO program
pico_generate_pio_header(BLEasylap ${CMAKE_CURRENT_LIST_DIR}/ir_timing.pio)

# Compile the GATT profile and generate picodmd.h in the build directory.
# Must come AFTER add_executable so the target exists.
pico_btstack_make_gatt_header(BLEasylap PUBLIC "${CMAKE_CURRENT_LIST_DIR}/picodmd.gatt")

target_include_directories(BLEasylap PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
)

target_compile_definitions(BLEasylap PRIVATE
    CYW43_LWIP=0
)

# Link the necessary SDK libraries
target_link_libraries(BLEasylap
    pico_stdlib
    pico_btstack_ble
    pico_btstack_cyw43
    pico_cyw43_arch_none
    pico_multicore
    hardware_gpio
    hardware_pio
    hardware_timer
)

# Enable USB and UART output for debugging
pico_enable_stdio_usb(BLEasylap 1)
pico_enable_stdio_uart(BLEasylap 1)

# Create hex, bin, and uf2 files
pico_add_extra_outputs(BLEasylap)
