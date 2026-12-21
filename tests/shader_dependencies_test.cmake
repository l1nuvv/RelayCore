cmake_minimum_required(VERSION 4.0)
foreach(required IN ITEMS TEST_ROOT SHADER_RULE SHADER_STAGER SLANGC_EXECUTABLE NINJA_EXECUTABLE)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "${required} is required")
    endif()
endforeach()

string(RANDOM LENGTH 12 ALPHABET "0123456789abcdef" nonce)
set(fixture "${TEST_ROOT}/shader dependencies ${nonce}")
set(source "${fixture}/source with spaces")
set(build "${fixture}/build with spaces")
file(MAKE_DIRECTORY "${source}")
file(WRITE "${source}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 4.0)
project(ShaderDependencies NONE)
include("${SHADER_RULE}")
include(shader-output.cmake)
foreach(variant IN ITEMS base feature)
    set(defines)
    set(name "${variant}")
    if(variant STREQUAL "feature")
        set(defines -DUSE_FEATURE=1)
        set(name "${feature_output}")
    endif()
    set(output "${CMAKE_CURRENT_BINARY_DIR}/${name}.spv")
    relaycore_compile_vulkan_shader("${output}" "${CMAKE_CURRENT_SOURCE_DIR}/main.slang"
        ${defines} -entry compute_main -stage compute -target spirv -profile spirv_1_5)
    list(APPEND products "${output}")
endforeach()
add_custom_target(shaders ALL DEPENDS ${products})
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/runtime-shaders.txt" CONTENT "base.spv\n${feature_output}.spv\n")
add_custom_target(staged_shaders
    COMMAND "${CMAKE_COMMAND}" "-DSHADER_PRODUCTS=${CMAKE_CURRENT_BINARY_DIR}"
        "-DSHADER_AUTHORED=${CMAKE_CURRENT_SOURCE_DIR}" "-DSHADER_ASSETS=${CMAKE_CURRENT_BINARY_DIR}/assets"
        "-DSHADER_STAGED_MANIFEST=${CMAKE_CURRENT_BINARY_DIR}/staged-shaders.txt" -P "${SHADER_STAGER}"
    VERBATIM)
add_dependencies(staged_shaders shaders)
]=])
file(WRITE "${source}/shader-output.cmake" "set(feature_output feature)\n")
file(WRITE "${source}/common.slang" "uint commonValue() { return 7; }\n")
file(WRITE "${source}/feature.slang" "uint featureValue() { return 1; }\n")
file(WRITE "${source}/main.slang" [=[
#include "common.slang"
#ifdef USE_FEATURE
#include "feature.slang"
#endif
RWStructuredBuffer<uint> result : register(u0);
[numthreads(1, 1, 1)]
void compute_main(uint3 id : SV_DispatchThreadID)
{
    uint value = commonValue();
#ifdef USE_FEATURE
    value += featureValue();
#endif
    result[id.x] = value;
}
]=])

execute_process(COMMAND "${CMAKE_COMMAND}" -G Ninja -S "${source}" -B "${build}"
    "-DCMAKE_MAKE_PROGRAM=${NINJA_EXECUTABLE}" "-DSHADER_RULE=${SHADER_RULE}" "-DSLANGC_EXECUTABLE=${SLANGC_EXECUTABLE}"
    "-DSHADER_STAGER=${SHADER_STAGER}"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status STREQUAL "0")
    message(FATAL_ERROR "Could not configure shader dependency fixture:\n${output}${error}")
endif()

function(build_shaders)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${build}" --target shaders
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status STREQUAL "0")
        message(FATAL_ERROR "Shader build failed:\n${output}${error}")
    endif()
    foreach(variant IN ITEMS base feature)
        string(FIND "${output}" "Compiling ${variant}.spv" compiled)
        if((variant IN_LIST ARGN AND compiled EQUAL -1) OR (NOT variant IN_LIST ARGN AND NOT compiled EQUAL -1))
            message(FATAL_ERROR "Expected only '${ARGN}' to compile:\n${output}${error}")
        endif()
    endforeach()
endfunction()

build_shaders(base feature)
build_shaders()
file(WRITE "${source}/unrelated.slang" "Not imported.\n")
build_shaders()
file(SHA256 "${build}/feature.spv" original_feature)
file(WRITE "${source}/feature.slang" "uint featureValue() { return 2; }\n")
build_shaders(feature)
file(SHA256 "${build}/feature.spv" edited_feature)
if(original_feature STREQUAL edited_feature)
    message(FATAL_ERROR "Editing the used include did not change SPIR-V bytes")
endif()
build_shaders()

file(RENAME "${source}/feature.slang" "${source}/renamed feature.slang")
file(READ "${source}/main.slang" shader)
string(REPLACE "feature.slang" "renamed feature.slang" shader "${shader}")
file(WRITE "${source}/main.slang" "${shader}")
build_shaders(base feature)
file(WRITE "${source}/feature.slang" "The old include must no longer be loaded.\n")
build_shaders()
file(WRITE "${source}/renamed feature.slang" "uint featureValue() { return 3; }\n")
build_shaders(feature)
file(APPEND "${source}/common.slang" "// Used by both variants.\n")
build_shaders(base feature)
build_shaders()

function(build_staged should_pass)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${build}" --target staged_shaders
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if((should_pass AND NOT status STREQUAL "0") OR (NOT should_pass AND status STREQUAL "0"))
        message(FATAL_ERROR "Unexpected shader staging exit ${status}:\n${output}${error}")
    endif()
endfunction()

set(staged "${build}/assets/shaders/vulkan")
set(staged_manifest "${build}/staged-shaders.txt")
build_staged(TRUE)
file(SHA256 "${staged}/feature.spv" staged_feature)
file(SHA256 "${build}/feature.spv" compiled_feature)
if(NOT staged_feature STREQUAL compiled_feature)
    message(FATAL_ERROR "Staged feature shader differs from compiled product")
endif()
file(WRITE "${staged}/manual.spv" "Keep this unowned resource.\n")
file(WRITE "${staged}/source.slang" "Keep this source.\n")
# Simulate an upgrade from the old copy-only stage, then an ordinary owned rename.
file(REMOVE "${staged_manifest}")
file(WRITE "${source}/shader-output.cmake" "set(feature_output renamed)\n")
build_staged(TRUE)
if(EXISTS "${staged}/feature.spv" OR NOT EXISTS "${build}/feature.spv")
    message(FATAL_ERROR "Legacy shader rename did not prune only the staged orphan")
endif()
file(REMOVE "${build}/renamed.spv")
file(WRITE "${source}/shader-output.cmake" "set(feature_output final)\n")
build_staged(TRUE)
if(EXISTS "${staged}/renamed.spv" OR NOT EXISTS "${staged}/manual.spv" OR NOT EXISTS "${staged}/source.slang")
    message(FATAL_ERROR "Shader rename did not preserve stage ownership")
endif()

file(READ "${staged_manifest}" good_manifest)
file(SHA256 "${staged}/final.spv" good_shader)
file(READ "${source}/renamed feature.slang" good_source)
file(WRITE "${source}/renamed feature.slang" "invalid Slang source {\n")
build_staged(FALSE)
file(READ "${staged_manifest}" after_failure)
file(SHA256 "${staged}/final.spv" after_shader_failure)
if(NOT after_failure STREQUAL good_manifest OR NOT after_shader_failure STREQUAL good_shader)
    message(FATAL_ERROR "Compiler failure replaced previously staged outputs or ownership")
endif()
file(WRITE "${source}/renamed feature.slang" "${good_source}")
file(SIZE "${staged}/final.spv" shader_size)
string(REPEAT x "${shader_size}" corrupt_shader)
file(WRITE "${staged}/final.spv" "${corrupt_shader}")
build_staged(TRUE)
file(SHA256 "${staged}/final.spv" repaired_shader)
if(NOT repaired_shader STREQUAL good_shader)
    message(FATAL_ERROR "Staging did not repair an equal-length damaged shader")
endif()

set(product_manifest "${build}/runtime-shaders.txt")
file(READ "${product_manifest}" declared_shaders)
foreach(invalid_manifest IN ITEMS "" "${declared_shaders}missing.spv\n")
    file(WRITE "${product_manifest}" "${invalid_manifest}")
    execute_process(COMMAND "${CMAKE_COMMAND}" "-DSHADER_PRODUCTS=${build}" "-DSHADER_AUTHORED=${source}"
        "-DSHADER_ASSETS=${build}/assets" "-DSHADER_STAGED_MANIFEST=${staged_manifest}" -P "${SHADER_STAGER}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    file(READ "${staged_manifest}" after_failure)
    file(SHA256 "${staged}/final.spv" after_shader_failure)
    if(status STREQUAL "0" OR NOT after_failure STREQUAL good_manifest OR NOT after_shader_failure STREQUAL good_shader)
        message(FATAL_ERROR "Invalid product manifest affected prior staged output or ownership:\n${output}${error}")
    endif()
endforeach()
file(WRITE "${product_manifest}" "${declared_shaders}")

file(REMOVE_RECURSE "${fixture}")
