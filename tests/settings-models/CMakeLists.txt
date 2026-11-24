add_executable(settings-model-test probe.cpp ../../src/frontend/settings/models/sessionmodel.cpp)
target_link_libraries(settings-model-test PRIVATE Qt6::Test KF6::ConfigCore KF6::I18n fllm-core)
add_test(NAME settings-models COMMAND settings-model-test)
