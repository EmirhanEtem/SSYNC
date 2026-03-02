cmake_minimum_required(VERSION 3.18)
project(auramix_engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(auramix_engine SHARED
    AudioEngine.cpp
    OboeAudioStream.cpp
    AudioBridge.cpp
)

find_library(log-lib log)
find_library(android-lib android)
target_link_libraries(auramix_engine ${log-lib} ${android-lib})

# Oboe — fetched at build time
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
