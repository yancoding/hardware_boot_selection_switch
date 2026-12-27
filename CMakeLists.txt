cmake_minimum_required(VERSION 3.12)

# Pull in SDK (must be before project)
include("$ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake")

project(pico_msd C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# Reserve the last 4KB flash sector for persisted boot selection settings.
set(BOOT_SELECTION_STORAGE_OFFSET 0x1FF000)
set(PICO_FLASH_SIZE_BYTES ${BOOT_SELECTION_STORAGE_OFFSET})

# Initialize the SDK
pico_sdk_init()

option(WIFI_ONLY "Monitor Wi-Fi association over CDC without MQTT" OFF)

add_executable(${PROJECT_NAME}
        main.c
        boot_storage.c
        msc_disk.c
        st7735.c
        tft_art.S
        usb_descriptors.c
)

# Reassemble the embedded artwork after a change to the binary strip data.
set_property(SOURCE tft_art.S PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tft_art.rgb565")

if(WIFI_ONLY)
    target_sources(${PROJECT_NAME} PRIVATE esp8285_wifi_only.c)
else()
    target_sources(${PROJECT_NAME} PRIVATE esp8285.c)
endif()

target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_compile_definitions(${PROJECT_NAME} PRIVATE
        BOOT_SELECTION_STORAGE_OFFSET=${BOOT_SELECTION_STORAGE_OFFSET}
)
# UART0 is dedicated to the ESP8285. Diagnostic output uses USB CDC.
pico_enable_stdio_uart(${PROJECT_NAME} 0)

target_link_libraries(${PROJECT_NAME}
        PRIVATE
        hardware_flash
        hardware_spi
        hardware_sync
        hardware_uart
        pico_stdlib
        tinyusb_device
        tinyusb_board
)
pico_add_extra_outputs(${PROJECT_NAME})
