include_guard(GLOBAL)

macro(relaycore_find_dependencies)
    find_package(SDL3 CONFIG REQUIRED)
    find_package(spdlog CONFIG REQUIRED)
    find_package(glm CONFIG REQUIRED)

    if(RELAYCORE_ENABLE_TRACY)
        find_package(Tracy CONFIG REQUIRED)
    endif()

    find_package(imgui CONFIG REQUIRED)
    find_package(RmlUi CONFIG REQUIRED)
    find_package(Vulkan 1.4 REQUIRED)
    find_package(vk-bootstrap CONFIG REQUIRED)
    find_package(VulkanMemoryAllocator CONFIG REQUIRED)
    find_package(slang CONFIG REQUIRED)
    find_package(fastgltf CONFIG REQUIRED)
    find_package(Jolt CONFIG REQUIRED)
    set_target_properties(Jolt::Jolt PROPERTIES
        MAP_IMPORTED_CONFIG_RELWITHDEBINFO Release
        MAP_IMPORTED_CONFIG_MINSIZEREL Release)

    message(STATUS "Vulkan headers: ${Vulkan_VERSION}; loader: ${Vulkan_LIBRARY}")
    message(STATUS "Slang compiler: ${SLANGC_EXECUTABLE}")

    find_path(RELAYCORE_TOMLPLUSPLUS_INCLUDE_DIR toml++/toml.hpp REQUIRED)
    find_path(RELAYCORE_MINIAUDIO_INCLUDE_DIR miniaudio.h REQUIRED)

    if(BUILD_TESTING)
        find_path(RELAYCORE_DOCTEST_INCLUDE_DIR doctest/doctest.h REQUIRED)
    endif()

    relaycore_find_first_target(
        RELAYCORE_IMGUI_TARGET
        Unofficial::DearImGui::imgui
        unofficial::imgui::imgui
        imgui::imgui
        imgui
    )

    if(RELAYCORE_IMGUI_TARGET STREQUAL "")
        message(FATAL_ERROR "Could not resolve the imported target for imgui. Check your vcpkg installation and imgui features.")
    endif()
endmacro()

macro(relaycore_create_dependency_targets)
    add_library(relaycore_toml_headers INTERFACE)
    add_library(RelayCore::toml_headers ALIAS relaycore_toml_headers)
    target_include_directories(relaycore_toml_headers SYSTEM INTERFACE ${RELAYCORE_TOMLPLUSPLUS_INCLUDE_DIR})

    add_library(relaycore_miniaudio_headers INTERFACE)
    add_library(RelayCore::miniaudio_headers ALIAS relaycore_miniaudio_headers)
    target_include_directories(relaycore_miniaudio_headers SYSTEM INTERFACE ${RELAYCORE_MINIAUDIO_INCLUDE_DIR})

    if(BUILD_TESTING)
        add_library(relaycore_doctest_headers INTERFACE)
        add_library(RelayCore::doctest_headers ALIAS relaycore_doctest_headers)
        target_include_directories(relaycore_doctest_headers SYSTEM INTERFACE ${RELAYCORE_DOCTEST_INCLUDE_DIR})
    endif()
endmacro()

function(relaycore_add_runtime_dll_stage executable)
    set(stage "${executable}_runtime_dlls")
    add_custom_target("${stage}"
        COMMAND "${CMAKE_COMMAND}"
            "-DRELAYCORE_RUNTIME_DLLS=$<TARGET_RUNTIME_DLLS:${executable}>"
            "-DRELAYCORE_RUNTIME_DIRECTORY=$<TARGET_FILE_DIR:${executable}>"
            -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/stage_runtime_dlls.cmake"
        COMMENT "Synchronizing ${executable} runtime DLLs"
        VERBATIM)
    add_dependencies("${executable}" "${stage}")
endfunction()
