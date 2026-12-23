cmake_minimum_required(VERSION 3.20)
project(kdmapper_lib LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(kdmapper_lib STATIC
    kdmapper/kdmapper.cpp
    kdmapper/intel_driver.cpp
    kdmapper/KDSymbolsHandler.cpp
    kdmapper/portable_executable.cpp
    kdmapper/service.cpp
    kdmapper/utils.cpp
    bnny_map.cpp)

target_include_directories(kdmapper_lib PRIVATE
    kdmapper
    kdmapper/include)
target_include_directories(kdmapper_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_definitions(kdmapper_lib PRIVATE
    KDLIBMODE
    UNICODE
    _UNICODE
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
    DISABLE_OUTPUT)

target_compile_options(kdmapper_lib PRIVATE /W3 /permissive- /EHsc)
