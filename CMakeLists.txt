# -----------------------------------------------------------------------------
# X-HiBer-Module-Telemetry —— JustFloat / FireWater / RawData 遥测编码与多管道发送。
#
# 依赖：X-HiBer-OS（必需）；X-HiBer-UART（UartTransport 出口）。
# 用法：
#   add_subdirectory(submodules/X-HiBer-OS)
#   add_subdirectory(submodules/X-HiBer-UART)
#   add_subdirectory(submodules/X-HiBer-Module-Telemetry)
#   target_link_libraries(app PRIVATE xhiber_telemetry)
#
# 家族铁律：不得依赖 LibXR。
# -----------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.20)

project(X-HiBer-Module-Telemetry VERSION 0.2.0 LANGUAGES C CXX)

set(XH_TELEMETRY_LIB_TYPE "STATIC" CACHE STRING "xhiber_telemetry library type: STATIC or OBJECT")
set_property(CACHE XH_TELEMETRY_LIB_TYPE PROPERTY STRINGS STATIC OBJECT)
if(NOT XH_TELEMETRY_LIB_TYPE MATCHES "^(STATIC|OBJECT)$")
    message(FATAL_ERROR "X-HiBer-Module-Telemetry: XH_TELEMETRY_LIB_TYPE must be STATIC or OBJECT")
endif()

option(XH_TELEMETRY_LWIP "Compile lwIP TCP/UDP transports" OFF)

# 编码器无任何依赖，始终编译；服务与出口按依赖目标存在与否裁剪。
set(XH_TELEMETRY_SOURCES src/encode.cpp)

if(TARGET xhiber_os)
    list(APPEND XH_TELEMETRY_SOURCES
        src/telemetry.cpp
        src/cans_source.cpp
    )
endif()
if(TARGET xhiber_uart)
    list(APPEND XH_TELEMETRY_SOURCES src/transports/uart.cpp)
endif()
if(XH_TELEMETRY_LWIP)
    list(APPEND XH_TELEMETRY_SOURCES src/transports/lwip.cpp)
endif()

add_library(xhiber_telemetry ${XH_TELEMETRY_LIB_TYPE} ${XH_TELEMETRY_SOURCES})
add_library(XH::telemetry ALIAS xhiber_telemetry)

target_include_directories(xhiber_telemetry PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

if(TARGET xhiber_os)
    target_link_libraries(xhiber_telemetry PUBLIC xhiber_os)
endif()
if(TARGET xhiber_uart)
    target_link_libraries(xhiber_telemetry PUBLIC xhiber_uart)
endif()
if(XH_TELEMETRY_LWIP)
    target_compile_definitions(xhiber_telemetry PUBLIC XH_TELEMETRY_LWIP=1)
    if(TARGET lwip)
        target_link_libraries(xhiber_telemetry PRIVATE lwip)
    endif()
endif()

# 固件工程（STM32CubeMX 生成）自动继承 HAL / CMSIS 头文件路径（DWT 预算计量等）
if(TARGET stm32cubemx)
    target_link_libraries(xhiber_telemetry PRIVATE stm32cubemx)
endif()

set_target_properties(xhiber_telemetry PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE OFF
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(xhiber_telemetry PRIVATE -Wall -Wextra)
endif()
