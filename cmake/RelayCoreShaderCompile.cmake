function(relaycore_compile_vulkan_shader output input)
    get_filename_component(output_directory "${output}" DIRECTORY)
    get_filename_component(output_name "${output}" NAME)
    add_custom_command(
        OUTPUT "${output}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${output_directory}"
        COMMAND "${SLANGC_EXECUTABLE}" "${input}" ${ARGN} -o "${output}" -depfile "${output}.d"
        DEPENDS "${input}" "${SLANGC_EXECUTABLE}"
        DEPFILE "${output}.d"
        COMMENT "Compiling ${output_name}"
        VERBATIM)
endfunction()
