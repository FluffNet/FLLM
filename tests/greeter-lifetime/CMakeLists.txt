# SPDX-License-Identifier: BSD-2-Clause
# Private test injection, never installed or loaded by an ordinary application.
add_library(greeter-lifetime-probe MODULE probe.cpp)
target_link_libraries(greeter-lifetime-probe PRIVATE Qt::Gui Qt::Quick)
