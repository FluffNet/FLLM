# SPDX-License-Identifier: GPL-2.0-or-later
add_executable(greeter-event-test probe.cpp ../../src/frontend/greeter/greetereventfilter.cpp)
target_link_libraries(greeter-event-test PRIVATE Qt6::Test Qt6::Quick Qt6::WaylandClientPrivate KF6::ScreenDpms fllm-core fllm-memory)
add_test(NAME greeter-events COMMAND greeter-event-test)
set_tests_properties(greeter-events PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
