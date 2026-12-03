find_program(FLLM_MEMORY_RUSTC rustc REQUIRED)
set(memory_library "${CMAKE_CURRENT_BINARY_DIR}/libfllm_memory.a")
add_custom_command(OUTPUT "${memory_library}"
    COMMAND ${CMAKE_COMMAND} -E env "FLLM_DIAGNOSTIC_BUILD=${FLLM_VERSION}"
        "${FLLM_MEMORY_RUSTC}" --edition=2021 --crate-type=staticlib
        -C opt-level=2 -C panic=abort -C relocation-model=pic
        "${CMAKE_CURRENT_SOURCE_DIR}/memory.rs" -o "${memory_library}"
    DEPENDS memory.rs incident.rs VERBATIM)
add_custom_target(fllm-memory-build DEPENDS "${memory_library}")
add_library(fllm-memory STATIC IMPORTED GLOBAL)
set_target_properties(fllm-memory PROPERTIES IMPORTED_LOCATION "${memory_library}")
add_dependencies(fllm-memory fllm-memory-build)
target_include_directories(fllm-memory INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(fllm-memory INTERFACE ${CMAKE_DL_LIBS} pthread m)
if(BUILD_TESTING)
    set(memory_tests "${CMAKE_CURRENT_BINARY_DIR}/memory-diagnostics-tests")
    add_custom_command(OUTPUT "${memory_tests}"
        COMMAND "${FLLM_MEMORY_RUSTC}" --edition=2021 --test "${CMAKE_CURRENT_SOURCE_DIR}/memory.rs" -o "${memory_tests}"
        DEPENDS memory.rs incident.rs VERBATIM)
    set(trend_tests "${CMAKE_CURRENT_BINARY_DIR}/memory-trend-tests")
    add_custom_command(OUTPUT "${trend_tests}"
        COMMAND "${FLLM_MEMORY_RUSTC}" --edition=2021 --test "${CMAKE_CURRENT_SOURCE_DIR}/supervisor.rs" -o "${trend_tests}"
        DEPENDS supervisor.rs incident.rs trend.rs VERBATIM)
    add_custom_target(fllm-memory-tests ALL DEPENDS "${memory_tests}" "${trend_tests}")
    add_test(NAME memory-trend COMMAND "${trend_tests}")
    add_test(NAME memory-diagnostics COMMAND "${memory_tests}")
endif()

set(supervisor "${CMAKE_CURRENT_BINARY_DIR}/fllm-memory-supervisor")
add_custom_command(OUTPUT "${supervisor}"
    COMMAND "${FLLM_MEMORY_RUSTC}" --edition=2021 -C opt-level=2
        "${CMAKE_CURRENT_SOURCE_DIR}/supervisor.rs" -o "${supervisor}"
    DEPENDS supervisor.rs incident.rs trend.rs VERBATIM)
add_custom_target(fllm-memory-supervisor-build ALL DEPENDS "${supervisor}")
install(PROGRAMS "${supervisor}" DESTINATION ${KDE_INSTALL_LIBEXECDIR})
ecm_install_configured_files(INPUT fllm-memory-watch.service.in DESTINATION ${KDE_INSTALL_SYSTEMDUSERUNITDIR})
