find_program(FLLM_PAM_RUSTC rustc REQUIRED)
set(pam_library "${CMAKE_CURRENT_BINARY_DIR}/libfllm_pam.a")
add_custom_command(OUTPUT "${pam_library}"
    COMMAND "${FLLM_PAM_RUSTC}" --edition=2021 --crate-type=staticlib -D warnings -C opt-level=2 -C panic=abort -C relocation-model=pic
        "${CMAKE_CURRENT_SOURCE_DIR}/pam.rs" -o "${pam_library}"
    DEPENDS pam.rs login.rs VERBATIM)
add_custom_target(fllm-pam-build DEPENDS "${pam_library}")
add_library(fllm-pam STATIC IMPORTED GLOBAL)
set_target_properties(fllm-pam PROPERTIES IMPORTED_LOCATION "${pam_library}")
add_dependencies(fllm-pam fllm-pam-build)
target_link_libraries(fllm-pam INTERFACE ${PAM_LIBRARIES} ${CMAKE_DL_LIBS} pthread m)
if(BUILD_TESTING)
    set(pam_tests "${CMAKE_CURRENT_BINARY_DIR}/fllm-pam-tests")
    add_custom_command(OUTPUT "${pam_tests}"
        COMMAND "${FLLM_PAM_RUSTC}" --edition=2021 --test -D warnings "${CMAKE_CURRENT_SOURCE_DIR}/pam.rs" -o "${pam_tests}"
        DEPENDS pam.rs login.rs VERBATIM)
    add_custom_target(fllm-pam-tests ALL DEPENDS "${pam_tests}")
    add_test(NAME rust-pam-lifetime COMMAND "${pam_tests}")
endif()

# The existing X11 helper alone links system Xau; Qt/QML/Wayland processes do not
# acquire an additional X11 dependency from this native ownership implementation.
set(x11_library "${CMAKE_CURRENT_BINARY_DIR}/libfllm_x11.a")
add_custom_command(OUTPUT "${x11_library}"
    COMMAND "${FLLM_PAM_RUSTC}" --edition=2021 --crate-type=staticlib -D warnings -C opt-level=2 -C panic=abort -C relocation-model=pic
        "${CMAKE_CURRENT_SOURCE_DIR}/x11.rs" -o "${x11_library}"
    DEPENDS x11.rs x11_runtime.rs VERBATIM)
add_custom_target(fllm-x11-build DEPENDS "${x11_library}")
add_library(fllm-x11 STATIC IMPORTED GLOBAL)
set_target_properties(fllm-x11 PROPERTIES IMPORTED_LOCATION "${x11_library}")
add_dependencies(fllm-x11 fllm-x11-build)
target_link_libraries(fllm-x11 INTERFACE PkgConfig::LIBXAU ${CMAKE_DL_LIBS} pthread m)
if(BUILD_TESTING)
    set(x11_tests "${CMAKE_CURRENT_BINARY_DIR}/fllm-x11-tests")
    add_custom_command(OUTPUT "${x11_tests}"
        COMMAND "${FLLM_PAM_RUSTC}" --edition=2021 --test -D warnings "${CMAKE_CURRENT_SOURCE_DIR}/x11.rs" -o "${x11_tests}"
        DEPENDS x11.rs x11_runtime.rs VERBATIM)
    add_custom_target(fllm-x11-tests ALL DEPENDS "${x11_tests}")
    add_test(NAME rust-x11-ownership COMMAND "${x11_tests}")
endif()
