set(reflection_products)
set(reflection_manifest)
foreach(reflection_level IN ITEMS containment_loop foundation_settling)
    set(reflection_product "${RELAYCORE_MODEL_ASSET_ROOT}/lighting/${reflection_level}.rcreflection")
    set(reflection_depfile "${PROJECT_BINARY_DIR}/generated/bake-deps/${reflection_level}.d")
    add_custom_command(
        OUTPUT "${reflection_product}"
        COMMAND ${CMAKE_COMMAND}
            "-DRELAYCORE_PROBE_BAKER=$<TARGET_FILE:relaycore_reflection_bake>"
            "-DRELAYCORE_PROBE_LEVEL=${PROJECT_SOURCE_DIR}/assets/levels/${reflection_level}.toml"
            "-DRELAYCORE_PROBE_AUTHORING=${PROJECT_SOURCE_DIR}/assets/config/render_authoring.toml"
            "-DRELAYCORE_PROBE_PRODUCT=${reflection_product}"
            "-DRELAYCORE_PROBE_DEPFILE=${reflection_depfile}"
            "-DRELAYCORE_PROBE_MODEL_ROOT=${RELAYCORE_MODEL_ASSET_ROOT}"
            -P "${PROJECT_SOURCE_DIR}/cmake/compile_irradiance_asset.cmake"
        DEPENDS relaycore_reflection_bake relaycore_model_assets
            "${PROJECT_SOURCE_DIR}/assets/levels/${reflection_level}.toml"
            "${PROJECT_SOURCE_DIR}/assets/config/render_authoring.toml"
            "${CMAKE_CURRENT_LIST_FILE}"
            "${PROJECT_SOURCE_DIR}/cmake/compile_irradiance_asset.cmake"
        DEPFILE "${reflection_depfile}"
        COMMENT "Baking ${reflection_level} reflection cube"
        VERBATIM)
    list(APPEND reflection_products "${reflection_product}")
    string(APPEND reflection_manifest "lighting/${reflection_level}.rcreflection\n")
endforeach()
add_custom_target(relaycore_reflection_assets DEPENDS ${reflection_products})
file(CONFIGURE OUTPUT "${PROJECT_BINARY_DIR}/generated/runtime-assets.txt"
    CONTENT "${model_manifest}\n${collision_manifest}\n${probe_manifest}\n${reflection_manifest}" @ONLY)
