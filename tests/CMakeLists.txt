# SPDX-License-Identifier: LGPL-3.0-or-later
# 主机单测：编码 / 环形缓冲 / 遥测服务全链路（X-HiBer-OS 与 X-HiBer-UART 用桩）。
cmake_minimum_required(VERSION 3.20)
project(xh_telemetry_tests LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(XH_OS_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../X-HiBer-OS/Interface/include"
    CACHE PATH "X-HiBer-OS Interface include directory")
set(XH_UART_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../X-HiBer-UART/include"
    CACHE PATH "X-HiBer-UART include directory")

enable_testing()

add_executable(test_encode_ring
    test_encode_ring.cpp
    xh_stubs.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/encode.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/telemetry.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/cans_source.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/transports/uart.cpp
)
target_include_directories(test_encode_ring PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
    ${XH_OS_INCLUDE_DIR}
    ${XH_UART_INCLUDE_DIR}
)
target_compile_options(test_encode_ring PRIVATE -Wall -Wextra)

add_test(NAME encode_ring COMMAND test_encode_ring)
