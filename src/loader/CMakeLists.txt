cmake_minimum_required(VERSION 3.24)

project(BnnyLoader LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(BnnyLoader WIN32
    src/main.cpp
    src/injector.cpp)

target_include_directories(BnnyLoader PRIVATE src ../menu_core/be_shield/include)

target_compile_definitions(BnnyLoader PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00)

target_link_libraries(BnnyLoader PRIVATE
    user32
    gdi32
    msimg32
    advapi32
    comdlg32
    shell32
    dwmapi
    uxtheme
    psapi)

if (MSVC)
    target_compile_options(BnnyLoader PRIVATE /W4 /permissive- /utf-8)
endif()

set_target_properties(BnnyLoader PROPERTIES OUTPUT_NAME "BnnyLoader")
