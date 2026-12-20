# Standalone test project: depends only on the standard library, so it can be
# configured without SFML/jansson. The top-level CMakeLists.txt adds this via
# add_subdirectory(tests); it can also be configured directly:
#   cmake -S tests -B build-tests && cmake --build build-tests
cmake_minimum_required(VERSION 3.11)
project(FlorrBt_Tests)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
if(MSVC)
    add_compile_options(/utf-8)
endif()

# The small standard-library suites must also build outside the server tree.
add_library(FlorrBt_TestShared STATIC
    ../src/Shared/config/config_defaults.cpp
    ../src/Shared/config/config_registry.cpp
    ../src/Shared/protocol/client_messages_codec.cpp
    ../src/Shared/protocol/snapshot_codec.cpp
    ../src/Shared/protocol/server_messages_codec.cpp)
target_include_directories(FlorrBt_TestShared PRIVATE ../src)
if(WIN32)
    target_compile_definitions(FlorrBt_TestShared PRIVATE NOMINMAX)
endif()

add_executable(FlorrBt_Tests
    test_framework.h
    test_main.cpp
    test_weather_diurnal.cpp
    test_utf8_truncate.cpp
    test_circle_contact.cpp
    test_map_geometry.cpp
    test_petal_spawn_rules.cpp
    test_content_manifests.cpp
    test_expansion_contracts.cpp
    test_expansion_petal_logic.cpp
    test_expansion_mob_rules.cpp
    test_expansion_drops.cpp
    test_server_safety.cpp
    test_source_effects.cpp
    test_combat_feedback.cpp
    test_skill_result.cpp
    test_tick_time_domains.cpp
    test_mob_radius.cpp
    test_dev_debug.cpp
    ../src/Server/Game/extensions/weather_extension.cpp
    ../src/Engine/json_value.cpp
)
target_include_directories(FlorrBt_Tests PRIVATE .. ../src)
if(WIN32)
    target_compile_definitions(FlorrBt_Tests PRIVATE NOMINMAX)
endif()

# Keep the sparse field fixtures independently runnable: the core field has no
# global game state, and this target stays useful when unrelated protocol or
# engine modules are being built concurrently.
add_executable(DetachmentField_Tests
    test_framework.h
    test_main.cpp
    test_detachment_field.cpp
    ../src/Server/Game/systems/detachment_field.cpp
)
target_include_directories(DetachmentField_Tests PRIVATE .. ../src)
if(WIN32)
    target_compile_definitions(DetachmentField_Tests PRIVATE NOMINMAX)
endif()

# The wire protocol uses the dependency-free shared math types, so these tests
# are part of the standalone test target and do not need an SFML include path.
target_sources(FlorrBt_Tests PRIVATE test_snapshot_compare.cpp test_version_packet.cpp)
target_sources(FlorrBt_Tests PRIVATE test_native_protocol.cpp)

target_link_libraries(FlorrBt_Tests PRIVATE FlorrBt_TestShared)
target_link_libraries(DetachmentField_Tests PRIVATE FlorrBt_TestShared)

enable_testing()
add_test(NAME weather_diurnal COMMAND FlorrBt_Tests)
add_test(NAME detachment_field COMMAND DetachmentField_Tests)
set_tests_properties(weather_diurnal PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/..")
