cmake_minimum_required(VERSION 4.0)
foreach(required IN ITEMS TEST_ROOT PROJECT_ROOT NINJA_EXECUTABLE IRRADIANCE_BAKER REFLECTION_BAKER)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "${required} is required")
    endif()
endforeach()

string(RANDOM LENGTH 12 ALPHABET "0123456789abcdef" nonce)
set(fixture "${TEST_ROOT}/probe recovery ${nonce}")
set(source "${fixture}/source")
set(build "${fixture}/build")
set(levels "${source}/assets/levels")
set(config "${source}/assets/config/render_authoring.toml")
set(products "${build}/generated/model-assets/lighting")
file(MAKE_DIRECTORY "${levels}" "${source}/assets/config" "${source}/cmake")
foreach(rule IN ITEMS RelayCoreIrradianceAssets.cmake RelayCoreReflectionAssets.cmake compile_irradiance_asset.cmake)
    file(COPY "${PROJECT_ROOT}/cmake/${rule}" DESTINATION "${source}/cmake")
endforeach()
file(COPY_FILE "${PROJECT_ROOT}/assets/config/render_authoring.toml" "${config}")
file(WRITE "${source}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 4.0)
project(ProbeCacheRecovery NONE)
add_executable(relaycore_irradiance_bake IMPORTED)
set_target_properties(relaycore_irradiance_bake PROPERTIES IMPORTED_LOCATION "${IRRADIANCE_BAKER}")
add_executable(relaycore_reflection_bake IMPORTED)
set_target_properties(relaycore_reflection_bake PROPERTIES IMPORTED_LOCATION "${REFLECTION_BAKER}")
set(RELAYCORE_MODEL_ASSET_ROOT "${PROJECT_BINARY_DIR}/generated/model-assets")
file(MAKE_DIRECTORY "${RELAYCORE_MODEL_ASSET_ROOT}")
add_custom_target(relaycore_model_assets)
include(cmake/RelayCoreIrradianceAssets.cmake)
include(cmake/RelayCoreReflectionAssets.cmake)
]=])
set(common [=[
[[solid]]
origin = [0,-0.1,0]
size = [4,0.2,4]
material = "concrete"
[[entity]]
classname = "render_light"
origin = [0,1,0]
color = [1,0.5,0.2]
radius = 4
intensity = 2
]=])
set(diffuse [=[
[[entity]]
classname = "irradiance_volume"
product = "lighting/test.rcprobe"
mins = [-1,0.2,-1]
maxs = [1,1.2,1]
dimensions = [2,2,2]
rays = 64
]=])
set(reflection [=[
[[entity]]
classname = "reflection_probe"
product = "lighting/containment_loop.rcreflection"
origin = [0,1,0]
mins = [-1,0.2,-1]
maxs = [1,1.8,1]
resolution = 8
samples = 32
]=])
foreach(name IN ITEMS native_lab bench_relay occult_lab_b17)
    file(WRITE "${levels}/${name}.toml" "${common}\n${diffuse}")
endforeach()
file(WRITE "${levels}/containment_loop.toml" "${common}\n${reflection}")
file(WRITE "${levels}/foundation_settling.toml" "${common}\n${reflection}")

execute_process(COMMAND "${CMAKE_COMMAND}" -S "${source}" -B "${build}" -G Ninja
    "-DCMAKE_MAKE_PROGRAM=${NINJA_EXECUTABLE}" "-DIRRADIANCE_BAKER=${IRRADIANCE_BAKER}"
    "-DREFLECTION_BAKER=${REFLECTION_BAKER}" RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status STREQUAL "0")
    message(FATAL_ERROR "Probe fixture configure failed:\n${output}${error}")
endif()

function(build_probes expected failure)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${build}" --parallel 2
        --target relaycore_irradiance_assets relaycore_reflection_assets
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(failure STREQUAL "")
        if(NOT status STREQUAL "0")
            message(FATAL_ERROR "Probe build failed:\n${output}${error}")
        endif()
    elseif(status STREQUAL "0" OR NOT "${output}${error}" MATCHES "${failure}")
        message(FATAL_ERROR "Expected probe build failure (${failure}):\n${output}${error}")
    endif()
    string(REGEX MATCHALL "Baking [A-Za-z0-9_]+" tasks "${output}")
    list(LENGTH tasks count)
    if(NOT count EQUAL expected)
        message(FATAL_ERROR "Expected ${expected} bake jobs, got ${count}:\n${output}${error}")
    endif()
    set(result "${output}" PARENT_SCOPE)
endfunction()

build_probes(5 "")
build_probes(0 "")
foreach(kind IN ITEMS diffuse reflection)
    if(kind STREQUAL "diffuse")
        set(level "${levels}/native_lab.toml")
        set(product "${products}/native_lab.rcprobe")
        set(baker "${IRRADIANCE_BAKER}")
    else()
        set(level "${levels}/containment_loop.toml")
        set(product "${products}/containment_loop.rcreflection")
        set(baker "${REFLECTION_BAKER}")
    endif()
    file(READ "${level}" original_level)
    file(SHA256 "${product}" original_hash)
    file(WRITE "${product}" "truncated")
    file(SHA256 "${product}" broken_hash)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env "RELAYCORE_ASSET_ROOT=${build}/generated/model-assets"
        "${baker}" "${level}" "${config}" "${product}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(status STREQUAL "0" OR NOT error MATCHES "\\[check-product\\]")
        message(FATAL_ERROR "The standalone baker did not reject a malformed ${kind} product:\n${output}${error}")
    endif()
    file(SHA256 "${product}" current_hash)
    if(NOT current_hash STREQUAL broken_hash)
        message(FATAL_ERROR "The standalone baker changed the malformed ${kind} product")
    endif()

    file(WRITE "${level}" "[invalid TOML")
    build_probes(1 "\\[load-level\\]")
    file(SHA256 "${product}" current_hash)
    if(NOT current_hash STREQUAL broken_hash)
        message(FATAL_ERROR "Invalid authored input changed the cached ${kind} product")
    endif()

    file(WRITE "${level}" "${original_level}\n# edited without changing lighting\n")
    file(MAKE_DIRECTORY "${product}.tmp")
    build_probes(1 "\\[write-product\\]")
    file(SHA256 "${product}" current_hash)
    if(NOT current_hash STREQUAL broken_hash)
        message(FATAL_ERROR "Failed ${kind} publication changed the cached product")
    endif()
    file(REMOVE_RECURSE "${product}.tmp")
    build_probes(1 "")
    file(SHA256 "${product}" current_hash)
    if(NOT result MATCHES "rebuilding invalid generated probe cache" OR NOT current_hash STREQUAL original_hash)
        message(FATAL_ERROR "Recovered ${kind} product differs from a clean bake:\n${result}")
    endif()
    build_probes(0 "")
endforeach()
file(REMOVE_RECURSE "${fixture}")
