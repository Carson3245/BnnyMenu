cmake_minimum_required(VERSION 3.20)
project(drvmap LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------- WDK lookup --
set(WDK_ROOT "" CACHE PATH "WDK content root (the directory holding Include/ and Lib/)")

if(NOT WDK_ROOT)
    if(DEFINED ENV{WDKContentRoot} AND EXISTS "$ENV{WDKContentRoot}/Include")
        set(WDK_ROOT "$ENV{WDKContentRoot}")
    elseif(EXISTS "$ENV{TEMP}/opencode/wdk/pkg/c/Include")
        set(WDK_ROOT "$ENV{TEMP}/opencode/wdk/pkg/c")
    elseif(EXISTS "C:/Program Files (x86)/Windows Kits/10/Include")
        set(WDK_ROOT "C:/Program Files (x86)/Windows Kits/10")
    endif()
endif()

file(GLOB WDK_KM_HEADERS "${WDK_ROOT}/Include/*/km/wdm.h")
list(SORT WDK_KM_HEADERS)
list(LENGTH WDK_KM_HEADERS WDK_HEADER_COUNT)

if(NOT MSVC OR WDK_HEADER_COUNT EQUAL 0)
    message(FATAL_ERROR "drvmap: WDK km headers not found under '${WDK_ROOT}'. Set -DWDK_ROOT=<WDK content root>.")
endif()

list(GET WDK_KM_HEADERS 0 WDK_KM_HEADER)
get_filename_component(WDK_KM_DIR "${WDK_KM_HEADER}" DIRECTORY)
get_filename_component(WDK_VERSION_DIR "${WDK_KM_DIR}" DIRECTORY)
get_filename_component(WDK_VERSION "${WDK_VERSION_DIR}" NAME)
set(WDK_LIB_DIR "${WDK_ROOT}/Lib/${WDK_VERSION}/km/x64")

if(NOT EXISTS "${WDK_LIB_DIR}/ntoskrnl.lib")
    message(FATAL_ERROR "drvmap: kernel libs missing at '${WDK_LIB_DIR}'.")
endif()

# The NuGet WDK stage may ship no ucrt/um; take those from the installed SDK.
set(SDK_INCLUDE_DIR "C:/Program Files (x86)/Windows Kits/10/Include/${WDK_VERSION}")
if(NOT EXISTS "${SDK_INCLUDE_DIR}/ucrt")
    set(SDK_INCLUDE_DIR "${WDK_VERSION_DIR}")
endif()

# --------------------------------------------------------------- driver build --
add_library(benchmem_objs OBJECT
    drv/driver.c
    drv/dispatch.c
    drv/mem.c)

target_include_directories(benchmem_objs PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${WDK_KM_DIR}"
    "${WDK_VERSION_DIR}/shared"
    "${SDK_INCLUDE_DIR}/ucrt"
    "${SDK_INCLUDE_DIR}/um"
    "${SDK_INCLUDE_DIR}/shared")

target_compile_definitions(benchmem_objs PRIVATE
    _KERNEL_MODE=1
    _AMD64_=1
    AMD64=1
    WIN32=100
    _WIN32_WINNT=0x0A00
    NTDDI_VERSION=0x0A000010)

target_compile_options(benchmem_objs PRIVATE
    /W4 /permissive- /kernel /GS- /Zl /Oi /Oy-
    /D_CRT_SECURE_NO_WARNINGS)

# CMake's DLL manifest rule conflicts with /DRIVER; drive the kernel link directly.
set(BENCHMEM_SYS "${CMAKE_CURRENT_BINARY_DIR}/BenchMem.sys")
add_custom_command(
    OUTPUT "${BENCHMEM_SYS}"
    COMMAND "${CMAKE_LINKER}" /nologo $<TARGET_OBJECTS:benchmem_objs>
            /OUT:${BENCHMEM_SYS}
            /DRIVER /SUBSYSTEM:NATIVE /ENTRY:DriverEntry
            /NODEFAULTLIB /INCREMENTAL:NO /MACHINE:X64
            /MERGE:.rdata=.text
            "${WDK_LIB_DIR}/ntoskrnl.lib"
            "${WDK_LIB_DIR}/wdmsec.lib"
            "${WDK_LIB_DIR}/BufferOverflowK.lib"
    DEPENDS benchmem_objs $<TARGET_OBJECTS:benchmem_objs>
    COMMAND_EXPAND_LISTS
    VERBATIM)

add_custom_target(benchmem ALL DEPENDS "${BENCHMEM_SYS}")

# ---------------------------------------------------------------- mapper build --
set(KDMAPPER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/kdmapper/kdmapper")

add_executable(bench_mapper
    mapper/main.cpp
    "${KDMAPPER_DIR}/kdmapper.cpp"
    "${KDMAPPER_DIR}/intel_driver.cpp"
    "${KDMAPPER_DIR}/utils.cpp"
    "${KDMAPPER_DIR}/portable_executable.cpp"
    "${KDMAPPER_DIR}/service.cpp")

target_include_directories(bench_mapper PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${KDMAPPER_DIR}/include"
    "${KDMAPPER_DIR}")

target_compile_definitions(bench_mapper PRIVATE
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS)

target_compile_options(bench_mapper PRIVATE
    /W4 /permissive- /EHsc
    "/FI\"${CMAKE_CURRENT_SOURCE_DIR}/mapper/prelude.h\"")
target_link_libraries(bench_mapper PRIVATE advapi32)
set_property(TARGET bench_mapper PROPERTY MSVC_RUNTIME_LIBRARY
    "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_dependencies(bench_mapper benchmem)
