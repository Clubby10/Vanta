cmake_minimum_required(VERSION 3.20)
project(vanta LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "Select a Windows toolchain in CLion, such as MinGW or MSVC.")
endif()

add_library(vanta SHARED src/dllmain.cpp)
target_compile_features(vanta PRIVATE cxx_std_17)

# Keep the output name vanta.dll with both MinGW and MSVC.
set_target_properties(vanta PROPERTIES PREFIX "")
