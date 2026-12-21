cmake_minimum_required(VERSION 4.0)
foreach(required IN ITEMS TEST_ROOT DLL_RULE NINJA_EXECUTABLE C_COMPILER)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "${required} is required")
    endif()
endforeach()

string(RANDOM LENGTH 12 ALPHABET "0123456789abcdef" nonce)
set(root "${TEST_ROOT}/runtime DLLs ${nonce}")
set(source "${root}/source")
set(build "${root}/build")
file(MAKE_DIRECTORY "${source}")
file(WRITE "${source}/fixture.c" [=[
#ifdef _WIN32
__declspec(dllexport)
#endif
int fixture_number(void) { return FIXTURE_NUMBER; }
]=])
file(WRITE "${source}/main.c" [=[
#include <stdio.h>
extern int fixture_number(void);
int main(void) { printf("%d\n", fixture_number()); return 0; }
]=])
file(WRITE "${source}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 4.0)
project(RuntimeDllStaging C)
if(USE_HOST_ELF)
    # Exercise CMake's DLL graph with host binaries, without using a Windows loader.
    set(CMAKE_C_STANDARD_LIBRARIES "")
    set(CMAKE_C_LINK_EXECUTABLE "<CMAKE_C_COMPILER> <OBJECTS> -o <TARGET> <LINK_LIBRARIES>")
    set(CMAKE_C_CREATE_SHARED_LIBRARY
        "<CMAKE_C_COMPILER> -shared -Wl,-soname,fixture.dll <OBJECTS> -o <TARGET>"
        "\"${CMAKE_COMMAND}\" -E copy <TARGET> <TARGET_IMPLIB>")
endif()
include("${DLL_RULE}")
foreach(version IN ITEMS 42 23)
    add_library(sdk_${version} SHARED fixture.c)
    set_target_properties(sdk_${version} PROPERTIES OUTPUT_NAME fixture PREFIX "" IMPORT_PREFIX ""
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/sdk/${version}"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/sdk/${version}")
    target_compile_definitions(sdk_${version} PRIVATE "FIXTURE_NUMBER=${version}")
endforeach()

set(initial_sdk "${CMAKE_BINARY_DIR}/sdk/42")
set(current_dll "${CMAKE_BINARY_DIR}/sdk/current/fixture.dll")
add_custom_command(OUTPUT "${current_dll}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/sdk/current"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:sdk_42>" "${current_dll}"
    DEPENDS sdk_42 VERBATIM)
add_custom_target(sdk_current DEPENDS "${current_dll}")
add_library(fixture SHARED IMPORTED)
set_target_properties(fixture PROPERTIES IMPORTED_LOCATION "${current_dll}"
    IMPORTED_IMPLIB "${initial_sdk}/fixture${CMAKE_IMPORT_LIBRARY_SUFFIX}")

add_executable(relaycore_demo main.c)
target_link_libraries(relaycore_demo PRIVATE fixture)
relaycore_add_runtime_dll_stage(relaycore_demo)
add_dependencies(relaycore_demo_runtime_dlls sdk_current)
add_executable(relaycore_irradiance_bake main.c)
target_link_libraries(relaycore_irradiance_bake PRIVATE fixture)
add_dependencies(relaycore_irradiance_bake relaycore_demo_runtime_dlls)
if(USE_HOST_ELF)
    set(loader "${CMAKE_COMMAND}" -E env "LD_LIBRARY_PATH=${CMAKE_BINARY_DIR}")
endif()
add_custom_target(fixture_bake
    COMMAND ${loader} "$<TARGET_FILE:relaycore_irradiance_bake>" DEPENDS relaycore_irradiance_bake VERBATIM)
add_executable(static_app EXCLUDE_FROM_ALL static.c)
relaycore_add_runtime_dll_stage(static_app)
]=])
file(WRITE "${source}/static.c" "int main(void) { return 0; }\n")

set(platform)
if(NOT CMAKE_HOST_WIN32)
    list(APPEND platform -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_C_COMPILER_FORCED=ON
        "-DCMAKE_RC_COMPILER=${CMAKE_COMMAND}" -DUSE_HOST_ELF=ON)
    set(loader "${CMAKE_COMMAND}" -E env "LD_LIBRARY_PATH=${build}")
endif()
function(run_checked)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status STREQUAL "0")
        message(FATAL_ERROR "Command failed (status ${status}): ${ARGN}\n${output}${error}")
    endif()
    set(result "${output}" PARENT_SCOPE)
endfunction()
run_checked("${CMAKE_COMMAND}" -S "${source}" -B "${build}" -G Ninja
    "-DCMAKE_MAKE_PROGRAM=${NINJA_EXECUTABLE}" "-DCMAKE_C_COMPILER=${C_COMPILER}" "-DDLL_RULE=${DLL_RULE}" ${platform})
set(staged "${build}/fixture.dll")
set(app "${build}/relaycore_demo.exe")
set(sdk_dll "${build}/sdk/current/fixture.dll")
function(launch expected)
    run_checked(${loader} "${app}")
    string(STRIP "${result}" number)
    if(NOT number STREQUAL "${expected}")
        message(FATAL_ERROR "The demo loaded the wrong runtime DLL: wanted ${expected}, got ${number}")
    endif()
endfunction()
function(rebuild expected)
    run_checked("${CMAKE_COMMAND}" --build "${build}" --parallel 4 --target relaycore_demo fixture_bake)
    if(result MATCHES "(Building C object|Linking C executable)" OR NOT result MATCHES "\n${expected}\n")
        message(FATAL_ERROR "Runtime staging must not relink and the baker must launch: \n${result}")
    endif()
    launch("${expected}")
endfunction()
run_checked("${CMAKE_COMMAND}" --build "${build}" --parallel 4 --target relaycore_demo fixture_bake static_app sdk_23)
launch(42)
file(TIMESTAMP "${app}" app_mtime "%s.%f" UTC)
file(TIMESTAMP "${staged}" dll_mtime "%s.%f" UTC)
rebuild(42)
file(TIMESTAMP "${staged}" current_mtime "%s.%f" UTC)
if(NOT current_mtime STREQUAL dll_mtime)
    message(FATAL_ERROR "A no-op build rewrote the runtime DLL")
endif()
file(REMOVE "${staged}")
rebuild(42)
file(COPY_FILE "${build}/sdk/23/fixture.dll" "${sdk_dll}")
rebuild(23)
file(TIMESTAMP "${app}" current_mtime "%s.%f" UTC)
if(NOT current_mtime STREQUAL app_mtime)
    message(FATAL_ERROR "Runtime DLL refresh unexpectedly modified the executable")
endif()
file(REMOVE_RECURSE "${root}")
