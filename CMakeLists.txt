cmake_minimum_required(VERSION 3.20)
project(SurfaceBloodLock VERSION 1.0.0 LANGUAGES CXX)

# Kerosene addon for GTA VI (Xbox Series build 1.0.2.1), built on ViceHook.
# Produces SurfaceBloodLock.asi (x64 DLL, static CRT) that links against ViceHook.lib.
#
# Build (from an x64 "Developer Command Prompt" or any shell with Visual Studio 2022 installed):
#   cmake -S . -B build -G "Visual Studio 17 2022" -A x64
#   cmake --build build --config Release
# Result: build/Release/SurfaceBloodLock.asi

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "SurfaceBloodLock is a 64-bit Windows addon: configure with MSVC x64 "
                        "(for example -G \"Visual Studio 17 2022\" -A x64).")
endif()

# ---- ViceHook import library -----------------------------------------------------------------------------------------
# third_party/vicehook/ViceHook.lib is the import library generated from Kerosene's copy of
# ViceHook.def (ViceHook SDK 0.29.2). If the .lib is missing, regenerate it with lib.exe.
set(VICEHOOK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/vicehook")
set(VICEHOOK_LIB "${VICEHOOK_DIR}/ViceHook.lib")
set(VICEHOOK_DEF "${VICEHOOK_DIR}/ViceHook.def")
if(NOT EXISTS "${VICEHOOK_LIB}")
    find_program(MSVC_LIB NAMES lib lib.exe)
    if(NOT MSVC_LIB)
        message(FATAL_ERROR "ViceHook.lib is missing and lib.exe was not found to build it from ViceHook.def.")
    endif()
    add_custom_command(
        OUTPUT "${VICEHOOK_LIB}"
        COMMAND "${MSVC_LIB}" /nologo /machine:x64 "/def:${VICEHOOK_DEF}" "/out:${VICEHOOK_LIB}"
        DEPENDS "${VICEHOOK_DEF}"
        COMMENT "Generating ViceHook.lib from ViceHook.def"
        VERBATIM)
    add_custom_target(vicehook_import_lib DEPENDS "${VICEHOOK_LIB}")
endif()

# ---- The addon --------------------------------------------------------------------------------------------------------
add_library(SurfaceBloodLock SHARED
    src/SurfaceBloodLock.cpp
    third_party/kerosene/kerosene_addon.h
    third_party/vicehook/inc/main.h
    third_party/vicehook/inc/nativecaller.h
    third_party/vicehook/inc/natives.h
    third_party/vicehook/inc/types.h)

if(TARGET vicehook_import_lib)
    add_dependencies(SurfaceBloodLock vicehook_import_lib)
endif()

set_target_properties(SurfaceBloodLock PROPERTIES
    PREFIX ""
    OUTPUT_NAME "SurfaceBloodLock"
    SUFFIX ".asi"
    MSVC_RUNTIME_LIBRARY "MultiThreaded")

target_compile_definitions(SurfaceBloodLock PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS)

target_compile_options(SurfaceBloodLock PRIVATE /utf-8)

target_include_directories(SurfaceBloodLock PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/kerosene"
    "${VICEHOOK_DIR}/inc")

target_link_libraries(SurfaceBloodLock PRIVATE "${VICEHOOK_LIB}")
