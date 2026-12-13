# =============================================================================
#  HXEngine 1.0.0 - Vulkan 2D/3D Engine (Win64 / Android)
# =============================================================================
cmake_minimum_required(VERSION 3.22)
project(HXEngine VERSION 1.0.0 LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

# -----------------------------------------------------------------------------
# Options
# -----------------------------------------------------------------------------
option(HX_BUILD_EDITOR        "Build HXEditor"                    ON)
option(HX_ANDROID_EDITOR      "Build the Android editor JNI library" OFF)
option(HX_BUILD_RUNTIME       "Build the runtime executable"       ON)
option(HX_ENABLE_VALIDATION   "Enable Vulkan validation by default" OFF)
option(HX_STATIC_CRT          "Link the MSVC runtime statically (self-contained tools)" ON)
set(HX_VULKAN_VERSION "1.2" CACHE STRING "Default Vulkan API version: 1.0 1.1 1.2 1.3 1.4")
set_property(CACHE HX_VULKAN_VERSION PROPERTY STRINGS "1.0" "1.1" "1.2" "1.3" "1.4")

if(HX_VULKAN_VERSION STREQUAL "1.0")
    set(HX_VK_MINOR 0)
elseif(HX_VULKAN_VERSION STREQUAL "1.1")
    set(HX_VK_MINOR 1)
elseif(HX_VULKAN_VERSION STREQUAL "1.2")
    set(HX_VK_MINOR 2)
elseif(HX_VULKAN_VERSION STREQUAL "1.3")
    set(HX_VK_MINOR 3)
elseif(HX_VULKAN_VERSION STREQUAL "1.4")
    set(HX_VK_MINOR 4)
else()
    message(FATAL_ERROR "Unsupported HX_VULKAN_VERSION='${HX_VULKAN_VERSION}' (expected 1.0 .. 1.4)")
endif()
math(EXPR HX_VK_API_VERSION "4194304 + ${HX_VK_MINOR} * 4096")

# -----------------------------------------------------------------------------
# Platform
# -----------------------------------------------------------------------------
if(ANDROID)
    set(HX_PLATFORM "Android")
    set(HX_PLATFORM_ANDROID TRUE)
    set(HX_BUILD_EDITOR OFF CACHE BOOL "HXEditor is a Win64 tool" FORCE)
    set(HX_BUILD_RUNTIME OFF CACHE BOOL "Android builds the runtime shared library" FORCE)
elseif(WIN32)
    set(HX_PLATFORM "Windows")
    set(HX_PLATFORM_WINDOWS TRUE)
else()
    message(FATAL_ERROR "HXEngine 1.0.0 supports Win64 and Android only.")
endif()

message(STATUS "HXEngine ${PROJECT_VERSION} | platform=${HX_PLATFORM} | Vulkan target=${HX_VULKAN_VERSION} (0x${HX_VK_API_VERSION})")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Make the Win64 tools self-contained so the MSI does not require the
# Visual C++ 2015-2022 redistributable. Set -DHX_STATIC_CRT=OFF if the host
# application must share the DLL runtime.
if(MSVC AND HX_STATIC_CRT)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/$<CONFIG>")
if(ANDROID)
    # Let Gradle's externalNativeBuild own the Android artifact layout.
    unset(CMAKE_RUNTIME_OUTPUT_DIRECTORY)
    unset(CMAKE_LIBRARY_OUTPUT_DIRECTORY)
    unset(CMAKE_ARCHIVE_OUTPUT_DIRECTORY)
endif()

# -----------------------------------------------------------------------------
# Vulkan SDK / shader compiler
# -----------------------------------------------------------------------------
if(WIN32)
    if(NOT DEFINED ENV{VULKAN_SDK})
        file(GLOB _vulkan_sdk_dirs "C:/VulkanSDK/*")
        list(FILTER _vulkan_sdk_dirs INCLUDE REGEX "[0-9]+\\.[0-9]+\\.[0-9]+\\.[0-9]+$")
        if(_vulkan_sdk_dirs)
            list(SORT _vulkan_sdk_dirs COMPARE NATURAL ORDER DESCENDING)
            list(GET _vulkan_sdk_dirs 0 _vulkan_sdk_latest)
            set(ENV{VULKAN_SDK} "${_vulkan_sdk_latest}")
            message(STATUS "Vulkan SDK auto-detected: ${_vulkan_sdk_latest}")
        endif()
    endif()
    find_package(Vulkan REQUIRED)
    message(STATUS "Vulkan headers: ${Vulkan_INCLUDE_DIR}")
    message(STATUS "Vulkan library: ${Vulkan_LIBRARY}")
endif()

find_program(HX_GLSLC NAMES glslc glslc.exe
    HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin" "C:/VulkanSDK/1.4.357.0/Bin")
if(NOT HX_GLSLC AND DEFINED Vulkan_GLSLC_EXECUTABLE)
    set(HX_GLSLC "${Vulkan_GLSLC_EXECUTABLE}")
endif()
if(NOT HX_GLSLC)
    message(FATAL_ERROR "glslc not found. Install the Vulkan SDK and set VULKAN_SDK.")
endif()
message(STATUS "glslc: ${HX_GLSLC}")

# -----------------------------------------------------------------------------
# Generated build configuration
# -----------------------------------------------------------------------------
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/HXCore/include/HXCore/BuildConfig.h.in"
    "${CMAKE_BINARY_DIR}/generated/HXCore/BuildConfig.h"
    @ONLY)

# Application icon (also used by the MSI installer / shortcuts).
set(HX_APP_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/Installer/Assets/HXEngine.ico")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/Platform/Windows/HXEngine.rc.in"
    "${CMAKE_BINARY_DIR}/generated/HXEngine.rc"
    @ONLY)

# -----------------------------------------------------------------------------
# Global compile options
# -----------------------------------------------------------------------------
add_library(HXEngineOptions INTERFACE)
target_include_directories(HXEngineOptions INTERFACE
    "${CMAKE_BINARY_DIR}/generated"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/HXCore/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/HXRHI/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/HXRender/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/HXRuntime/include")

if(MSVC)
    target_compile_options(HXEngineOptions INTERFACE
        /utf-8 /permissive- /W4 /EHsc /MP
        /wd4100 /wd4189 /wd4244 /wd4267 /wd4324 /wd4819)
    target_compile_definitions(HXEngineOptions INTERFACE
        _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
else()
    target_compile_options(HXEngineOptions INTERFACE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
endif()

# -----------------------------------------------------------------------------
# HXCore
# -----------------------------------------------------------------------------
add_library(HXCore STATIC
    Source/HXCore/src/Platform.cpp
    Source/HXCore/src/Log.cpp
    Source/HXCore/src/Config.cpp
    Source/HXCore/src/FileSystem.cpp
    Source/HXCore/src/Project.cpp
    Source/HXCore/src/AssetDatabase.cpp
    Source/HXCore/src/Process.cpp
    Source/HXCore/src/Toolchain.cpp
    Source/HXCore/src/ResourcePacks.cpp
    Source/HXCore/src/Window.cpp
    Source/HXCore/src/Timer.cpp)
target_include_directories(HXCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Source/HXCore/include")
target_link_libraries(HXCore PUBLIC HXEngineOptions)
if(WIN32)
    target_link_libraries(HXCore PUBLIC user32 gdi32 shell32)
endif()
if(ANDROID)
    target_link_libraries(HXCore PUBLIC android log)
endif()

# -----------------------------------------------------------------------------
# HXRHI (pure Vulkan)
# -----------------------------------------------------------------------------
add_library(HXRHI STATIC
    Source/HXRHI/src/VulkanContext.cpp
    Source/HXRHI/src/Swapchain.cpp
    Source/HXRHI/src/OffscreenTarget.cpp
    Source/HXRHI/src/Buffer.cpp
    Source/HXRHI/src/Texture2D.cpp
    Source/HXRHI/src/Shader.cpp
    Source/HXRHI/src/Screenshot.cpp)
target_include_directories(HXRHI PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Source/HXRHI/include")
target_link_libraries(HXRHI PUBLIC HXCore)
if(WIN32)
    target_link_libraries(HXRHI PUBLIC Vulkan::Vulkan)
else()
    target_link_libraries(HXRHI PUBLIC vulkan)
endif()

# -----------------------------------------------------------------------------
# Shaders -> embedded SPIR-V header
# -----------------------------------------------------------------------------
file(GLOB HX_SHADER_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/*.vert"
    "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/*.frag"
    "${CMAKE_CURRENT_SOURCE_DIR}/Shaders/*.comp")
set(HX_SHADER_HEADER "${CMAKE_BINARY_DIR}/generated/HXShaders.h")
add_custom_command(
    OUTPUT "${HX_SHADER_HEADER}"
    COMMAND "${CMAKE_COMMAND}"
        "-DGLSLC=${HX_GLSLC}"
        "-DSHADER_DIR=${CMAKE_CURRENT_SOURCE_DIR}/Shaders"
        "-DOUT_DIR=${CMAKE_BINARY_DIR}/generated"
        "-DOUTPUT=${HX_SHADER_HEADER}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CompileShaders.cmake"
    DEPENDS ${HX_SHADER_SOURCES} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CompileShaders.cmake"
    COMMENT "Compiling GLSL shaders to SPIR-V"
    VERBATIM)
add_custom_target(HXShaders DEPENDS "${HX_SHADER_HEADER}")

# -----------------------------------------------------------------------------
# Spine 4.2 runtime (spine-cpp + C lite binding)
# -----------------------------------------------------------------------------
file(GLOB HX_SPINE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/ThirdParty/spine/spine-cpp/src/spine/*.cpp")
add_library(HXSpine STATIC
    ${HX_SPINE_SOURCES}
    Source/ThirdParty/spine-lite/spine-cpp-lite.cpp)
target_include_directories(HXSpine PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/ThirdParty/spine/spine-cpp/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/ThirdParty/spine-lite")
target_compile_features(HXSpine PUBLIC cxx_std_20)

# -----------------------------------------------------------------------------
# HXRender
# -----------------------------------------------------------------------------
add_library(HXRender STATIC
    Source/HXRender/src/Camera.cpp
    Source/HXRender/src/Mesh.cpp
    Source/HXRender/src/Model.cpp
    Source/HXRender/src/Image.cpp
    Source/HXRender/src/SkeletalModel.cpp
    Source/HXRender/src/Scene.cpp
    Source/HXRender/src/SceneManager.cpp
    Source/HXRender/src/ForwardRenderer.cpp
    Source/HXRender/src/SpineRenderer.cpp
    Source/HXRender/src/SpineInstance.cpp
    Source/HXRender/src/SpriteRenderer.cpp)
target_include_directories(HXRender PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Source/HXRender/include")
target_include_directories(HXRender PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/ThirdParty/spine-lite"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/ThirdParty/stb")
target_link_libraries(HXRender PUBLIC HXRHI PRIVATE HXSpine)
add_dependencies(HXRender HXShaders)

# -----------------------------------------------------------------------------
# HXRuntime (library + Win64 executable / Android shared library)
# -----------------------------------------------------------------------------
add_library(HXRuntimeLib STATIC
    Source/HXRuntime/src/EngineContext.cpp
    Source/HXRuntime/src/RuntimeApp.cpp
    Source/HXRuntime/src/AnimationPlayer.cpp
    Source/HXRuntime/src/PhysicsWorld.cpp
    Source/HXRuntime/src/VideoPlayer.cpp
    Source/HXRuntime/src/TouchOverlay.cpp
    Source/HXRuntime/src/CutscenePlayer.cpp)
target_include_directories(HXRuntimeLib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Source/HXRuntime/include")
target_link_libraries(HXRuntimeLib PUBLIC HXRender)

if(WIN32 AND HX_BUILD_RUNTIME)
    add_executable(HXRuntime Source/HXRuntime/src/MainWin32.cpp "${CMAKE_BINARY_DIR}/generated/HXEngine.rc")
    target_link_libraries(HXRuntime PRIVATE HXRuntimeLib)
    add_custom_command(TARGET HXRuntime POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/Config" "$<TARGET_FILE_DIR:HXRuntime>/Config"
        COMMENT "Copying runtime configuration")
endif()

# -----------------------------------------------------------------------------
# HXEditor (Win64 only)
# -----------------------------------------------------------------------------
if(WIN32 AND HX_BUILD_EDITOR)
    set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Source/ThirdParty/imgui")
    add_library(HXImGui STATIC
        "${IMGUI_DIR}/imgui.cpp"
        "${IMGUI_DIR}/imgui_draw.cpp"
        "${IMGUI_DIR}/imgui_tables.cpp"
        "${IMGUI_DIR}/imgui_widgets.cpp"
        "${IMGUI_DIR}/imgui_demo.cpp"
        "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
        "${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp")
    target_include_directories(HXImGui PUBLIC "${IMGUI_DIR}" "${IMGUI_DIR}/backends")
    target_link_libraries(HXImGui PUBLIC Vulkan::Vulkan HXEngineOptions)
    target_compile_definitions(HXImGui PUBLIC IMGUI_DISABLE_OBSOLETE_KEYIO)

    add_executable(HXEditor WIN32
        Source/HXEditor/src/Main.cpp
        Source/HXEditor/src/EditorApp.cpp
        Source/HXEditor/src/AssetImporter.cpp
        Source/HXEditor/src/SkeletalImporter.cpp
        Source/HXEditor/src/TextureExtractor.cpp
        "${CMAKE_BINARY_DIR}/generated/HXEngine.rc")
    target_include_directories(HXEditor PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source/HXEditor/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/Source/ThirdParty/assimp/include")
    target_link_libraries(HXEditor PRIVATE HXRuntimeLib HXImGui dwmapi comdlg32)
    add_custom_command(TARGET HXEditor POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/Config" "$<TARGET_FILE_DIR:HXEditor>/Config"
        COMMENT "Copying editor configuration")
endif()

# -----------------------------------------------------------------------------
# Android shared library (built by Gradle externalNativeBuild)
# -----------------------------------------------------------------------------
if(HX_PLATFORM_ANDROID)
    set(APP_GLUE_DIR "${ANDROID_NDK}/sources/android/native_app_glue")
    add_library(hxruntime SHARED
        Source/HXRuntime/Android/AndroidMain.cpp
        "${APP_GLUE_DIR}/android_native_app_glue.c")
    target_include_directories(hxruntime PRIVATE "${APP_GLUE_DIR}")
    target_link_libraries(hxruntime PRIVATE HXRuntimeLib android log vulkan)
    target_link_options(hxruntime PRIVATE "-u" "ANativeActivity_onCreate")
    set_target_properties(hxruntime PROPERTIES OUTPUT_NAME "hxruntime")

    if(HX_ANDROID_EDITOR)
        add_library(hxeditor SHARED
            Source/HXRuntime/Android/AndroidEditor.cpp
            Source/HXEditor/src/SkeletalImporter.cpp)
        target_include_directories(hxeditor PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/Source/HXEditor/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/Source/ThirdParty/assimp/include")
        target_link_libraries(hxeditor PRIVATE HXRuntimeLib android log vulkan
            "${CMAKE_CURRENT_SOURCE_DIR}/Source/ThirdParty/assimp/lib/android/arm64-v8a/libassimp.so")
        target_link_options(hxeditor PRIVATE "-Wl,--no-as-needed")
        set_target_properties(hxeditor PROPERTIES OUTPUT_NAME "hxeditor")
        target_compile_definitions(hxeditor PRIVATE HX_ANDROID_EDITOR=1)
    endif()
endif()
