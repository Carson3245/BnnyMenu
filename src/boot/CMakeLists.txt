cmake_minimum_required(VERSION 3.20)
project(BnnyBoot LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(KDMAPPER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/kdmapper/kdmapper")

add_executable(BnnyBoot
    main.cpp
    "${KDMAPPER_DIR}/kdmapper.cpp"
    "${KDMAPPER_DIR}/intel_driver.cpp"
    "${KDMAPPER_DIR}/utils.cpp"
    "${KDMAPPER_DIR}/portable_executable.cpp"
    "${KDMAPPER_DIR}/service.cpp")

target_include_directories(BnnyBoot PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../menu_core/be_shield/include"
    "${KDMAPPER_DIR}/include"
    "${KDMAPPER_DIR}")

target_compile_definitions(BnnyBoot PRIVATE
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
    UNICODE
    _UNICODE)

target_compile_options(BnnyBoot PRIVATE
    /W4 /permissive- /EHsc
    "/FI\"${CMAKE_CURRENT_SOURCE_DIR}/kd_prelude.h\"")

target_link_libraries(BnnyBoot PRIVATE advapi32 shell32)
set_property(TARGET BnnyBoot PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")

# Self-contained output: payloads sit next to the exe.
add_custom_command(TARGET BnnyBoot POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/../menu_core/be_shield/bin/be_shield.sys"
        "$<TARGET_FILE_DIR:BnnyBoot>/be_shield.sys"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/../proxy/build/Release/winmm.dll"
        "$<TARGET_FILE_DIR:BnnyBoot>/winmm.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/../../artifacts/YimMenuV2.dll"
        "$<TARGET_FILE_DIR:BnnyBoot>/YimMenuV2.dll"
    VERBATIM)
