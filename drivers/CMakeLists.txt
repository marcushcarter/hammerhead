file(GLOB_RECURSE APP_DRIVERS_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
)

if(WIN32)
    list(FILTER APP_DRIVERS_SOURCES EXCLUDE REGEX "_unix\\.cpp$")
else()
    list(FILTER APP_DRIVERS_SOURCES EXCLUDE REGEX "_windows\\.cpp$")
endif()

add_library(app_drivers STATIC ${APP_DRIVERS_SOURCES})

target_include_directories(app_drivers
PUBLIC
    ${CMAKE_SOURCE_DIR}
    ${CMAKE_BINARY_DIR}/generated
)

target_link_options(app_drivers PUBLIC $<$<CXX_COMPILER_ID:MSVC>:/ignore:4099>)

target_link_libraries(app_drivers
PUBLIC
    compiler_options
    Vulkan::Vulkan
    SDL3::SDL3-static
    imgui
    IconFontCppHeaders
    toml
    upscaler_sdks
PRIVATE
    miniaudio
)

if(WIN32)
    target_link_libraries(app_drivers PUBLIC dwmapi dxgi comctl32)
else()
    target_link_libraries(app_drivers PUBLIC glm)
endif()
