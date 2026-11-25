# Actual Display event/ownership adapter with inert seat and greeter effects.
add_executable(display-lifetime-test probe.cpp
    ../../src/daemon/Display.cpp ../../src/daemon/Seat.h ../../src/daemon/Greeter.h
    ../../src/daemon/SocketServer.cpp ../../src/daemon/UserLockout.cpp ../../src/daemon/UserKeyboardConfig.cpp
    ../../src/auth/Auth.cpp ../../src/auth/AuthPrompt.cpp ../../src/auth/AuthRequest.cpp)
target_include_directories(display-lifetime-test PRIVATE "${CMAKE_SOURCE_DIR}/src/daemon" "${CMAKE_BINARY_DIR}/src/daemon")
target_link_libraries(display-lifetime-test PRIVATE plasmalogin-common Qt6::Test Qt6::DBus Qt6::Qml KF6::CoreAddons)
add_test(NAME display-lifetime COMMAND display-lifetime-test)
set_tests_properties(display-lifetime PROPERTIES TIMEOUT 20)
