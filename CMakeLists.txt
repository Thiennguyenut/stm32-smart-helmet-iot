cmake_minimum_required(VERSION 3.20)
project(smart_helmet LANGUAGES C ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXECUTABLE_SUFFIX ".elf")
set(HAL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor/Drivers/STM32F1xx_HAL_Driver")
set(CMSIS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor/Drivers/CMSIS")
add_library(stm32_hal STATIC
    ${HAL_DIR}/Src/stm32f1xx_hal.c
    ${HAL_DIR}/Src/stm32f1xx_hal_cortex.c
    ${HAL_DIR}/Src/stm32f1xx_hal_rcc.c
    ${HAL_DIR}/Src/stm32f1xx_hal_rcc_ex.c
    ${HAL_DIR}/Src/stm32f1xx_hal_flash.c
    ${HAL_DIR}/Src/stm32f1xx_hal_flash_ex.c
    ${HAL_DIR}/Src/stm32f1xx_hal_gpio.c
    ${HAL_DIR}/Src/stm32f1xx_hal_gpio_ex.c
    ${HAL_DIR}/Src/stm32f1xx_hal_dma.c
    ${HAL_DIR}/Src/stm32f1xx_hal_i2c.c
    ${HAL_DIR}/Src/stm32f1xx_hal_adc.c
    ${HAL_DIR}/Src/stm32f1xx_hal_adc_ex.c
    ${HAL_DIR}/Src/stm32f1xx_hal_pwr.c)
target_include_directories(stm32_hal PUBLIC config src/app src/drivers src/platform ${HAL_DIR}/Inc
    ${HAL_DIR}/Inc/Legacy ${CMSIS_DIR}/Include ${CMSIS_DIR}/Device/ST/STM32F1xx/Include)
target_compile_definitions(stm32_hal PUBLIC USE_HAL_DRIVER STM32F103xB)
target_compile_options(stm32_hal PUBLIC -mcpu=cortex-m3 -mthumb
    -ffunction-sections -fdata-sections -fno-common -g3)
target_compile_options(stm32_hal PRIVATE -Wall -Wextra)
add_executable(smart_helmet
    src/main.c
    src/app/app_logic.c src/app/command.c src/app/sensors.c src/app/cloud.c
    src/drivers/mpu6050.c src/drivers/max30102.c src/drivers/dht11.c
    src/drivers/esp8266.c src/drivers/esp_protocol.c src/drivers/blynk_protocol.c
    src/platform/platform.c
    board/system_stm32f1xx.c board/startup_stm32f103c8.S)
target_link_libraries(smart_helmet PRIVATE stm32_hal m)
# Bản để nộp (tools/build.ps1 -Snapshot): không đọc config/user_config.private.h
option(HELMET_PUBLIC_BUILD "Build without Wi-Fi password / Blynk token" OFF)
if(HELMET_PUBLIC_BUILD)
    target_compile_definitions(smart_helmet PRIVATE HELMET_PUBLIC_BUILD)
endif()
target_compile_options(smart_helmet PRIVATE -Wall -Wextra -Werror -Wformat=2 -fstack-usage)
set_target_properties(smart_helmet PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/board/stm32f103c8.ld")
target_link_options(smart_helmet PRIVATE -mcpu=cortex-m3 -mthumb -nostartfiles
    --specs=nano.specs --specs=nosys.specs
    "-T${CMAKE_CURRENT_SOURCE_DIR}/board/stm32f103c8.ld"
    -Wl,--gc-sections -Wl,--print-memory-usage -Wl,-z,noexecstack
    "-Wl,-Map=${CMAKE_BINARY_DIR}/bin/smart_helmet.map")
add_custom_command(TARGET smart_helmet POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:smart_helmet> "${CMAKE_BINARY_DIR}/bin/smart_helmet.hex"
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:smart_helmet> "${CMAKE_BINARY_DIR}/bin/smart_helmet.bin"
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:smart_helmet> VERBATIM)
