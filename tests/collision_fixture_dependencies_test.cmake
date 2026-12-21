cmake_minimum_required(VERSION 4.0)
foreach(required IN ITEMS TEST_ROOT PROJECT_ROOT COLLISION_COMPILER NINJA_EXECUTABLE)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "${required} is required")
    endif()
endforeach()

string(RANDOM LENGTH 12 ALPHABET "0123456789abcdef" nonce)
set(fixture "${TEST_ROOT}/collision fixture ${nonce}")
set(source "${fixture}/source")
set(build "${fixture}/build")
file(MAKE_DIRECTORY "${source}/cmake")
foreach(script IN ITEMS RelayCoreModelAssets.cmake RelayCoreCollisionAssets.cmake compile_collision_asset.cmake
        check_collision_assets.cmake sync_runtime_assets.cmake)
    file(COPY "${PROJECT_ROOT}/cmake/${script}" DESTINATION "${source}/cmake")
endforeach()
file(WRITE "${source}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 4.0)
project(CollisionFixture NONE)
add_executable(relaycore_collision_compile IMPORTED)
set_target_properties(relaycore_collision_compile PROPERTIES IMPORTED_LOCATION "${COLLISION_COMPILER}")

# Reuse the real declarations, but give each product a cheap input instead of importing GLBs.
set(RELAYCORE_MODEL_DECLARATIONS_REPORT "${CMAKE_BINARY_DIR}/model-declarations.txt")
include(cmake/RelayCoreModelAssets.cmake)
file(MAKE_DIRECTORY "${CMAKE_SOURCE_DIR}/model-inputs" "${CMAKE_SOURCE_DIR}/content/collision"
    "${RELAYCORE_MODEL_ASSET_ROOT}/models" "${CMAKE_BINARY_DIR}/generated")
string(REPEAT x 32768 payload)
foreach(source IN LISTS RELAYCORE_MODEL_SOURCES)
    get_filename_component(name "${source}" NAME_WE)
    set(input "${CMAKE_SOURCE_DIR}/model-inputs/${name}.input")
    set(output "${RELAYCORE_MODEL_ASSET_ROOT}/models/${name}.rcmodel")
    if(NOT EXISTS "${input}")
        file(WRITE "${input}" "${name}\n${payload}")
    endif()
    add_custom_command(OUTPUT "${output}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${input}" "${output}"
        DEPENDS "${input}" COMMENT "Fixture model ${name}" VERBATIM)
    list(APPEND model_products "${output}")
    list(APPEND all_models "models/${name}.rcmodel")
endforeach()
add_custom_target(relaycore_model_assets DEPENDS ${model_products})
list(JOIN all_models "\n" model_manifest)

include(cmake/RelayCoreCollisionAssets.cmake)
foreach(name IN LISTS RELAYCORE_COLLISION_SOURCES)
    set(model "${RELAYCORE_COLLISION_MODEL_${name}}")
    list(APPEND paired_models "models/${model}.rcmodel")
    file(CONFIGURE OUTPUT "${CMAKE_SOURCE_DIR}/content/collision/${name}.toml" CONTENT [==[
version = 1
units = "metres"
axes = "right-handed-y-up"
winding = "ccw"
model = "models/@model@.rcmodel"
[[boxes]]
mins = [0, 0, 0]
maxs = [1, 1, 1]
surface = "metal"
]==] @ONLY)
endforeach()
list(REMOVE_DUPLICATES paired_models)
# The native editor test also reads this model before checking mismatched collision provenance.
set(fixture_models ${paired_models} models/service_cylinder.rcmodel)
list(REMOVE_DUPLICATES fixture_models)
set(unrelated_models "${all_models}")
list(REMOVE_ITEM unrelated_models ${fixture_models})
list(GET unrelated_models 0 unrelated)
string(CONCAT fixture_expectations
    "set(paired_models @paired_models@)\n"
    "set(fixture_models @fixture_models@)\n"
    "set(collision_paths @collision_runtime_paths@)\n"
    "set(all_models @all_models@)\n"
    "set(unrelated @unrelated@)\n")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/fixture-expectations.cmake" CONTENT "${fixture_expectations}" @ONLY)
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/generated/full-assets.txt"
    CONTENT "${model_manifest}\n${collision_manifest}\n" @ONLY)
add_custom_target(full_runtime_assets
    COMMAND "${CMAKE_COMMAND}"
        "-DRELAYCORE_ASSET_SOURCE=${CMAKE_BINARY_DIR}/generated/collision-fixture-source"
        "-DRELAYCORE_GENERATED_ASSETS=${RELAYCORE_MODEL_ASSET_ROOT}"
        "-DRELAYCORE_GENERATED_ASSET_MANIFEST=${CMAKE_BINARY_DIR}/generated/full-assets.txt"
        "-DRELAYCORE_ASSET_OUTPUT=${CMAKE_BINARY_DIR}/full-runtime/assets"
        "-DRELAYCORE_ASSET_MANIFEST=${CMAKE_BINARY_DIR}/full-runtime/assets.manifest"
        "-DCOLLISION_PROJECT_ROOT=${PROJECT_SOURCE_DIR}"
        "-DCOLLISION_BUILD_ROOT=${PROJECT_BINARY_DIR}"
        "-DCOLLISION_COMPILER=$<TARGET_FILE:relaycore_collision_compile>"
        -P "${CMAKE_SOURCE_DIR}/cmake/sync_runtime_assets.cmake"
    VERBATIM)
add_dependencies(full_runtime_assets relaycore_model_assets relaycore_collision_assets)
]=])

execute_process(COMMAND "${CMAKE_COMMAND}" -G Ninja -S "${source}" -B "${build}"
    "-DCMAKE_MAKE_PROGRAM=${NINJA_EXECUTABLE}" "-DCOLLISION_COMPILER=${COLLISION_COMPILER}"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status STREQUAL "0")
    message(FATAL_ERROR "Could not configure the collision fixture dependency test:\n${output}${error}")
endif()
include("${build}/fixture-expectations.cmake")
list(LENGTH fixture_models expected_models)
list(LENGTH collision_paths expected_collisions)
list(LENGTH all_models total_models)
set(staged "${build}/physics-fixture/assets")
set(staged_manifest "${build}/physics-fixture/assets.manifest")

function(build_fixture models collisions)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${build}" --parallel 4
        --target relaycore_collision_fixture_assets ${ARGN}
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status STREQUAL "0")
        message(FATAL_ERROR "Collision fixture build failed:\n${output}${error}")
    endif()
    string(REGEX MATCHALL "Fixture model [A-Za-z0-9_-]+" ran_models "${output}")
    string(REGEX MATCHALL "Compiling collision [A-Za-z0-9_-]+" ran_collisions "${output}")
    list(LENGTH ran_models actual_models)
    list(LENGTH ran_collisions actual_collisions)
    if(NOT actual_models EQUAL models OR NOT actual_collisions EQUAL collisions)
        message(FATAL_ERROR "Wanted ${models} models and ${collisions} collisions, got ${actual_models} and"
            " ${actual_collisions}:\n${output}${error}")
    endif()
endfunction()

build_fixture("${expected_models}" "${expected_collisions}")
set(expected_files ${fixture_models} ${collision_paths})
list(SORT expected_files)
file(STRINGS "${staged_manifest}" actual_files)
if(NOT actual_files STREQUAL expected_files)
    message(FATAL_ERROR "Collision fixture contains unexpected products: ${actual_files}")
endif()
build_fixture(0 0)

get_filename_component(unrelated_name "${unrelated}" NAME_WE)
file(APPEND "${source}/model-inputs/${unrelated_name}.input" "unrelated edit\n")
build_fixture(0 0)
if(EXISTS "${staged}/${unrelated}")
    message(FATAL_ERROR "Unrelated model was staged in the collision fixture")
endif()

list(GET paired_models 0 edited_model)
get_filename_component(edited_name "${edited_model}" NAME_WE)
file(APPEND "${source}/model-inputs/${edited_name}.input" "paired edit\n")
set(affected_collisions 0)
foreach(collision IN LISTS collision_paths)
    get_filename_component(collision_name "${collision}" NAME_WE)
    file(READ "${source}/content/collision/${collision_name}.toml" collision_source)
    string(FIND "${collision_source}" "model = \"${edited_model}\"" pair)
    if(NOT pair EQUAL -1)
        math(EXPR affected_collisions "${affected_collisions} + 1")
    endif()
endforeach()
build_fixture(1 "${affected_collisions}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${source}/model-inputs/${edited_name}.input"
    "${staged}/${edited_model}" RESULT_VARIABLE differs)
if(NOT differs STREQUAL "0")
    message(FATAL_ERROR "The edited paired model did not reach the collision fixture")
endif()

# Changing the alternate editor model must stage it without regenerating unrelated collisions.
set(alternate_model_input "${source}/model-inputs/service_cylinder.input")
file(APPEND "${alternate_model_input}" "alternate editor model edit\n")
build_fixture(1 0)
execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${alternate_model_input}"
    "${staged}/models/service_cylinder.rcmodel" RESULT_VARIABLE differs)
if(NOT differs STREQUAL "0")
    message(FATAL_ERROR "The edited alternate model did not reach the collision fixture")
endif()

# Model products are shared producers, but each runtime stage owns a different destination and manifest.
file(WRITE "${staged}/${unrelated}" "Previously staged by the broad fixture.\n")
file(APPEND "${staged_manifest}" "${unrelated}\n")
file(WRITE "${staged}/unowned.dat" "Keep this local file.\n")
math(EXPR remaining_models "${total_models} - ${expected_models}")
build_fixture("${remaining_models}" 0 full_runtime_assets)
file(STRINGS "${build}/full-runtime/assets.manifest" full_files)
set(expected_full_files ${all_models} ${collision_paths})
list(SORT expected_full_files)
file(STRINGS "${staged_manifest}" actual_files)
if(NOT full_files STREQUAL expected_full_files OR NOT actual_files STREQUAL expected_files)
    message(FATAL_ERROR "Parallel full/fixture staging produced an unexpected manifest")
endif()
if(EXISTS "${staged}/${unrelated}" OR NOT EXISTS "${staged}/unowned.dat"
    OR NOT EXISTS "${build}/full-runtime/assets/${unrelated}")
    message(FATAL_ERROR "Parallel full/fixture staging crossed destination ownership")
endif()

file(REMOVE_RECURSE "${fixture}")
