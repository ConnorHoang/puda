add_executable(worker
    main.c
    worker_bus.c
    compute.c
    mac_dsp.s

    ../common/core1.c
    ../common/nibble_bus.c
)

pico_generate_pio_header(worker
    ${CMAKE_CURRENT_LIST_DIR}/../common/nibble_bus.pio
)

target_include_directories(worker PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/../common
)

target_link_libraries(worker
    pico_stdlib
    pico_multicore
    hardware_dma
    hardware_pio

)

pico_enable_stdio_usb(worker 1)
pico_enable_stdio_uart(worker 0)

pico_add_extra_outputs(worker)
