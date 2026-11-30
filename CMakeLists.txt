cmake_minimum_required(VERSION 3.22)
project(xh_telemetry LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(XH_TELEMETRY_PLATFORM "Compile FreeRTOS/HAL transports (firmware)" ON)
option(XH_TELEMETRY_LWIP "Compile lwIP TCP/UDP transports" OFF)

set(XH_TELEMETRY_SOURCES src/encode.cpp)

if(XH_TELEMETRY_PLATFORM)
    list(APPEND XH_TELEMETRY_SOURCES
        src/telemetry.cpp
        src/transports/uart.cpp
        src/transports/usb_cdc.cpp
        src/transports/lwip.cpp
    )
endif()

add_library(xh_telemetry STATIC ${XH_TELEMETRY_SOURCES})
target_include_directories(xh_telemetry PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

if(XH_TELEMETRY_LWIP)
    target_compile_definitions(xh_telemetry PUBLIC XH_TELEMETRY_LWIP=1)
endif()

# 平台头文件由上层注入（固件工程里为 br_includes / stm32cubemx）
if(TARGET br_includes)
    target_link_libraries(xh_telemetry PUBLIC br_includes)
elseif(TARGET stm32cubemx)
    target_link_libraries(xh_telemetry PUBLIC stm32cubemx)
endif()
