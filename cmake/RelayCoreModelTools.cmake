include_guard(GLOBAL)

# Keep the CPU model wire format shared without making the offline importer link the game engine.
function(relaycore_add_model_codec)
    get_filename_component(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
    add_library(relaycore_model_codec STATIC
        "${root}/src/relaycore/render/model_asset.cpp"
        "${root}/src/relaycore/render/meshlets.cpp")
    add_library(RelayCore::model_codec ALIAS relaycore_model_codec)
    target_include_directories(relaycore_model_codec PUBLIC
        "$<BUILD_INTERFACE:${root}/src>" "$<INSTALL_INTERFACE:include>")
    target_link_libraries(relaycore_model_codec PUBLIC glm::glm PRIVATE RelayCore::project_options RelayCore::warnings)
    target_compile_features(relaycore_model_codec PUBLIC cxx_std_20)
    if(RELAYCORE_ENABLE_TRACY)
        target_link_libraries(relaycore_model_codec PRIVATE Tracy::TracyClient)
        target_compile_definitions(relaycore_model_codec PRIVATE TRACY_ENABLE)
    endif()
    set_target_properties(relaycore_model_codec PROPERTIES FOLDER "engine")
    relaycore_apply_standard_target_settings(relaycore_model_codec)
endfunction()

function(relaycore_add_model_importer importer_source main_source)
    add_library(relaycore_model_importer STATIC "${importer_source}")
    target_link_libraries(relaycore_model_importer PUBLIC RelayCore::model_codec
        PRIVATE RelayCore::project_options RelayCore::warnings ${ARGN})
    get_filename_component(importer_directory "${importer_source}" DIRECTORY)
    target_include_directories(relaycore_model_importer PUBLIC "${importer_directory}")
    target_compile_definitions(relaycore_model_importer PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    relaycore_apply_standard_target_settings(relaycore_model_importer)
    set_target_properties(relaycore_model_importer PROPERTIES FOLDER "tools" UNITY_BUILD OFF)

    add_executable(relaycore_model_import "${main_source}")
    target_link_libraries(relaycore_model_import PRIVATE
        relaycore_model_importer RelayCore::project_options RelayCore::warnings)
    relaycore_apply_standard_target_settings(relaycore_model_import)
    set_target_properties(relaycore_model_import PROPERTIES FOLDER "tools")
    add_custom_command(TARGET relaycore_model_import POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy -t "$<TARGET_FILE_DIR:relaycore_model_import>"
            $<TARGET_RUNTIME_DLLS:relaycore_model_import>
        COMMAND_EXPAND_LISTS VERBATIM)
endfunction()
