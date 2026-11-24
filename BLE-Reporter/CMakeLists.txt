cmake_minimum_required(VERSION 3.13)

# Set the path to the Pico SDK if not set in environment
set(PICO_SDK_PATH "E:/DEV/projects/pico/pico-sdk")
set(PICO_TOOLCHAIN_PATH "E:/DEV/pico/arm_gnu_toolchain")

# Must be set BEFORE pico_sdk_init() so the correct board files are loaded
set(PICO_BOARD pico_w)

include(pico_sdk_import.cmake)

project(BLEReporter C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(BLEReporter
        main.cpp
        font.cpp
        HUB75_84x84/hub75.cpp
        ble_server.cpp
        ble_security.cpp
)


# Compile the GATT profile and generate picodmd.h in the build directory.
# Must come AFTER add_executable so the target exists.
pico_btstack_make_gatt_header(BLEReporter PUBLIC "${CMAKE_CURRENT_LIST_DIR}/picodmd.gatt")

target_include_directories(BLEReporter PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
)

target_compile_definitions(BLEReporter PRIVATE
    CYW43_LWIP=0
)

# Link the necessary SDK libraries
target_link_libraries(BLEReporter
    pico_stdlib
    pico_btstack_ble
    pico_btstack_cyw43
    pico_cyw43_arch_none
    pico_multicore
    hardware_gpio

    hardware_spi
    hardware_timer
)

# Enable USB and UART output for debugging
pico_enable_stdio_usb(BLEReporter 1)
pico_enable_stdio_uart(BLEReporter 1)

# Create hex, bin, and uf2 files
pico_add_extra_outputs(BLEReporter)
