cmake_minimum_required(VERSION 3.25)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(be_shield LANGUAGES C)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(shield_client
    client/main.c
    client/ioctl.c
    client/attach.c)

target_include_directories(shield_client PRIVATE include)
target_link_libraries(shield_client PRIVATE psapi)
set_property(TARGET shield_client PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")

if(MSVC)
    target_compile_options(shield_client PRIVATE /W4 /permissive-)
else()
    target_compile_options(shield_client PRIVATE -Wall -Wextra)
endif()

set(WDK_ROOT "$ENV{WDKContentRoot}")
if(NOT WDK_ROOT)
    set(WDK_ROOT "C:/Program Files (x86)/Windows Kits/10")
endif()

file(GLOB WDK_KM_HEADERS "${WDK_ROOT}/Include/*/km/wdm.h")
list(SORT WDK_KM_HEADERS)
list(LENGTH WDK_KM_HEADERS WDK_HEADER_COUNT)

if(WDK_HEADER_COUNT GREATER 0 AND MSVC)
    list(GET WDK_KM_HEADERS 0 WDK_KM_HEADER)
    get_filename_component(WDK_KM_DIR "${WDK_KM_HEADER}" DIRECTORY)
    get_filename_component(WDK_VERSION_DIR "${WDK_KM_DIR}" DIRECTORY)
    get_filename_component(WDK_VERSION "${WDK_VERSION_DIR}" NAME)
    set(WDK_LIB_DIR "${WDK_ROOT}/Lib/${WDK_VERSION}/km/x64")

    # A NuGet WDK ships km/shared but no ucrt; take ucrt/um from the installed SDK.
    set(SDK_INCLUDE_DIR "C:/Program Files (x86)/Windows Kits/10/Include/${WDK_VERSION}")
    if(NOT EXISTS "${SDK_INCLUDE_DIR}/ucrt")
        set(SDK_INCLUDE_DIR "${WDK_VERSION_DIR}")
    endif()

    add_library(be_shield_objs OBJECT
        src/driver.c
        src/dispatch.c
        src/ioctl.c
        src/copy.c
        src/exec.c
        src/refs.c
        src/walk.c
        src/hide.c
        src/module.c
        src/vad.c
        src/lock.c
        src/process.c
        src/protect.c
        src/loader.c
        src/kread.c
        src/hijack.c
        src/cloak.c)

    target_include_directories(be_shield_objs PRIVATE
        include
        "${WDK_KM_DIR}"
        "${WDK_VERSION_DIR}/shared"
        "${SDK_INCLUDE_DIR}/ucrt"
        "${SDK_INCLUDE_DIR}/um"
        "${SDK_INCLUDE_DIR}/shared")

    target_compile_definitions(be_shield_objs PRIVATE
        _KERNEL_MODE=1
        _AMD64_=1
        AMD64=1
        WIN32=100
        _WIN32_WINNT=0x0A00
        NTDDI_VERSION=0x0A000010)

    target_compile_options(be_shield_objs PRIVATE
        /W4 /permissive- /kernel /GS- /Zl /Oi /Oy-
        /D_CRT_SECURE_NO_WARNINGS)

    # CMake's DLL rule embeds a manifest, which link.exe rejects with /DRIVER.
    # Drive the kernel link directly instead.
    set(BE_SHIELD_SYS "${CMAKE_CURRENT_BINARY_DIR}/be_shield.sys")
    add_custom_command(
        OUTPUT "${BE_SHIELD_SYS}"
        COMMAND "${CMAKE_LINKER}" /nologo $<TARGET_OBJECTS:be_shield_objs>
                /OUT:${BE_SHIELD_SYS}
                /DRIVER /SUBSYSTEM:NATIVE /ENTRY:DriverEntry
                /NODEFAULTLIB /INCREMENTAL:NO
                /MERGE:.rdata=.text /MACHINE:X64
                ${WDK_LIB_DIR}/ntoskrnl.lib
                ${WDK_LIB_DIR}/wdmsec.lib
                ${WDK_LIB_DIR}/BufferOverflowK.lib
        DEPENDS be_shield_objs $<TARGET_OBJECTS:be_shield_objs>
        COMMAND_EXPAND_LISTS
        VERBATIM)

    add_custom_target(be_shield ALL DEPENDS "${BE_SHIELD_SYS}")
    add_dependencies(be_shield be_shield_objs)
else()
    message(STATUS "be_shield: WDK km headers not found; driver target skipped, client still builds.")
endif()
