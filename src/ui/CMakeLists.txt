cmake_minimum_required(VERSION 3.20)
project(BnnyUI LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(KDMAPPER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/kdmapper/kdmapper")

add_executable(BnnyUI WIN32
    main.cpp
    theme.cpp
    widgets.cpp
    rainfx.cpp
    "${KDMAPPER_DIR}/kdmapper.cpp"
    "${KDMAPPER_DIR}/intel_driver.cpp"
    "${KDMAPPER_DIR}/utils.cpp"
    "${KDMAPPER_DIR}/portable_executable.cpp"
    "${KDMAPPER_DIR}/service.cpp")

target_include_directories(BnnyUI PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../menu_core/be_shield/include"
    "${KDMAPPER_DIR}/include"
    "${KDMAPPER_DIR}")

target_compile_definitions(BnnyUI PRIVATE
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
    UNICODE
    _UNICODE)

target_compile_options(BnnyUI PRIVATE
    /W4 /permissive- /EHsc
    "/FI\"${CMAKE_CURRENT_SOURCE_DIR}/kd_prelude.h\"")

target_link_libraries(BnnyUI PRIVATE
    user32
    gdi32
    dwmapi
    shell32
    advapi32)

set_property(TARGET BnnyUI PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")

# Self-contained output: payloads sit next to the exe.
add_custom_command(TARGET BnnyUI POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/../menu_core/be_shield/build/be_shield.sys"
        "$<TARGET_FILE_DIR:BnnyUI>/be_shield.sys"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/../YimMenuV2/build/Release/YimMenuV2.dll"
        "$<TARGET_FILE_DIR:BnnyUI>/YimMenuV2.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/../inject/build/Release/BnnyInject.exe"
        "$<TARGET_FILE_DIR:BnnyUI>/BnnyInject.exe"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/../updater/build/Release/BnnyUpdater.exe"
        "$<TARGET_FILE_DIR:BnnyUI>/BnnyUpdater.exe"
    VERBATIM)
