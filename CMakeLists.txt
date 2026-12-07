# Desktop build of the physics checks (tests/) and the simulator (tools/simulator/).
# The sketch itself is built with the Arduino IDE or arduino-cli.
cmake_minimum_required(VERSION 3.16)
project(ESP32Water LANGUAGES CXX)

add_library(water Water/Water.cpp)
target_include_directories(water PUBLIC Water)
target_compile_features(water PUBLIC cxx_std_11)
if(MSVC)
    target_compile_options(water PRIVATE /W4 /WX)
else()
    target_compile_options(water PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(water_tests tests/water_tests.cpp)
    target_link_libraries(water_tests PRIVATE water)
    add_test(NAME physics_checks COMMAND water_tests)
endif()

add_subdirectory(tools/simulator)
