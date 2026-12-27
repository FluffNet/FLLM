configure_file(${CMAKE_CURRENT_SOURCE_DIR}/Constants.h.in ${CMAKE_CURRENT_BINARY_DIR}/Constants.h IMMEDIATE @ONLY)

add_library(plasmalogin-common OBJECT
    filedescriptor.cpp
    SafeDataStream.cpp
    Session.cpp
    SocketWriter.cpp
    VirtualTerminal.cpp
    MainConfigLoader.cpp
)

# Generate KConfigXT sources for the shared main configuration
kconfig_add_kcfg_files(plasmalogin-common GENERATE_MOC
    ${CMAKE_CURRENT_SOURCE_DIR}/mainconfig.kcfgc)

target_include_directories(plasmalogin-common
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_BINARY_DIR}
)

target_link_libraries(plasmalogin-common
    PUBLIC
        Qt6::Core
        Qt6::Network
        KF6::ConfigGui
)

find_program(FLLM_FAILURE_RUSTC rustc REQUIRED)
set(failure_library "${CMAKE_CURRENT_BINARY_DIR}/libfllm_failure.a")
add_custom_command(OUTPUT "${failure_library}"
    COMMAND "${FLLM_FAILURE_RUSTC}" --edition=2021 --crate-type=staticlib
        -C opt-level=2 -C panic=abort -C relocation-model=pic
        "${CMAKE_CURRENT_SOURCE_DIR}/login_failure.rs" -o "${failure_library}"
    DEPENDS login_failure.rs greeter_lifecycle.rs session_reuse.rs display_scale.rs VERBATIM)
add_custom_target(fllm-failure-build DEPENDS "${failure_library}")
add_library(fllm-failure STATIC IMPORTED GLOBAL)
set_target_properties(fllm-failure PROPERTIES IMPORTED_LOCATION "${failure_library}")
add_dependencies(fllm-failure fllm-failure-build)
target_link_libraries(plasmalogin-common PUBLIC fllm-failure ${CMAKE_DL_LIBS} pthread m)

if(BUILD_TESTING)
    set(failure_tests "${CMAKE_CURRENT_BINARY_DIR}/login-failure-tests")
    add_custom_command(OUTPUT "${failure_tests}"
        COMMAND "${FLLM_FAILURE_RUSTC}" --edition=2021 --test
            "${CMAKE_CURRENT_SOURCE_DIR}/login_failure.rs" -o "${failure_tests}"
        DEPENDS login_failure.rs greeter_lifecycle.rs session_reuse.rs display_scale.rs VERBATIM)
    add_custom_target(fllm-failure-tests ALL DEPENDS "${failure_tests}")
    add_test(NAME login-failure-report COMMAND "${failure_tests}")
endif()

find_program(FLLM_CONNECTION_RUSTC rustc REQUIRED)
set(connection_status_library "${CMAKE_CURRENT_BINARY_DIR}/libfllm_connection_status.a")
add_custom_command(OUTPUT "${connection_status_library}"
    COMMAND "${FLLM_CONNECTION_RUSTC}" --edition=2021 --crate-type=staticlib
        -C opt-level=2 -C panic=abort -C relocation-model=pic
        "${CMAKE_SOURCE_DIR}/src/common/connection_status.rs" -o "${connection_status_library}"
    DEPENDS "${CMAKE_SOURCE_DIR}/src/common/connection_status.rs"
        "${CMAKE_SOURCE_DIR}/src/daemon/fingerprint.rs"
        "${CMAKE_SOURCE_DIR}/data/pam/arch/plasmalogin"
        "${CMAKE_SOURCE_DIR}/data/pam/arch/plasmalogin-fingerprint" VERBATIM)
add_custom_target(fllm-connection-status-build DEPENDS "${connection_status_library}")

add_library(fllm-connection-status STATIC IMPORTED GLOBAL)
set_target_properties(fllm-connection-status PROPERTIES IMPORTED_LOCATION "${connection_status_library}")
add_dependencies(fllm-connection-status fllm-connection-status-build)
