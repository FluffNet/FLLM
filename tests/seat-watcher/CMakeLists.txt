add_executable(seat-watcher-test probe.cpp ../../src/daemon/LogindSeat.cpp ../../src/daemon/LogindSeat.h)
target_include_directories(seat-watcher-test PRIVATE ../../src/daemon)
target_link_libraries(seat-watcher-test PRIVATE Qt6::Test Qt6::DBus fllm-core)
add_test(NAME seat-watcher COMMAND seat-watcher-test)
set_tests_properties(seat-watcher PROPERTIES TIMEOUT 20)

set(manager_interfaces)
foreach(interface Manager Seat Session)
    set_source_files_properties("${CMAKE_SOURCE_DIR}/data/interfaces/org.freedesktop.login1.${interface}.xml" PROPERTIES INCLUDE "LogindDBusTypes.h")
    qt_add_dbus_interface(manager_interfaces "${CMAKE_SOURCE_DIR}/data/interfaces/org.freedesktop.login1.${interface}.xml" "Login1${interface}")
endforeach()
add_executable(seat-retirement-test manager.cpp ${manager_interfaces}
    ../../src/daemon/SeatManager.cpp ../../src/daemon/LogindSeat.cpp
    ../../src/daemon/LogindDBusTypes.cpp ../../src/daemon/Seat.h)
target_include_directories(seat-retirement-test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_SOURCE_DIR}/src/daemon")
target_link_libraries(seat-retirement-test PRIVATE plasmalogin-common Qt6::Test Qt6::DBus Qt6::Qml)
add_test(NAME seat-retirement COMMAND seat-retirement-test)
set_tests_properties(seat-retirement PROPERTIES TIMEOUT 20)
