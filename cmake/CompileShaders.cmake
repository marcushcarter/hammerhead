function(app_compile_shaders OUTPUT_EMBEDS OUTPUT_FILES DIR)
    set(SPIRV_DIR ${CMAKE_BINARY_DIR}/generated/shaders)
    set(SPIRV_FILES "")
    set(EMBEDS "")

    file(GLOB_RECURSE SHADER_FILES CONFIGURE_DEPENDS "${DIR}/*.vert" "${DIR}/*.frag" "${DIR}/*.comp")
    foreach(FILE ${SHADER_FILES})
        file(RELATIVE_PATH REL_PATH ${DIR} ${FILE})
        set(SPIRV ${SPIRV_DIR}/${REL_PATH}.spv)
        get_filename_component(SPIRV_PARENT ${SPIRV} DIRECTORY)
        file(MAKE_DIRECTORY ${SPIRV_PARENT})
        add_custom_command(
            OUTPUT ${SPIRV}
            COMMAND Vulkan::glslc --target-env=vulkan1.3 -O0 -Werror -I ${DIR} -MD -MF ${SPIRV}.d -o ${SPIRV} ${FILE}
            DEPENDS ${FILE}
            DEPFILE ${SPIRV}.d
            COMMENT "Shader ${REL_PATH}"
            VERBATIM
        )
        list(APPEND SPIRV_FILES ${SPIRV})
        app_asset_name(NAME "SHADERS_${REL_PATH}")
        list(APPEND EMBEDS "${NAME}=${SPIRV}")
    endforeach()

    set(${OUTPUT_EMBEDS} ${EMBEDS} PARENT_SCOPE)
    set(${OUTPUT_FILES} ${SPIRV_FILES} PARENT_SCOPE)
endfunction()
