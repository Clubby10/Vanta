cmake_minimum_required(VERSION 3.20)
project(vanta LANGUAGES C CXX)

if(NOT WIN32)
    message(FATAL_ERROR "Select a Windows toolchain in CLion, such as MinGW or MSVC.")
endif()

include(FetchContent)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS OFF)

FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.9b
    GIT_SHALLOW TRUE
    UPDATE_DISCONNECTED TRUE)
FetchContent_Declare(minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG v1.3.4
    GIT_SHALLOW TRUE
    UPDATE_DISCONNECTED TRUE)
FetchContent_MakeAvailable(imgui minhook)

add_library(dear_imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl2.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp)
target_include_directories(dear_imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_compile_definitions(dear_imgui PRIVATE IMGUI_IMPL_WIN32_DISABLE_GAMEPAD)
target_link_libraries(dear_imgui PUBLIC opengl32 gdi32 dwmapi imm32)

add_library(vanta_overlay STATIC src/overlay.cpp src/panel.cpp src/mouse.cpp)
target_compile_definitions(vanta_overlay PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_include_directories(vanta_overlay PUBLIC src)
target_link_libraries(vanta_overlay PUBLIC dear_imgui comctl32)

# LWJGL 2 exposes its mouse grab through Java. Only the headers are used.
if(NOT JAVA_HOME AND NOT DEFINED ENV{JAVA_HOME})
    find_program(VANTA_JAVAC javac)
    if(VANTA_JAVAC)
        get_filename_component(java_bin "${VANTA_JAVAC}" DIRECTORY)
        get_filename_component(JAVA_HOME "${java_bin}" DIRECTORY)
    endif()
endif()
find_package(JNI QUIET)
if(JNI_FOUND)
    target_include_directories(vanta_overlay PRIVATE ${JNI_INCLUDE_DIRS})
    target_compile_definitions(vanta_overlay PRIVATE VANTA_LWJGL2)
else()
    message(WARNING "JDK headers not found. Set JAVA_HOME for LWJGL 2 mouse support.")
endif()

add_library(vanta SHARED src/dllmain.cpp)
target_link_libraries(vanta PRIVATE vanta_overlay minhook)
if(MINGW)
    target_link_options(vanta PRIVATE -static $<$<CONFIG:Release>:-s>)
endif()

# Keep the output name vanta.dll with both MinGW and MSVC.
set_target_properties(vanta PROPERTIES PREFIX "")
add_custom_command(TARGET vanta POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${imgui_SOURCE_DIR}/LICENSE.txt" "$<TARGET_FILE_DIR:vanta>/LICENSE-imgui.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${minhook_SOURCE_DIR}/LICENSE.txt" "$<TARGET_FILE_DIR:vanta>/LICENSE-minhook.txt"
    VERBATIM)

option(VANTA_BUILD_PREVIEW "Build the local OpenGL preview and smoke test" OFF)
if(VANTA_BUILD_PREVIEW)
    enable_testing()
    add_executable(vanta_preview tests/preview.cpp)
    target_link_libraries(vanta_preview PRIVATE vanta_overlay)
    add_dependencies(vanta_preview vanta)
    if(MINGW)
        target_link_options(vanta_preview PRIVATE -static)
    endif()
    add_test(NAME overlay COMMAND vanta_preview --test)
    add_test(NAME presentation COMMAND vanta_preview --test-dll)
endif()
