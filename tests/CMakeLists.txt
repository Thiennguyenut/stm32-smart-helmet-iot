cmake_minimum_required(VERSION 3.20)
project(helmet_host_tests LANGUAGES C)
set(CMAKE_C_STANDARD 11)
enable_testing()
set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src)
set(WARN -Wall -Wextra -Werror -Wformat=2 -Wno-missing-field-initializers -Wno-missing-braces)

# Logic thuần: cảnh báo, MQ-2, telemetry, parser AT, PPG
add_executable(logic_tests logic_tests.c ${SRC}/app/app_logic.c ${SRC}/drivers/esp_protocol.c
    ${SRC}/drivers/blynk_protocol.c)
target_include_directories(logic_tests PRIVATE ${SRC}/app ${SRC}/drivers ../config)
target_compile_options(logic_tests PRIVATE ${WARN})
target_compile_definitions(logic_tests PRIVATE HELMET_HOST_TEST=1)
target_link_libraries(logic_tests PRIVATE m)
add_test(NAME logic_tests COMMAND logic_tests)

# Driver chạy với tầng phần cứng giả (tests/fakes/platform.h)
add_executable(driver_tests driver_tests.c
    ${SRC}/app/sensors.c ${SRC}/app/app_logic.c ${SRC}/app/command.c ${SRC}/app/cloud.c
    ${SRC}/drivers/max30102.c ${SRC}/drivers/mpu6050.c ${SRC}/drivers/dht11.c
    ${SRC}/drivers/esp8266.c ${SRC}/drivers/esp_protocol.c ${SRC}/drivers/blynk_protocol.c)
target_include_directories(driver_tests PRIVATE fakes ${SRC}/app ${SRC}/drivers ../config)
target_compile_options(driver_tests PRIVATE ${WARN})
target_compile_definitions(driver_tests PRIVATE HELMET_HOST_TEST=1 WIFI_SSID="host-test" WIFI_PASSWORD="fake-test-password"
    BLYNK_AUTH_TOKEN="test-token-0123456789abcdefghijk" BLYNK_TEMPLATE_ID="TMPLtest"
    # Test bật đủ mọi datastream / nút / event (firmware thật chỉ bật V0-V5 theo template nhóm)
    BLYNK_PIN_TEMP=0 BLYNK_PIN_HUMIDITY=1 BLYNK_PIN_GAS=2 BLYNK_PIN_HR=3 BLYNK_PIN_SPO2=4
    BLYNK_PIN_PITCH=5 BLYNK_PIN_ROLL=6 BLYNK_PIN_ALARM=7 BLYNK_PIN_STATUS=8 BLYNK_PIN_FALL=9
    BLYNK_PIN_LED=10 BLYNK_PIN_SIM_FALL=11 BLYNK_PIN_SIM_SMOKE=12 BLYNK_PIN_CLEAR=13
    BLYNK_PIN_SIM_VITALS=14 BLYNK_PIN_SMOKE=15
    BLYNK_EVENT_FALL="fall_alarm" BLYNK_EVENT_SMOKE="smoke_alarm")
target_link_libraries(driver_tests PRIVATE m)
add_test(NAME driver_tests COMMAND driver_tests)
set_tests_properties(logic_tests driver_tests PROPERTIES TIMEOUT 10)
