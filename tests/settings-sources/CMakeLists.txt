add_executable(settings-sources-test probe.cpp)
target_include_directories(settings-sources-test PRIVATE ../../src/common)
target_link_libraries(settings-sources-test PRIVATE fllm-core Qt6::Test Qt6::DBus)
add_test(NAME settings-sources COMMAND settings-sources-test)
