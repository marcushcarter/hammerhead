file(GLOB_RECURSE APP_EDITOR_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
)

add_library(app_editor STATIC ${APP_EDITOR_SOURCES})

target_include_directories(app_editor
PUBLIC
    ${CMAKE_SOURCE_DIR}
    ${CMAKE_BINARY_DIR}/generated
)

target_link_libraries(app_editor
PUBLIC
    compiler_options
    app_core
    bc7enc
    assimp
    meshoptimizer
    ufbx
)

set_source_files_properties(
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/script_editor/particle_script_compiler.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/script_editor/script_editor_panel.cpp"
PROPERTIES
    COMPILE_DEFINITIONS "APP_GLSLC=\"${Vulkan_GLSLC_EXECUTABLE}\";APP_SHADER_DIR=\"${CMAKE_SOURCE_DIR}/assets/shared/shaders\""
)
