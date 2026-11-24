add_executable(helper-memory-test
    probe.cpp
    ../../src/auth/AuthPrompt.cpp
    ../../src/auth/AuthRequest.cpp)
target_link_libraries(helper-memory-test PRIVATE Qt6::Test Qt6::Qml fllm-core)
add_test(NAME helper-memory COMMAND helper-memory-test)
