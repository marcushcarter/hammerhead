function(app_compile_shaders OUTPUT_RC OUTPUT_FILES DIR)
    set(SPIRV_DIR ${CMAKE_BINARY_DIR}/generated/shaders)
    set(SPIRV_FILES "")
    set(RC_CONTENT "")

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
        string(REGEX REPLACE "[^A-Za-z0-9]" "_" SAFE_NAME ${REL_PATH})
        string(TOUPPER "SHADERS_${SAFE_NAME}" RES_NAME)
        string(APPEND RC_CONTENT "${RES_NAME} RCDATA \"${SPIRV}\"\n")
    endforeach()

    file(CONFIGURE OUTPUT ${OUTPUT_RC} CONTENT "${RC_CONTENT}" @ONLY)
    set(${OUTPUT_FILES} ${SPIRV_FILES} PARENT_SCOPE)
endfunction()
