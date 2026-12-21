cmake_minimum_required(VERSION 4.0)
foreach(required IN ITEMS TEST_ROOT PROJECT_ROOT NINJA_EXECUTABLE CXX_COMPILER GLM_INCLUDE_DIRS)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "${required} is required")
    endif()
endforeach()

string(RANDOM LENGTH 12 ALPHABET "0123456789abcdef" nonce)
set(fixture "${TEST_ROOT}/model importer deps ${nonce}")
set(source "${fixture}/source")
set(build "${fixture}/build")
file(MAKE_DIRECTORY "${source}")
file(WRITE "${source}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 4.0)
project(ModelImporterDependencies CXX)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
add_library(glm::glm INTERFACE IMPORTED)
set_target_properties(glm::glm PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${GLM_INCLUDE_DIRS}")
add_library(RelayCore::project_options INTERFACE IMPORTED)
add_library(RelayCore::warnings INTERFACE IMPORTED)
function(relaycore_apply_standard_target_settings target)
endfunction()
include("${RELAYCORE_ROOT}/cmake/RelayCoreModelTools.cmake")
relaycore_add_model_codec()
add_library(relaycore_engine STATIC engine.cpp)
add_library(RelayCore::engine ALIAS relaycore_engine)
target_include_directories(relaycore_engine PUBLIC "${RELAYCORE_ROOT}/src")
target_compile_features(relaycore_engine PUBLIC cxx_std_20)
target_link_libraries(relaycore_engine PUBLIC glm::glm PRIVATE RelayCore::model_codec)
add_executable(engine_consumer engine_consumer.cpp)
target_link_libraries(engine_consumer PRIVATE RelayCore::engine)
relaycore_add_model_importer("${CMAKE_CURRENT_SOURCE_DIR}/import_fixture.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/content/models")
include("${RELAYCORE_ROOT}/cmake/RelayCoreModelAssets.cmake")
foreach(name IN LISTS RELAYCORE_MODEL_SOURCES)
    set(path "${CMAKE_CURRENT_SOURCE_DIR}/content/models/${name}")
    if(NOT EXISTS "${path}")
        file(WRITE "${path}" "31\n")
    endif()
endforeach()
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/fixture-executables.cmake" CONTENT
    "set(importer \"$<TARGET_FILE:relaycore_model_import>\")\nset(consumer \"$<TARGET_FILE:engine_consumer>\")\n")
]=])
file(WRITE "${source}/engine.cpp" "int unrelated_engine_value() { return 1; }\n")
file(WRITE "${source}/main.cpp" [=[
int import_fixture(const char* source, const char* product);
int main(int argc, char** argv) { return argc >= 3 ? import_fixture(argv[1], argv[2]) : 2; }
]=])
file(WRITE "${source}/import_fixture.cpp" [=[
#include "relaycore/render/model_asset.h"
#include <fstream>
int import_fixture(const char* source, const char* product)
{
    using namespace RelayCore::render;
    int paint = 0;
    if (!(std::ifstream(source) >> paint))
        return 1;
    ModelAssetData model;
    model.meshes.push_back(
        {{{{{0, 0, 0}, {1, 1, 1}, {0, 0, 1}},
           {{1, 0, 0}, {1, 1, 1}, {0, 0, 1}},
           {{0, 1, 0}, {1, 1, 1}, {0, 0, 1}}},
          {0, 1, 2}}});
    model.materials.push_back({{1, 1, {static_cast<unsigned char>(paint + 1), 80, 160, 255}}});
    model.parts.push_back({0, 0, glm::mat4{1}});
    write_model_asset(product, model);
    return 0;
}
]=])
file(WRITE "${source}/engine_consumer.cpp" [=[
#include "relaycore/render/model_asset.h"
#include <cstdlib>
int unrelated_engine_value();
int main(int argc, char** argv)
{
    if (argc != 4 || unrelated_engine_value() != std::atoi(argv[2]))
        return 2;
    const auto model = RelayCore::render::read_model_asset(argv[1]);
    return model.materials.front().base_color.pixels.front() == std::atoi(argv[3]) ? 0 : 1;
}
]=])

function(run_checked)
    execute_process(COMMAND ${ARGV} RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status STREQUAL "0")
        message(FATAL_ERROR "Model dependency fixture failed (${status}):\n${output}${error}")
    endif()
    set(result "${output}" PARENT_SCOPE)
endfunction()
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${source}" -B "${build}" -G Ninja
    "-DCMAKE_MAKE_PROGRAM=${NINJA_EXECUTABLE}" "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}"
    "-DRELAYCORE_ROOT=${PROJECT_ROOT}" "-DGLM_INCLUDE_DIRS=${GLM_INCLUDE_DIRS}"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status STREQUAL "0")
    message(FATAL_ERROR "Model dependency fixture configure failed:\n${output}${error}")
endif()
include("${build}/fixture-executables.cmake")
file(STRINGS "${build}/generated/runtime-models.txt" declared_models)
list(LENGTH declared_models total_models)
function(build_models expected relink)
    run_checked("${CMAKE_COMMAND}" --build "${build}" --parallel 2 --target relaycore_model_assets engine_consumer)
    string(REGEX MATCHALL "Compiling model [A-Za-z0-9_-]+" imports "${result}")
    list(LENGTH imports actual)
    if(NOT actual EQUAL expected
        OR (relink AND NOT result MATCHES "Linking CXX executable [^\n]*relaycore_model_import")
        OR (NOT relink AND result MATCHES "Linking CXX executable [^\n]*relaycore_model_import"))
        message(FATAL_ERROR "Wrong dependency closure: expected ${expected} imports, importer relink ${relink}:\n${result}")
    endif()
endfunction()

set(product "${build}/generated/model-assets/models/lab_bench.rcmodel")
set(receipt "${build}/generated/model-receipts/models/lab_bench.rcmodel.json")
build_models("${total_models}" TRUE)
run_checked("${consumer}" "${product}" 1 32)
build_models(0 FALSE)
file(SHA256 "${importer}" before_importer)
file(SHA256 "${receipt}" before_receipt)
file(WRITE "${source}/engine.cpp" "int unrelated_engine_value() { return 2; }\n")
build_models(0 FALSE)
run_checked("${consumer}" "${product}" 2 32)
file(SHA256 "${importer}" after_importer)
file(SHA256 "${receipt}" after_receipt)
if(NOT after_importer STREQUAL before_importer OR NOT after_receipt STREQUAL before_receipt)
    message(FATAL_ERROR "An engine-only edit changed importer or model receipt")
endif()

file(WRITE "${source}/content/models/lab_bench.glb" "44\n")
build_models(1 FALSE)
run_checked("${consumer}" "${product}" 2 45)
file(READ "${source}/import_fixture.cpp" import_source)
string(REPLACE "paint + 1" "paint + 2" import_source "${import_source}")
file(WRITE "${source}/import_fixture.cpp" "${import_source}")
build_models("${total_models}" TRUE)
run_checked("${consumer}" "${product}" 2 46)
build_models(0 FALSE)

file(REMOVE_RECURSE "${fixture}")
