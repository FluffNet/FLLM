# Actual public Qt/D-Bus adapters on a private bus; no seat/login side effects.
set(inventory_sources probe.cpp ../../src/daemon/DisplayManager.cpp)
qt_add_dbus_adaptor(inventory_sources "${CMAKE_SOURCE_DIR}/data/interfaces/org.freedesktop.DisplayManager.xml" "DisplayManager.h" PLASMALOGIN::DisplayManager)
qt_add_dbus_adaptor(inventory_sources "${CMAKE_SOURCE_DIR}/data/interfaces/org.freedesktop.DisplayManager.Seat.xml" "DisplayManager.h" PLASMALOGIN::DisplayManagerSeat)
qt_add_dbus_adaptor(inventory_sources "${CMAKE_SOURCE_DIR}/data/interfaces/org.freedesktop.DisplayManager.Session.xml" "DisplayManager.h" PLASMALOGIN::DisplayManagerSession)
add_executable(display-inventory-test ${inventory_sources})
target_include_directories(display-inventory-test PRIVATE "${CMAKE_SOURCE_DIR}/src/daemon" "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(display-inventory-test PRIVATE plasmalogin-common Qt6::Test Qt6::DBus)
add_test(NAME display-inventory COMMAND display-inventory-test)
