cmake_minimum_required(VERSION 3.20)
project(bnny_proxy LANGUAGES CXX)

add_library(winmm SHARED dllmain.cpp)
set_target_properties(winmm PROPERTIES
    PREFIX ""
    OUTPUT_NAME "winmm"
    SUFFIX ".dll"
)
set_property(TARGET winmm PROPERTY CXX_STANDARD 20)
target_link_libraries(winmm PRIVATE kernel32)
