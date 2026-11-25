find_program(FLLM_CORE_RUSTC rustc REQUIRED)
set(core_library "${CMAKE_CURRENT_BINARY_DIR}/libfllm_core.a")
add_custom_command(OUTPUT "${core_library}"
    COMMAND "${FLLM_CORE_RUSTC}" --edition=2021 --crate-type=staticlib -C opt-level=2 -C panic=abort -C relocation-model=pic
        "${CMAKE_CURRENT_SOURCE_DIR}/lib.rs" -o "${core_library}"
    DEPENDS lib.rs config_sources.rs keyboard.rs keyboard_controller.rs keyboard_runtime.rs keyboard_settings.rs input_context.rs input_policy.rs overlay.rs compose.rs diacritics.rs policy.rs preferences.rs settings_catalog.rs settings_state.rs sessions.rs session_definition.rs seats.rs daemon_policy.rs daemon_runtime.rs display_inventory.rs physical_keyboard.rs lockout.rs lockout_state.rs layout_profile.rs identity.rs session_environment.rs greeter_startup.rs settings_files.rs settings_sources.rs virtual_terminal.rs session_launch.rs user_files.rs users.rs emoji.rs greeter_keys.rs greeter_state.rs greeter_events.rs greeter_wire.rs greeter_process.rs helper_flow.rs pam_responses.rs pam_conversation.rs auth_prompt.rs auth_frame.rs auth_request.rs auth_run.rs auth_options.rs descriptor.rs text_trigger.rs VERBATIM)
add_custom_target(fllm-core-build DEPENDS "${core_library}")
add_library(fllm-core STATIC IMPORTED GLOBAL)
set_target_properties(fllm-core PROPERTIES IMPORTED_LOCATION "${core_library}")
add_dependencies(fllm-core fllm-core-build)
target_include_directories(fllm-core INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(fllm-core INTERFACE ${CMAKE_DL_LIBS} pthread m xkbcommon z)
if(BUILD_TESTING)
    set(core_tests "${CMAKE_CURRENT_BINARY_DIR}/fllm-core-tests")
    add_custom_command(OUTPUT "${core_tests}"
        COMMAND "${FLLM_CORE_RUSTC}" --edition=2021 --test -D warnings "${CMAKE_CURRENT_SOURCE_DIR}/lib.rs" -o "${core_tests}"
        DEPENDS lib.rs config_sources.rs keyboard.rs keyboard_controller.rs keyboard_runtime.rs keyboard_settings.rs input_context.rs input_policy.rs overlay.rs compose.rs diacritics.rs policy.rs preferences.rs settings_catalog.rs settings_state.rs sessions.rs session_definition.rs seats.rs daemon_policy.rs daemon_runtime.rs display_inventory.rs physical_keyboard.rs lockout.rs lockout_state.rs layout_profile.rs identity.rs session_environment.rs greeter_startup.rs settings_files.rs settings_sources.rs virtual_terminal.rs session_launch.rs user_files.rs users.rs emoji.rs greeter_keys.rs greeter_state.rs greeter_events.rs greeter_wire.rs greeter_process.rs helper_flow.rs pam_responses.rs pam_conversation.rs auth_prompt.rs auth_frame.rs auth_request.rs auth_run.rs auth_options.rs descriptor.rs text_trigger.rs VERBATIM)
    add_custom_target(fllm-core-tests ALL DEPENDS "${core_tests}")
    add_test(NAME rust-application-core COMMAND "${core_tests}")
endif()
