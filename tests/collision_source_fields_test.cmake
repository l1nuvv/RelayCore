cmake_minimum_required(VERSION 4.0)
foreach(required IN ITEMS TEST_ROOT COLLISION_RULE COLLISION_COMPILER NINJA_EXECUTABLE)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "${required} is required")
    endif()
endforeach()

string(RANDOM LENGTH 12 ALPHABET "0123456789abcdef" nonce)
set(fixture "${TEST_ROOT}/collision fields ${nonce}")
set(source "${fixture}/source")
set(build "${fixture}/build")
set(authored "${source}/authored.toml")
file(MAKE_DIRECTORY "${source}")
file(WRITE "${source}/model.rcmodel" "model fingerprint fixture\n")
file(WRITE "${source}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 4.0)
project(CollisionSourceFields NONE)
set(product "${CMAKE_BINARY_DIR}/fixture.rccollision")
set(receipt "${CMAKE_BINARY_DIR}/fixture.json")
add_custom_command(OUTPUT "${product}" "${receipt}"
    COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/authored.toml"
        "-DPRODUCT=${product}" "-DRECEIPT=${receipt}" "-DCOMPILER=${COLLISION_COMPILER}"
        "-DMODEL=${CMAKE_CURRENT_SOURCE_DIR}/model.rcmodel" "-DMODEL_REFERENCE=models/fixture.rcmodel"
        "-DDECLARATION=${CMAKE_CURRENT_LIST_FILE}" -P "${COLLISION_RULE}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/authored.toml" "${CMAKE_CURRENT_SOURCE_DIR}/model.rcmodel"
        "${COLLISION_COMPILER}" "${COLLISION_RULE}" "${CMAKE_CURRENT_LIST_FILE}" VERBATIM)
add_custom_target(collision_source_products DEPENDS "${product}" "${receipt}")
]=])
set(valid [=[
version = 1
units = "metres"
axes = "right-handed-y-up"
winding = "ccw"
model = "models/fixture.rcmodel"
# Notes, a finite affine transform and mixed primitive types are valid v1 authoring.
transform = [1,0,0,0, 0,1,0,0, 0,0,1,0, 2,0,0,1]
[[boxes]]
mins = [0,0,0]
maxs = [1,1,1]
surface = "metal"
[[triangles]]
a = [2,0,0]
b = [2,1,0]
c = [3,0,0]
surface = "tile"
]=])
file(WRITE "${authored}" "${valid}")
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${source}" -B "${build}" -G Ninja
    "-DCMAKE_MAKE_PROGRAM=${NINJA_EXECUTABLE}" "-DCOLLISION_COMPILER=${COLLISION_COMPILER}"
    "-DCOLLISION_RULE=${COLLISION_RULE}" RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status STREQUAL "0")
    message(FATAL_ERROR "Collision fields test setup failed:\n${output}${error}")
endif()

function(build_collision expected)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${build}" --target collision_source_products
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status STREQUAL "0" OR NOT output MATCHES "${expected}")
        message(FATAL_ERROR "Expected successful collision build (${expected}):\n${output}${error}")
    endif()
endfunction()
function(collision_hashes result)
    file(SHA256 "${build}/fixture.rccollision" product_hash)
    file(SHA256 "${build}/fixture.json" receipt_hash)
    set(${result} "${product_hash};${receipt_hash}" PARENT_SCOPE)
endfunction()

build_collision("Compiled 13 collision triangles")
build_collision("no work to do")
collision_hashes(original_hashes)
function(reject_collision_field authored_source field)
    file(WRITE "${authored}" "${authored_source}")
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${build}" --target collision_source_products
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    string(REGEX REPLACE "[ \t\r\n]+" " " diagnostics "${output}${error}")
    if(status STREQUAL "0" OR NOT diagnostics MATCHES "authored.toml"
        OR NOT diagnostics MATCHES "field '${field}' at line [0-9]+, column [0-9]+")
        message(FATAL_ERROR "Expected collision diagnostic for '${field}':\n${output}${error}")
    endif()
    collision_hashes(after_failure)
    if(NOT after_failure STREQUAL original_hashes)
        message(FATAL_ERROR "Rejected collision source replaced the preceding product or receipt")
    endif()
endfunction()

set(extra "\n[[boxs]]\nmins = [3,0,0]\nmaxs = [4,1,1]\nsurface = 'metal'\n")
reject_collision_field("${valid}${extra}" boxs)
string(REPLACE "[[triangles]]" "rotation = 10\n[[triangles]]" misplaced_box_option "${valid}")
reject_collision_field("${misplaced_box_option}" rotation)
reject_collision_field("${valid}\nnormal = [0,0,1]\n" normal)
string(REPLACE "[[boxs]]" "[[boxes]]" corrected "${extra}")
file(WRITE "${authored}" "${valid}${corrected}")
build_collision("Compiled 25 collision triangles")
build_collision("no work to do")

file(REMOVE_RECURSE "${fixture}")
