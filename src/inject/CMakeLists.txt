cmake_minimum_required(VERSION 3.20)
project(BnnyInject LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(bnny_inject_lib STATIC main.cpp)

target_include_directories(bnny_inject_lib PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../menu_core/be_shield/include")

target_compile_definitions(bnny_inject_lib PRIVATE
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
    UNICODE
    _UNICODE)

target_compile_options(bnny_inject_lib PRIVATE /W4 /permissive- /EHsc)
