cmake_minimum_required(VERSION 3.20)

project(BnnyUpdater LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "BnnyUpdater is a Windows-only console application")
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "BnnyUpdater targets x64; configure with -A x64")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(BnnyUpdater main.cpp)

target_compile_definitions(BnnyUpdater PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    _CRT_SECURE_NO_WARNINGS
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00)

if(MSVC)
    target_compile_options(BnnyUpdater PRIVATE /W4 /permissive- /utf-8 /EHsc)
    set_property(TARGET BnnyUpdater PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

target_link_libraries(BnnyUpdater PRIVATE winhttp bcrypt)

set_target_properties(BnnyUpdater PROPERTIES OUTPUT_NAME "BnnyUpdater")
