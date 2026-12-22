cmake_minimum_required(VERSION 3.25)
project(menu_core LANGUAGES CXX C)

add_library(menu_core_offsets STATIC src/offsets.cpp)
target_include_directories(menu_core_offsets PUBLIC include)
target_compile_features(menu_core_offsets PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(menu_core_offsets PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(menu_core_offsets PRIVATE -Wall -Wextra)
endif()

option(MC_BUILD_BE_SHIELD "Build the be_shield driver and client" ON)
if(MC_BUILD_BE_SHIELD)
    add_subdirectory(be_shield)
endif()
