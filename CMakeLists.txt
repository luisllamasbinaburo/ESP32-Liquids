# Desktop build of the physics checks (tests/) and the simulator (tools/simulator/).
# The sketch itself is built with the Arduino IDE or arduino-cli.
cmake_minimum_required(VERSION 3.16)
project(ESP32Liquids LANGUAGES CXX)

add_library(liquids Liquids/Tank.cpp)
target_include_directories(liquids PUBLIC Liquids)
target_compile_features(liquids PUBLIC cxx_std_11)
if(MSVC)
    target_compile_options(liquids PRIVATE /W4 /WX)
else()
    target_compile_options(liquids PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(liquids_tests tests/liquids_tests.cpp)
    target_link_libraries(liquids_tests PRIVATE liquids)
    add_test(NAME physics_checks COMMAND liquids_tests)
endif()

add_subdirectory(tools/simulator)
