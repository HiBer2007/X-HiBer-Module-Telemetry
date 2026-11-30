cmake_minimum_required(VERSION 3.22)
project(xh_telemetry_tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

enable_testing()

add_executable(test_encode_ring test_encode_ring.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../src/encode.cpp)
target_include_directories(test_encode_ring PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../include)
add_test(NAME encode_ring COMMAND test_encode_ring)
