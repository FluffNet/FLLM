# Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
cmake_minimum_required(VERSION 3.22)
project(FllmTranslationTests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(Qt6 REQUIRED COMPONENTS Core)
find_package(KF6I18n REQUIRED)
add_executable(translation-runtime runtime.cpp)
target_link_libraries(translation-runtime PRIVATE Qt6::Core KF6::I18n)
