cmake_minimum_required(VERSION 3.20)
project(BnnyInject LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(BnnyInject main.cpp)

target_include_directories(BnnyInject PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../menu_core/be_shield/include")

target_compile_definitions(BnnyInject PRIVATE
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
    UNICODE
    _UNICODE)

target_compile_options(BnnyInject PRIVATE /W4 /permissive- /EHsc)

target_link_libraries(BnnyInject PRIVATE psapi)

set_property(TARGET BnnyInject PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
