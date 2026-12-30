cmake_minimum_required(VERSION 3.28)
project(Hammerhead VERSION 2.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(APP_VERSION "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}.${PROJECT_VERSION_PATCH}")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG ${CMAKE_BINARY_DIR}/bin/Debug)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_BINARY_DIR}/bin/Release)

set(CMAKE_RC_FLAGS "${CMAKE_RC_FLAGS} /I\"${CMAKE_SOURCE_DIR}\" /I\"${CMAKE_BINARY_DIR}/generated\"")

configure_file(
    ${CMAKE_SOURCE_DIR}/cmake/Version.gen.h.in
    ${CMAKE_BINARY_DIR}/generated/core/version_generated.gen.h
    @ONLY
)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")

include(CompilerOptions)
string(REPLACE "/Ob0" "/Ob1" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
include(Platform)
include(Dependencies)
include(EmbedAssets)
include(CompileShaders)

add_subdirectory(thirdparty)
add_subdirectory(drivers)
add_subdirectory(core)
add_subdirectory(game)
add_subdirectory(editor)

set(APP_GENERATED_DIR ${CMAKE_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${APP_GENERATED_DIR})

function(app_generate_icon png ico)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${png})
    if(NOT EXISTS ${ico} OR ${png} IS_NEWER_THAN ${ico})
        execute_process(
            COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File ${CMAKE_SOURCE_DIR}/cmake/PngToIco.ps1 ${png} ${ico}
            COMMAND_ERROR_IS_FATAL ANY
        )
    endif()
endfunction()

set(APP_ICON_PNG ${CMAKE_SOURCE_DIR}/assets/editor/branding/icon.png)
set(APP_ICON_ICO ${APP_GENERATED_DIR}/hammerhead.ico)
set(APP_CONSOLE_ICON_ICO ${APP_GENERATED_DIR}/hammerhead_console.ico)
app_generate_icon(${APP_ICON_PNG} ${APP_ICON_ICO})
app_generate_icon(${CMAKE_SOURCE_DIR}/assets/editor/branding/icon_console.png ${APP_CONSOLE_ICON_ICO})

app_compile_shaders(${APP_GENERATED_DIR}/embedded_shaders.rc APP_SHADER_FILES ${CMAKE_SOURCE_DIR}/assets/shared/shaders)
add_custom_target(app_shaders DEPENDS ${APP_SHADER_FILES})

app_generate_asset_rc(
    ${APP_GENERATED_DIR}/embedded_assets_shared.rc
    ${CMAKE_SOURCE_DIR}/assets/shared/images
    FILES ${CMAKE_SOURCE_DIR}/assets/shared/splash/splash_text.bin ${CMAKE_SOURCE_DIR}/assets/shared/splash/splash_sound.wav
)

app_generate_asset_rc(
    ${APP_GENERATED_DIR}/embedded_assets_editor.rc
    ${CMAKE_SOURCE_DIR}/assets/editor/fonts
    FILES ${APP_ICON_PNG} ${CMAKE_SOURCE_DIR}/assets/editor/studio/glasshouse.bin ${CMAKE_SOURCE_DIR}/assets/editor/studio/shader_ball.glb ${CMAKE_SOURCE_DIR}/assets/editor/humans/default_human.glb ${CMAKE_SOURCE_DIR}/assets/editor/humans/human_shapes.bin ${CMAKE_SOURCE_DIR}/assets/editor/humans/iris.png ${CMAKE_SOURCE_DIR}/assets/editor/humans/iris_fine.png ${CMAKE_SOURCE_DIR}/assets/editor/humans/iris_coarse.png ${CMAKE_SOURCE_DIR}/assets/editor/humans/iris_ringed.png ${CMAKE_SOURCE_DIR}/assets/editor/humans/eye_presets.png ${CMAKE_SOURCE_DIR}/assets/editor/humans/face_mask.png ${CMAKE_SOURCE_DIR}/assets/editor/humans/teeth_color.png ${CMAKE_SOURCE_DIR}/assets/editor/humans/teeth_normal.png ${CMAKE_SOURCE_DIR}/assets/editor/humans/mouth_color.png ${CMAKE_SOURCE_DIR}/assets/editor/humans/mouth_normal.png ${CMAKE_SOURCE_DIR}/assets/editor/humans/mouth_lining.png ${CMAKE_SOURCE_DIR}/assets/editor/humans/pores.png ${CMAKE_SOURCE_DIR}/assets/editor/humans/skin_map.png ${CMAKE_SOURCE_DIR}/assets/editor/humans/skin_normal.png
)

set(APP_SHADERS_RC ${APP_GENERATED_DIR}/embedded_shaders.rc)
set(APP_SHARED_ASSETS ${APP_GENERATED_DIR}/embedded_assets_shared.rc ${APP_SHADERS_RC})
set(APP_EDITOR_ASSETS ${APP_GENERATED_DIR}/embedded_assets_editor.rc)

add_subdirectory(platform)