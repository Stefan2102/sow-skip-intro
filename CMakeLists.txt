cmake_minimum_required(VERSION 3.24)

project(sow_skip_intro
    VERSION 1.0.0
    DESCRIPTION "sow-modloader plugin that skips the startup videos of Shadow of War"
    LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The game is 64-bit only; configure with an x64 toolchain.")
endif()
if(NOT MSVC)
    message(FATAL_ERROR "Only the MSVC toolchain is supported.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Static CRT: the plugin does not depend on the installed redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(SKIP_INTRO_BUILD_TESTS "Build unit tests" ON)

add_library(skip_intro_warnings INTERFACE)
target_compile_options(skip_intro_warnings INTERFACE /W4 /permissive- /utf-8)
target_compile_definitions(skip_intro_warnings INTERFACE
    WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)

set(SOW_MODLOADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../sow-modloader"
    CACHE PATH "Path to the sow-modloader repository")

if(NOT EXISTS "${SOW_MODLOADER_DIR}/include/sml/plugin_api.h")
    message(FATAL_ERROR
        "sow-modloader plugin API not found at '${SOW_MODLOADER_DIR}/include/sml/plugin_api.h'. "
        "Clone sow-modloader beside this repository or pass -DSOW_MODLOADER_DIR=<path>.")
endif()

if(NOT EXISTS "${SOW_MODLOADER_DIR}/thirdparty/imgui/imgui.cpp")
    message(FATAL_ERROR
        "sow-modloader Dear ImGui sources not found at '${SOW_MODLOADER_DIR}/thirdparty/imgui'.")
endif()

add_library(sml_api INTERFACE)
target_include_directories(sml_api INTERFACE "${SOW_MODLOADER_DIR}/include")

add_library(imgui_core STATIC
    "${SOW_MODLOADER_DIR}/thirdparty/imgui/imgui.cpp"
    "${SOW_MODLOADER_DIR}/thirdparty/imgui/imgui_draw.cpp"
    "${SOW_MODLOADER_DIR}/thirdparty/imgui/imgui_tables.cpp"
    "${SOW_MODLOADER_DIR}/thirdparty/imgui/imgui_widgets.cpp")
target_include_directories(imgui_core PUBLIC "${SOW_MODLOADER_DIR}/thirdparty/imgui")
target_compile_options(imgui_core PRIVATE /W0)

add_library(video_filter STATIC src/video_filter.cpp src/video_filter.h)
target_include_directories(video_filter PUBLIC src)
target_link_libraries(video_filter PRIVATE skip_intro_warnings)

add_library(skip_intro SHARED src/skip_intro.cpp)
target_link_libraries(skip_intro PRIVATE sml_api imgui_core video_filter skip_intro_warnings)
set_target_properties(skip_intro PROPERTIES OUTPUT_NAME "skip-intro")

install(TARGETS skip_intro RUNTIME DESTINATION mods/skip-intro)

if(SKIP_INTRO_BUILD_TESTS)
    enable_testing()
    add_executable(video_filter_test tests/video_filter_test.cpp)
    target_link_libraries(video_filter_test PRIVATE video_filter skip_intro_warnings)
    add_test(NAME video_filter_test COMMAND video_filter_test)
endif()
