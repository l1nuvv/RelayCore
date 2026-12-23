cmake_minimum_required(VERSION 4.0)
foreach(required IN ITEMS TEST_ROOT RULE COMPARE)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "${required} is required")
    endif()
endforeach()

string(RANDOM LENGTH 12 ALPHABET "0123456789abcdef" nonce)
set(root "${TEST_ROOT}/asset list changes ${nonce}")
file(MAKE_DIRECTORY "${root}/authored" "${root}/generated")
file(WRITE "${root}/authored/lobby.toml" "map")
file(WRITE "${root}/authored/keep.txt" "unchanged")
file(WRITE "${root}/generated/mesh.bin" "good")
file(WRITE "${root}/generated.txt" "mesh.bin\n")

function(stage expected_copy_calls)
    execute_process(COMMAND "${CMAKE_COMMAND}" --trace-expand "--trace-source=${RULE}"
        "-DRELAYCORE_ASSET_SOURCE=${root}/authored" "-DRELAYCORE_GENERATED_ASSETS=${root}/generated"
        "-DRELAYCORE_GENERATED_ASSET_MANIFEST=${root}/generated.txt" "-DRELAYCORE_ASSET_OUTPUT=${root}/runtime"
        "-DRELAYCORE_ASSET_MANIFEST=${root}/runtime.txt" "-DRELAYCORE_ASSET_COMPARE=${COMPARE}"
        ${ARGN} -P "${RULE}" RESULT_VARIABLE status ERROR_VARIABLE trace OUTPUT_QUIET)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Staging failed: ${trace}")
    endif()
    # Count attempted copies, not timestamp differences: ONLY_IF_DIFFERENT also keeps unchanged mtimes.
    string(REGEX MATCHALL "file\\(COPY_FILE " attempts "${trace}")
    list(LENGTH attempts count)
    if(NOT count EQUAL expected_copy_calls)
        message(FATAL_ERROR "Expected ${expected_copy_calls} copy calls, got ${count}")
    endif()
endfunction()

stage(3)
file(RENAME "${root}/authored/lobby.toml" "${root}/authored/hall.toml")
file(WRITE "${root}/runtime/local.toml" "private")
file(WRITE "${root}/runtime/mesh.bin" "bad!")
stage(2)
file(READ "${root}/runtime/hall.toml" map)
file(READ "${root}/runtime/mesh.bin" mesh)
file(READ "${root}/runtime/local.toml" local)
if(EXISTS "${root}/runtime/lobby.toml" OR NOT map STREQUAL "map" OR NOT mesh STREQUAL "good" OR NOT local STREQUAL "private")
    message(FATAL_ERROR "Rename, repair or preservation of unmanaged output failed")
endif()
stage(0)
# Migration from a build that used to stage source sheets: remove only the
# tracked source sheet, not nearby user files or runtime images.
file(MAKE_DIRECTORY "${root}/authored/textures")
file(WRITE "${root}/authored/textures/source.png" "authoring")
file(WRITE "${root}/authored/textures/runtime.png" "runtime")
stage(2)
file(WRITE "${root}/runtime/textures/local.png" "private")
file(WRITE "${root}/authoring.txt" "textures/source.png\n")
stage(0 "-DRELAYCORE_AUTHORING_ONLY_MANIFEST=${root}/authoring.txt")
if(EXISTS "${root}/runtime/textures/source.png"
        OR NOT EXISTS "${root}/authored/textures/source.png"
        OR NOT EXISTS "${root}/runtime/textures/runtime.png"
        OR NOT EXISTS "${root}/runtime/textures/local.png")
    message(FATAL_ERROR "Authoring-only migration or unmanaged file preservation failed")
endif()
stage(0 "-DRELAYCORE_AUTHORING_ONLY_MANIFEST=${root}/authoring.txt")
file(REMOVE_RECURSE "${root}")
