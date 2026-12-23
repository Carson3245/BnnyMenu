cmake_minimum_required(VERSION 3.20.x)

include(cmake/cross-compile.cmake)

project(YimMenuV2 VERSION 0.0.1 DESCRIPTION "A new base using new C++ features optimised for speed and ease of use")

# Manual mapping bypasses the loader, so the CRT cannot allocate TLS blocks for
# new threads. The menu's function-local statics are initialized on one thread;
# turn off the TLS-backed thread-safe init.
add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/Zc:threadSafeInit->)

# libs
include(cmake/async-logger.cmake)
include(cmake/imgui.cmake)
include(cmake/json.cmake)
include(cmake/minhook.cmake)
include(cmake/luajit.cmake)

# source
set(SRC_DIR "${PROJECT_SOURCE_DIR}/src")
# CONFIGURE_DEPENDS: without it the file list is frozen at configure time and a
# new .cpp is silently absent from the project - the build links and the feature
# is missing from the binary. With it, adding a file re-runs the glob.
file(GLOB_RECURSE SRC_FILES CONFIGURE_DEPENDS
    "${SRC_DIR}/**.hpp"
    "${SRC_DIR}/**.cpp"    
)

add_library(${PROJECT_NAME} MODULE ${SRC_FILES})
set_property(TARGET ${PROJECT_NAME} PROPERTY CXX_STANDARD 23)

target_precompile_headers(${PROJECT_NAME} PUBLIC "${SRC_DIR}/common.hpp")

add_compile_definitions(
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    IMGUI_DEFINE_MATH_OPERATORS
)

message(STATUS "Setting up include directories.")
target_include_directories(${PROJECT_NAME} PRIVATE
    "${SRC_DIR}"
    "${imgui_SOURCE_DIR}"
    "${minhook_SOURCE_DIR}/include"
    "${minhook_SOURCE_DIR}/src/hde"
    "${luajit_SOURCE_DIR}/src"
    "${luajit_BINARY_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../menu_core/be_shield/include"
)

message(STATUS "Setting up linked libraries")
target_link_libraries(${PROJECT_NAME} PRIVATE
    # Project dependencies
    AsyncLogger
    imgui
    minhook
    nlohmann_json::nlohmann_json
    dbghelp

    # ImGui dependencies
    $<IF:$<BOOL:${CROSSCOMPILE}>,d3dcompiler_47,d3dcompiler>
    dwmapi
    gdi32
    libluajit
)

target_compile_options(${PROJECT_NAME} PRIVATE
    # Do not warn about non-reproducible code
    $<$<COMPILE_LANG_AND_ID:C,Clang>:-Wno-date-time>
    $<$<COMPILE_LANG_AND_ID:CXX,Clang>:-Wno-date-time>
)

# The mapper resolves the import table inside the target before the image runs.
# A dependency the target has not loaded forces LoadLibraryA on a hijacked
# thread; a thread suspended inside the loader then deadlocks on the loader lock
# it already holds. Delay-load the two modules GTA has not loaded at the main
# menu, so the first call resolves them on a healthy thread.
target_link_options(${PROJECT_NAME} PRIVATE
    "/DELAYLOAD:winhttp.dll"
    "/DELAYLOAD:d3dcompiler_47.dll"
)
target_link_libraries(${PROJECT_NAME} PRIVATE delayimp)

# GameOffsets.cpp is picked up by the src glob.
# re-glob
