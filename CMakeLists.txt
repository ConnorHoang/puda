cmake_minimum_required(VERSION 3.13)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.0)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.0)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
# build against the pinned submodule,
set(PICO_SDK_PATH ${CMAKE_CURRENT_LIST_DIR}/lib/pico-sdk)
set(PICO_BOARD pico2 CACHE STRING "Board type")

include(pico_sdk_import.cmake)
project(puda C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

add_executable(
    puda
    src/main.c
    src/core1.c
    src/drivers/nibble_rx.c
)

target_include_directories(puda PRIVATE src)

target_link_libraries(
    puda
    pico_stdlib
    pico_multicore
    hardware_dma
    hardware_pio
)

pico_generate_pio_header(puda ${CMAKE_CURRENT_LIST_DIR}/src/drivers/nibble_rx.pio)

pico_enable_stdio_usb(puda 1)
pico_enable_stdio_uart(puda 0)
pico_add_extra_outputs(puda)
