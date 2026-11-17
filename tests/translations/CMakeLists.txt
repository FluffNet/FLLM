# Modified by FluffNet LLC, 2026-10-29.
cmake_minimum_required(VERSION 3.22)
project(FllmTranslationTests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(Qt6 REQUIRED COMPONENTS Core)
find_package(KF6I18n REQUIRED)
add_executable(translation-runtime runtime.cpp)
target_link_libraries(translation-runtime PRIVATE Qt6::Core KF6::I18n)

find_package(Qt6 REQUIRED COMPONENTS Gui Qml)
add_executable(failure-presentation failure-presentation.cpp)
target_link_libraries(failure-presentation PRIVATE Qt6::Gui Qt6::Qml KF6::I18n KF6::I18nQml)
