include_guard(GLOBAL)

# The game reads the same collision format the offline compiler writes. Neither the wire
# format nor its authored TOML values require SDL, physics simulation, or the renderer.
function(relaycore_add_collision_io)
    get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    add_library(relaycore_collision_io STATIC
        "${root}/src/relaycore/physics/collision_asset.cpp"
        "${root}/src/relaycore/world/surface_material_utils.cpp"
        "${root}/src/relaycore/world/toml_values.cpp")
    add_library(RelayCore::collision_io ALIAS relaycore_collision_io)
    target_include_directories(relaycore_collision_io PUBLIC
        "$<BUILD_INTERFACE:${root}/src>" "$<INSTALL_INTERFACE:include>")
    target_compile_features(relaycore_collision_io PUBLIC cxx_std_20)
    target_link_libraries(relaycore_collision_io PUBLIC glm::glm RelayCore::toml_headers
        PRIVATE RelayCore::project_options RelayCore::warnings)
    relaycore_apply_standard_target_settings(relaycore_collision_io)
    set_target_properties(relaycore_collision_io PROPERTIES FOLDER "engine" UNITY_BUILD OFF)
endfunction()

function(relaycore_add_collision_compiler)
    add_executable(relaycore_collision_compile "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/collision_compile.cpp")
    target_link_libraries(relaycore_collision_compile PRIVATE
        RelayCore::collision_io RelayCore::project_options RelayCore::warnings)
    relaycore_apply_standard_target_settings(relaycore_collision_compile)
    set_target_properties(relaycore_collision_compile PROPERTIES FOLDER "tools" UNITY_BUILD OFF)
    add_custom_command(TARGET relaycore_collision_compile POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy -t "$<TARGET_FILE_DIR:relaycore_collision_compile>"
            $<TARGET_RUNTIME_DLLS:relaycore_collision_compile>
        COMMAND_EXPAND_LISTS VERBATIM)
endfunction()
