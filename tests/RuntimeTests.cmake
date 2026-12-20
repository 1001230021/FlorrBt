# Included from the root so executable paths and the project name stay stable.
# The standalone tests/ project must remain free of server dependencies.
function(florrbt_test_executable target)
    add_executable(${target} tests/test_main.cpp ${ARGN})
    target_include_directories(${target} PRIVATE src tests)
    if(WIN32)
        target_compile_definitions(${target} PRIVATE NOMINMAX)
    endif()
endfunction()

# Compile these sources directly for the JSON-only fixtures, independently
# of the optional MySQL backend selected for ServerCore.
add_library(FlorrBt_AccountFixture OBJECT
    src/Server/Persistence/account_store.cpp
    src/Server/Persistence/account_store_auth.cpp
    src/Server/Persistence/account_store_character.cpp
    src/Server/Persistence/account_store_economy.cpp
    src/Server/Persistence/account_store_save.cpp
    src/Server/Persistence/account_store_storage.cpp
    src/Server/Persistence/mysql_account_backend.cpp
    src/Server/Persistence/economy_codec.cpp
    src/Server/Persistence/account_identity_codec.cpp
    src/Server/Persistence/character_state_codec.cpp
    src/Engine/json_value.cpp)
target_include_directories(FlorrBt_AccountFixture PRIVATE src)
target_link_libraries(FlorrBt_AccountFixture PUBLIC argon2)
if(WIN32)
    target_compile_definitions(FlorrBt_AccountFixture PRIVATE NOMINMAX)
endif()

florrbt_test_executable(FlorrBt_AccountTests
    tests/test_account_transactions.cpp)
target_link_libraries(FlorrBt_AccountTests PRIVATE FlorrBt_AccountFixture FlorrBt_TestShared)
add_test(NAME account_transactions COMMAND FlorrBt_AccountTests)

florrbt_test_executable(FlorrBt_RuntimeTests
    tests/runtime/test_detachment.cpp
    tests/runtime/test_map_surfaces.cpp
    tests/runtime/test_accounts_and_rooms.cpp
    tests/runtime/test_sandbox_and_loadout.cpp
    tests/runtime/test_tick_and_contact.cpp
    tests/runtime/test_combat_and_shortcuts.cpp
    tests/runtime/test_world_and_terrain.cpp
    tests/runtime/test_restore_and_controllers.cpp
    tests/runtime/test_world_transfer.cpp
    tests/runtime/test_possession.cpp
    tests/runtime/test_membership_and_snapshots.cpp
    tests/runtime/test_extensions.cpp
    tests/runtime/test_transfer_rollback.cpp
    tests/runtime/test_economy_and_expansion.cpp
    tests/runtime/test_start_menu.cpp
    tests/runtime/test_reward_and_time_restore.cpp
    tests/test_expansion_petals_server.cpp
    tests/test_expansion_mobs_runtime.cpp tests/test_expansion_rewards.cpp
    tests/test_room_config.cpp tests/test_character_lifecycle.cpp
    tests/test_gameplay_foundation.cpp tests/test_tick_time_domains.cpp
    tests/test_tick_world_runtime.cpp)
add_test(NAME runtime_repairs COMMAND FlorrBt_RuntimeTests)

# Each fixture owns a distinct CServerTestAccess definition.
florrbt_test_executable(FlorrBt_DetachmentFieldRuntimeTests
    tests/test_detachment_field_runtime.cpp)
add_test(NAME detachment_field_runtime COMMAND FlorrBt_DetachmentFieldRuntimeTests)

foreach(target IN ITEMS FlorrBt_RuntimeTests FlorrBt_DetachmentFieldRuntimeTests)
    target_link_libraries(${target} PRIVATE ${PROJECT_NAME}_ServerCore)
    # Command registration relies on static initialization.
    target_sources(${target} PRIVATE src/Server/commands.cpp)
endforeach()
target_link_libraries(FlorrBt_DetachmentFieldRuntimeTests PRIVATE FlorrBt_AccountFixture)

florrbt_test_executable(FlorrBt_TransportTests
    tests/test_remote_transport.cpp src/Server/Transport/remote_transport.cpp
    src/Server/Transport/report_review.cpp src/Server/Auth/email_verification_service.cpp
    src/Engine/json_value.cpp)
target_link_libraries(FlorrBt_TransportTests PRIVATE FlorrBt_TestShared CURL::libcurl SFML::Network SFML::System)
add_test(NAME remote_transport COMMAND FlorrBt_TransportTests)

set_tests_properties(account_transactions runtime_repairs detachment_field_runtime remote_transport
    PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
if(WIN32)
    set_tests_properties(runtime_repairs detachment_field_runtime PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:SFML::Graphics>;PATH=path_list_prepend:$<TARGET_FILE_DIR:tmj>;PATH=path_list_prepend:$<TARGET_FILE_DIR:CURL::libcurl>")
    set_tests_properties(remote_transport PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:SFML::System>;PATH=path_list_prepend:$<TARGET_FILE_DIR:CURL::libcurl>")
endif()
