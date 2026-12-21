cmake_minimum_required(VERSION 4.0)
foreach(required IN ITEMS TEST_ROOT SHADER_RULE SLANGC_EXECUTABLE NINJA_EXECUTABLE)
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
foreach(variant IN ITEMS base feature)
    set(defines)
    if(variant STREQUAL "feature")
        set(defines -DUSE_FEATURE=1)
    endif()
    set(output "${CMAKE_CURRENT_BINARY_DIR}/${variant}.spv")
    relaycore_compile_vulkan_shader("${output}" "${CMAKE_CURRENT_SOURCE_DIR}/main.slang"
        ${defines} -entry compute_main -stage compute -target spirv -profile spirv_1_5)
    list(APPEND products "${output}")
endforeach()
add_custom_target(shaders ALL DEPENDS ${products})
]=])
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

file(REMOVE_RECURSE "${fixture}")
