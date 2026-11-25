add_executable(helper-memory-test
    probe.cpp
    ../../src/auth/AuthPrompt.cpp
    ../../src/auth/AuthRequest.cpp)
target_link_libraries(helper-memory-test PRIVATE Qt6::Test Qt6::Qml fllm-core)
add_test(NAME helper-memory COMMAND helper-memory-test)
add_executable(helper-framing-test framing.cpp ../../src/common/SafeDataStream.cpp)
target_link_libraries(helper-framing-test PRIVATE Qt6::Test Qt6::Network fllm-core)
add_test(NAME helper-framing COMMAND helper-framing-test)
set_tests_properties(helper-framing PROPERTIES TIMEOUT 15)
# The production Auth.cpp is compiled unchanged. Only its generated installed
# helper path points at this isolated no-PAM child; nothing is installed.
set(fixture_child "${CMAKE_CURRENT_BINARY_DIR}/fixture-bin/plasmalogin-helper")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fixture-bin" "${CMAKE_CURRENT_BINARY_DIR}/fixture-config")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/fixture-config/Constants.h" "#pragma once\n#define LIBEXEC_INSTALL_DIR \"${CMAKE_CURRENT_BINARY_DIR}/fixture-bin\"\n")
find_program(FLLM_FIXTURE_RUSTC rustc REQUIRED)
add_custom_command(OUTPUT "${fixture_child}"
    COMMAND "${FLLM_FIXTURE_RUSTC}" --edition=2021 -D warnings "${CMAKE_CURRENT_SOURCE_DIR}/child.rs" -o "${fixture_child}"
    DEPENDS child.rs VERBATIM)
add_custom_target(helper-lifetime-child DEPENDS "${fixture_child}")
add_executable(helper-lifetime-test lifetime.cpp ../../src/auth/Auth.cpp ../../src/auth/AuthPrompt.cpp ../../src/auth/AuthRequest.cpp ../../src/common/SafeDataStream.cpp)
target_include_directories(helper-lifetime-test BEFORE PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/fixture-config" "${CMAKE_SOURCE_DIR}/src/common")
target_link_libraries(helper-lifetime-test PRIVATE Qt6::Test Qt6::Qml Qt6::Network fllm-core)
add_dependencies(helper-lifetime-test helper-lifetime-child)
add_test(NAME helper-lifetime COMMAND helper-lifetime-test)
set_tests_properties(helper-lifetime PROPERTIES TIMEOUT 45)
add_executable(descriptor-ownership-test descriptor.cpp ../../src/common/filedescriptor.cpp)
target_link_libraries(descriptor-ownership-test PRIVATE Qt6::Test fllm-core)
add_test(NAME descriptor-ownership COMMAND descriptor-ownership-test)

add_executable(helper-environment-test environment.cpp)
target_link_libraries(helper-environment-test PRIVATE Qt6::Test Qt6::Gui Qt6::Qml fllm-core)
add_test(NAME helper-environment COMMAND helper-environment-test)

add_executable(helper-launch-test launch.cpp)
target_link_libraries(helper-launch-test PRIVATE Qt6::Test fllm-core)
add_test(NAME helper-launch COMMAND helper-launch-test)
