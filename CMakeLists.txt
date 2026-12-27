cmake_minimum_required(VERSION 3.28)
project(GravitySim VERSION 1.0.0 LANGUAGES CXX)
# Compiler defaults change across toolchain releases (including char8_t in C++20).
# Use the documented language version for every project target and test.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Threads REQUIRED)

option(SIM_WARNINGS_AS_ERRORS "Treat project compiler warnings as errors" OFF)
add_library(simulation_warnings INTERFACE)
if(MSVC)
    target_compile_options(simulation_warnings INTERFACE /W4 /permissive-)
    if(SIM_WARNINGS_AS_ERRORS)
        target_compile_options(simulation_warnings INTERFACE /WX)
    endif()
elseif(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
    target_compile_options(simulation_warnings INTERFACE -Wall -Wextra -Wpedantic)
    if(SIM_WARNINGS_AS_ERRORS)
        target_compile_options(simulation_warnings INTERFACE -Werror)
    endif()
endif()

option(SIM_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(SIM_ENABLE_SANITIZERS)
    if(WIN32 OR NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
        message(FATAL_ERROR "SIM_ENABLE_SANITIZERS requires GCC or Clang on a non-Windows platform.")
    endif()
    add_library(simulation_sanitizers INTERFACE)
    target_compile_options(simulation_sanitizers INTERFACE
        -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
    target_link_options(simulation_sanitizers INTERFACE -fsanitize=address,undefined)
endif()

include(FetchContent)

# Build only the SFML modules needed by Graphics, and avoid SFML runtime DLLs.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build shared libraries")
set(SFML_BUILD_AUDIO OFF CACHE BOOL "Build SFML audio")
set(SFML_BUILD_NETWORK OFF CACHE BOOL "Build SFML network")

FetchContent_Declare(SFML
    URL https://github.com/SFML/SFML/archive/refs/tags/3.0.2.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(SFML)

set(JSON_BuildTests OFF CACHE BOOL "Build JSON tests")
FetchContent_Declare(nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(nlohmann_json)

add_library(simulation STATIC Simulation/planet_system.cpp Simulation/simulation_session.cpp)
target_link_libraries(simulation PUBLIC simulation_warnings)
if(SIM_ENABLE_SANITIZERS)
    # Propagate instrumentation to the application and every test, while leaving
    # fetched third-party libraries on their normal build settings.
    target_link_libraries(simulation PUBLIC simulation_sanitizers)
endif()
target_compile_features(simulation PUBLIC cxx_std_17)
target_include_directories(simulation PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Simulation")

add_library(simulation_save STATIC Simulation/simulation_save.cpp)
target_link_libraries(simulation_save PUBLIC simulation PRIVATE nlohmann_json::nlohmann_json)

add_library(simulation_setup STATIC Simulation/setup.cpp)
target_link_libraries(simulation_setup PUBLIC simulation)

option(SIM_BUILD_BENCHMARKS "Build reproducible physics and forecast scaling benchmarks" OFF)
if(SIM_BUILD_BENCHMARKS)
    add_executable(grid_scaling_benchmark experiments/grid_scaling.cpp)
    target_link_libraries(grid_scaling_benchmark PRIVATE rendering)
    add_executable(physics_scaling_benchmark experiments/physics_scaling.cpp)
    target_link_libraries(physics_scaling_benchmark PRIVATE simulation Threads::Threads)
    target_compile_definitions(physics_scaling_benchmark PRIVATE
        SIM_BENCHMARK_COMPILER="${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}"
        SIM_BENCHMARK_CONFIG="$<CONFIG>"
        SIM_BENCHMARK_SANITIZERS="$<BOOL:${SIM_ENABLE_SANITIZERS}>")
endif()

add_library(rendering STATIC Rendering/renderer.cpp Rendering/setup_menu.cpp Rendering/save_menu.cpp Rendering/body_editor.cpp)
target_include_directories(rendering PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Rendering")
target_link_libraries(rendering PUBLIC simulation_setup simulation_save SFML::Graphics Threads::Threads)
add_executable(gravity_sim main.cpp)
target_link_libraries(gravity_sim PRIVATE rendering)
set(SIM_FONT "${CMAKE_CURRENT_SOURCE_DIR}/Rendering/tuffy.ttf")
# A separate dependency keeps assets current even when only the font changes.
add_custom_target(runtime_assets ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:gravity_sim>/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SIM_FONT}" "$<TARGET_FILE_DIR:gravity_sim>/assets/tuffy.ttf"
    VERBATIM)
add_dependencies(gravity_sim runtime_assets)
if(SIM_BUILD_BENCHMARKS)
    # Building only the benchmark target must also stage MinGW runtime DLLs.
    add_dependencies(physics_scaling_benchmark runtime_assets)
    add_dependencies(grid_scaling_benchmark runtime_assets)
endif()

install(TARGETS gravity_sim RUNTIME DESTINATION . COMPONENT Runtime)
install(FILES "${SIM_FONT}" Rendering/asset_licenses.md DESTINATION assets COMPONENT Runtime)
install(FILES README.md DESTINATION . COMPONENT Runtime)

# Static SFML still uses MinGW's shared compiler/thread runtimes. Ship them
# beside the executable so users do not need MSYS2 installed or on PATH.
if(MINGW)
    get_filename_component(SIM_COMPILER_DIRECTORY "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(runtime IN ITEMS libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll)
        find_file(SIM_RUNTIME_FILE NAMES "${runtime}" PATHS "${SIM_COMPILER_DIRECTORY}" NO_DEFAULT_PATH REQUIRED)
        add_custom_command(TARGET runtime_assets POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SIM_RUNTIME_FILE}" "$<TARGET_FILE_DIR:gravity_sim>"
            VERBATIM)
        install(FILES "${SIM_RUNTIME_FILE}" DESTINATION . COMPONENT Runtime)
        unset(SIM_RUNTIME_FILE CACHE)
    endforeach()
endif()

set(CPACK_PACKAGE_NAME "GravitySim")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_GENERATOR "ZIP")
set(CPACK_COMPONENTS_ALL Runtime)
set(CPACK_ARCHIVE_COMPONENT_INSTALL ON)
set(CPACK_COMPONENTS_GROUPING ALL_COMPONENTS_IN_ONE)
include(CPack)

include(CTest)
if(BUILD_TESTING)
    add_executable(dialog_controls_tests tests/dialog_controls.cpp)
    target_link_libraries(dialog_controls_tests PRIVATE rendering)
    add_test(NAME dialog_controls COMMAND dialog_controls_tests)
    set_tests_properties(dialog_controls PROPERTIES TIMEOUT 15)
    add_executable(simulation_throughput_tests tests/simulation_throughput.cpp)
    target_link_libraries(simulation_throughput_tests PRIVATE simulation)
    add_test(NAME simulation_throughput COMMAND simulation_throughput_tests)
    add_executable(user_data_tests tests/user_data.cpp)
    target_link_libraries(user_data_tests PRIVATE simulation_save)
    add_test(NAME user_data COMMAND user_data_tests)
    add_executable(experiment_setup_tests tests/experiment_setup.cpp)
    target_link_libraries(experiment_setup_tests PRIVATE simulation)
    add_test(NAME experiment_setup COMMAND experiment_setup_tests)
    add_executable(gravity_tree_tests tests/gravity_tree.cpp)
    target_link_libraries(gravity_tree_tests PRIVATE simulation Threads::Threads)
    add_test(NAME gravity_tree COMMAND gravity_tree_tests)
    set_tests_properties(gravity_tree PROPERTIES TIMEOUT 30)
    add_executable(orbit_trail_tests tests/orbit_trail.cpp)
    target_link_libraries(orbit_trail_tests PRIVATE simulation)
    add_test(NAME orbit_trail COMMAND orbit_trail_tests)
    set_tests_properties(orbit_trail PROPERTIES TIMEOUT 15)
    if(SIM_BUILD_BENCHMARKS)
        add_test(NAME grid_scaling_smoke COMMAND grid_scaling_benchmark --smoke)
        set_tests_properties(grid_scaling_smoke PROPERTIES TIMEOUT 15)
        # Functional smoke check only: CI machines do not enforce speed thresholds.
        add_test(NAME physics_scaling_smoke COMMAND physics_scaling_benchmark
            --counts 8 --steps 2 --runs 1 --days 1)
        set_tests_properties(physics_scaling_smoke PROPERTIES TIMEOUT 15)
        add_test(NAME physics_scaling_tree_smoke COMMAND physics_scaling_benchmark
            --counts 128 --steps 2 --runs 1 --days 1 --solver tree)
        set_tests_properties(physics_scaling_tree_smoke PROPERTIES TIMEOUT 30)
        add_test(NAME physics_scaling_invalid_count COMMAND physics_scaling_benchmark --counts 0)
        set_tests_properties(physics_scaling_invalid_count PROPERTIES WILL_FAIL TRUE TIMEOUT 5)
    endif()
    add_executable(application_controller_tests tests/application_controller.cpp)
    target_link_libraries(application_controller_tests PRIVATE rendering Threads::Threads)
    add_test(NAME application_controller COMMAND application_controller_tests)
    set_tests_properties(application_controller PROPERTIES TIMEOUT 15)
    add_executable(session_state_tests tests/session_state.cpp)
    target_link_libraries(session_state_tests PRIVATE simulation)
    add_test(NAME session_state COMMAND session_state_tests)
    set_tests_properties(session_state PROPERTIES TIMEOUT 15)
    add_test(NAME portable_package
        COMMAND ${CMAKE_COMMAND}
            "-DBUILD_DIRECTORY=${CMAKE_BINARY_DIR}"
            "-DCONFIGURATION=$<CONFIG>"
            "-DEXECUTABLE_NAME=$<TARGET_FILE_NAME:gravity_sim>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/portable_package.cmake")
    set_tests_properties(portable_package PROPERTIES TIMEOUT 30)
    add_executable(preview_geometry_tests tests/preview_geometry.cpp)
    target_link_libraries(preview_geometry_tests PRIVATE rendering)
    add_test(NAME preview_geometry COMMAND preview_geometry_tests)
    set_tests_properties(preview_geometry PROPERTIES TIMEOUT 30)
    add_executable(experiment_controls_tests tests/experiment_controls.cpp)
    target_link_libraries(experiment_controls_tests PRIVATE simulation Threads::Threads)
    add_test(NAME experiment_controls COMMAND experiment_controls_tests)
    set_tests_properties(experiment_controls PROPERTIES TIMEOUT 15)
    add_executable(render_geometry_tests tests/render_geometry.cpp)
    target_link_libraries(render_geometry_tests PRIVATE rendering)
    add_test(NAME render_geometry COMMAND render_geometry_tests)
    set_tests_properties(render_geometry PROPERTIES TIMEOUT 30)
    add_executable(save_slots_tests tests/save_slots.cpp)
    target_link_libraries(save_slots_tests PRIVATE simulation_save)
    add_test(NAME save_slots COMMAND save_slots_tests)
    set_tests_properties(save_slots PROPERTIES TIMEOUT 15)
    add_executable(async_accuracy_tests tests/async_accuracy.cpp)
    target_link_libraries(async_accuracy_tests PRIVATE simulation Threads::Threads)
    add_test(NAME async_accuracy COMMAND async_accuracy_tests)
    set_tests_properties(async_accuracy PROPERTIES TIMEOUT 15)
    add_executable(async_simulation_tests tests/async_simulation.cpp)
    target_link_libraries(async_simulation_tests PRIVATE simulation Threads::Threads)
    add_test(NAME async_simulation COMMAND async_simulation_tests)
    set_tests_properties(async_simulation PROPERTIES TIMEOUT 15)
    add_executable(async_trajectory_preview_tests tests/async_trajectory_preview.cpp)
    target_link_libraries(async_trajectory_preview_tests PRIVATE simulation Threads::Threads)
    add_test(NAME async_trajectory_preview COMMAND async_trajectory_preview_tests)
    set_tests_properties(async_trajectory_preview PROPERTIES TIMEOUT 15)
    add_executable(simulation_save_tests tests/simulation_save.cpp)
    target_link_libraries(simulation_save_tests PRIVATE simulation_save)
    add_test(NAME simulation_save COMMAND simulation_save_tests)
    set_tests_properties(simulation_save PROPERTIES TIMEOUT 15)
    add_executable(render_cache_tests tests/render_cache.cpp)
    target_link_libraries(render_cache_tests PRIVATE rendering)
    target_compile_definitions(render_cache_tests PRIVATE SIM_FONT_PATH="${CMAKE_CURRENT_SOURCE_DIR}/Rendering/tuffy.ttf")
    add_test(NAME render_cache COMMAND render_cache_tests)
    set_tests_properties(render_cache PROPERTIES TIMEOUT 30)

    add_executable(grid_cache_tests tests/grid_cache.cpp)
    target_link_libraries(grid_cache_tests PRIVATE rendering)
    add_test(NAME grid_cache COMMAND grid_cache_tests)
    set_tests_properties(grid_cache PROPERTIES TIMEOUT 15)

    add_executable(trajectory_preview_tests tests/trajectory_preview.cpp)
    target_link_libraries(trajectory_preview_tests PRIVATE simulation)
    add_test(NAME trajectory_preview COMMAND trajectory_preview_tests)
    set_tests_properties(trajectory_preview PROPERTIES TIMEOUT 15)

    add_executable(input_validation_tests tests/input_validation.cpp)
    target_compile_features(input_validation_tests PRIVATE cxx_std_17)
    target_link_libraries(input_validation_tests PRIVATE simulation_setup)
    add_test(NAME input_validation COMMAND input_validation_tests)
    set_tests_properties(input_validation PROPERTIES TIMEOUT 15)
    add_executable(simulation_timing_tests tests/simulation_timing.cpp)
    target_compile_features(simulation_timing_tests PRIVATE cxx_std_17)
    target_link_libraries(simulation_timing_tests PRIVATE simulation_setup)
    add_test(NAME simulation_timing COMMAND simulation_timing_tests)
    set_tests_properties(simulation_timing PROPERTIES TIMEOUT 15)
    add_executable(collision_tests tests/collisions.cpp)
    target_compile_features(collision_tests PRIVATE cxx_std_17)
    target_link_libraries(collision_tests PRIVATE simulation_setup)
    add_test(NAME collisions COMMAND collision_tests)
    set_tests_properties(collisions PROPERTIES TIMEOUT 15)
    add_executable(orbital_accuracy_tests tests/orbital_accuracy.cpp)
    target_compile_features(orbital_accuracy_tests PRIVATE cxx_std_17)
    target_link_libraries(orbital_accuracy_tests PRIVATE simulation_setup)
    add_test(NAME orbital_accuracy COMMAND orbital_accuracy_tests)
    set_tests_properties(orbital_accuracy PROPERTIES TIMEOUT 15)
    add_executable(simulation_controls_tests tests/simulation_controls.cpp)
    target_link_libraries(simulation_controls_tests PRIVATE simulation)
    add_test(NAME simulation_controls COMMAND simulation_controls_tests)
    set_tests_properties(simulation_controls PROPERTIES TIMEOUT 15)
endif()
