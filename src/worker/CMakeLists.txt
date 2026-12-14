add_executable(worker
    main.c
    worker_comm.c
    compute.c
    core1.c
    drivers/nibble_rx.c
)

target_include_directories(worker PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/drivers
)

target_link_libraries(worker
    pico_stdlib
    pico_multicore
    hardware_dma
    hardware_pio
)

pico_generate_pio_header(worker
    ${CMAKE_CURRENT_LIST_DIR}/drivers/nibble_rx.pio
)

pico_enable_stdio_usb(worker 1)
pico_enable_stdio_uart(worker 0)

pico_add_extra_outputs(worker)
