# uno_2006_tu5 - ReXGlue Recompiled Project
#
# SDK boilerplate lives in generated/rexglue.cmake.

cmake_minimum_required(VERSION 3.25)
project(uno_2006_tu5 VERSION 1.6.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(generated/rexglue.cmake)

# Sources
set(UNO2006TU5_SOURCES
    src/main.cpp
    src/uno_avatars.cpp
    src/uno_avatar_model.cpp
    src/uno_custom_music.cpp
    src/uno_download_content.cpp
    src/uno_main_menu.cpp
    src/uno_progression.cpp
)

if(WIN32)
    add_executable(uno_2006_tu5 WIN32 ${UNO2006TU5_SOURCES})
elseif(ANDROID)
    if(NOT CMAKE_ANDROID_ARCH_ABI STREQUAL "arm64-v8a")
        message(FATAL_ERROR "UNO Android currently targets arm64-v8a.")
    endif()
    add_library(uno_2006_tu5 SHARED ${UNO2006TU5_SOURCES})
    target_compile_definitions(uno_2006_tu5 PRIVATE UNO_ANDROID_PORT=1 UNO_LINUX_STOCK_SDK=1 UNO_ANDROID_CAPTURE_BRIDGE=1)
    target_sources(uno_2006_tu5 PRIVATE src/uno_linux_camera_bridge.cpp src/uno_android_tv_remote.cpp)
    target_compile_definitions(uno_2006_tu5 PRIVATE REX_ANDROID_APP_ID="uno_2006_tu5")
    target_include_directories(uno_2006_tu5 PRIVATE
        "${REXSDK_DIR}/thirdparty/imgui"
        "${REXSDK_DIR}/thirdparty/xxHash")
    target_link_libraries(uno_2006_tu5 PRIVATE android log)
else()
    add_executable(uno_2006_tu5 ${UNO2006TU5_SOURCES})
    target_compile_definitions(uno_2006_tu5 PRIVATE UNO_LINUX_STOCK_SDK=1)
    option(UNO_LINUX_CAPTURE_BRIDGE "Enable the private SteamOS capture bridge" OFF)
    if(UNO_LINUX_CAPTURE_BRIDGE)
        target_compile_definitions(uno_2006_tu5 PRIVATE UNO_LINUX_CAPTURE_BRIDGE=1)
    endif()
    if(UNO_LINUX_RUNTIME_INCLUDE)
        target_include_directories(uno_2006_tu5 BEFORE PRIVATE "${UNO_LINUX_RUNTIME_INCLUDE}")
    endif()
    target_sources(uno_2006_tu5 PRIVATE src/uno_linux_camera_bridge.cpp src/uno_linux_function_table.cpp)
    target_link_options(uno_2006_tu5 PRIVATE
        "LINKER:--export-dynamic-symbol=_ZN3rex6memory6Memory23InitializeFunctionTableEjjjj"
        "LINKER:--export-dynamic-symbol=_ZN3rex6memory6Memory20DestroyFunctionTableEj")
endif()

rexglue_setup_target(uno_2006_tu5 GPU_PLUGINS xenos)

if(WIN32 AND UNO_LOCAL_BUILD_TOOLS)
    get_target_property(uno_sources uno_2006_tu5 SOURCES)
    list(FILTER uno_sources EXCLUDE REGEX "/share/rexglue/rex_app[.]cpp$")
    set_property(TARGET uno_2006_tu5 PROPERTY SOURCES "${uno_sources}")
    target_sources(uno_2006_tu5 PRIVATE "${UNO_LOCAL_BUILD_TOOLS}/bootstrap/rex_app.cpp")
    target_include_directories(uno_2006_tu5 BEFORE PRIVATE
        "${UNO_LOCAL_BUILD_TOOLS}/sdk-overlay")
endif()

include(thirdparty/rexglue_guide/CMakeLists.txt)
rexglue_guide_attach(uno_2006_tu5)

# RecompAchievements SDK e4646fba61fe46442ccbc87c1690a74dd9b73de5.
add_subdirectory(thirdparty/recomp_achievements/sdk EXCLUDE_FROM_ALL)
target_link_libraries(uno_2006_tu5 PRIVATE rl_achievements)
if(WIN32)
    target_link_libraries(uno_2006_tu5 PRIVATE shell32)
endif()
target_compile_definitions(uno_2006_tu5 PRIVATE UNO_TU5_BUILD_VERSION="${PROJECT_VERSION}")

# Owned input preparation runs on the build host, not the Android target.
if(NOT ANDROID)
    if(WIN32)
        add_executable(uno_2006_tu5_prepare src/uno_tu5_prepare.cpp)
    else()
        add_executable(uno_2006_tu5_prepare src/uno_linux_prepare.cpp)
    endif()
    target_compile_features(uno_2006_tu5_prepare PRIVATE cxx_std_23)
    if(WIN32)
        target_link_libraries(uno_2006_tu5_prepare PRIVATE winhttp shell32 user32)
    endif()
    set_target_properties(uno_2006_tu5_prepare PROPERTIES OUTPUT_NAME uno_2006_prepare)
endif()
set_target_properties(uno_2006_tu5 PROPERTIES OUTPUT_NAME uno_2006)

# rexauto-pch: parse the uno_2006_tu5_init.h monolith once, not once per TU
# (build perf; output-neutral -- a PCH caches the AST, not emitted code).
target_precompile_headers(uno_2006_tu5 PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/generated/default/uno_2006_tu5_init.h")

# rexauto-debug-diet: keep function symbols + line tables, drop the
# variable/type debug info that bloats the PDB and slows every relink
# (build perf; debug-info-only -- .text and codegen stay byte-identical).
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(uno_2006_tu5 PRIVATE $<$<CONFIG:RelWithDebInfo>:-gline-tables-only>)
endif()
