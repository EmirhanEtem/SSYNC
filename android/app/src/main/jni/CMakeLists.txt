cmake_minimum_required(VERSION 3.13)
project(appmodules)

# React Native New Architecture setup (MUST come first)
include(${REACT_ANDROID_DIR}/cmake-utils/ReactNative-application.cmake)

# ── AuraMix native audio engine ──────────────────────────────────────────
# Our library lives in ../cpp/ relative to this jni/ directory
set(AURAMIX_CPP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../cpp")

add_library(auramix_engine SHARED
    ${AURAMIX_CPP_DIR}/AudioEngine.cpp
    ${AURAMIX_CPP_DIR}/OboeAudioStream.cpp
    ${AURAMIX_CPP_DIR}/AudioBridge.cpp
)

target_include_directories(auramix_engine PRIVATE ${AURAMIX_CPP_DIR})

find_library(log-lib log)
find_library(android-lib android)
target_link_libraries(auramix_engine ${log-lib} ${android-lib})

# Oboe — fetched at build time for ultra-low-latency audio
include(FetchContent)
FetchContent_Declare(oboe
    GIT_REPOSITORY https://github.com/google/oboe.git
    GIT_TAG        1.9.0
)
FetchContent_MakeAvailable(oboe)
target_link_libraries(auramix_engine oboe)

# TFLite (optional) — set -DAURAMIX_TFLITE_DIR=<path> to enable
if(DEFINED AURAMIX_TFLITE_DIR AND EXISTS "${AURAMIX_TFLITE_DIR}")
    message(STATUS "AuraMix: TFLite enabled from ${AURAMIX_TFLITE_DIR}")
    target_compile_definitions(auramix_engine PRIVATE AURAMIX_TFLITE)
    target_include_directories(auramix_engine PRIVATE "${AURAMIX_TFLITE_DIR}/include")
    add_library(tflite_c SHARED IMPORTED)
    set_target_properties(tflite_c PROPERTIES
        IMPORTED_LOCATION "${AURAMIX_TFLITE_DIR}/lib/${ANDROID_ABI}/libtensorflowlite_c.so"
    )
    target_link_libraries(auramix_engine tflite_c)
else()
    message(STATUS "AuraMix: TFLite NOT enabled — passthrough mode")
endif()

target_compile_definitions(auramix_engine PRIVATE AURAMIX_PLATFORM_ANDROID)
target_compile_options(auramix_engine PRIVATE -O3 -ffast-math -fno-exceptions -fno-rtti -Wall -Wextra)
