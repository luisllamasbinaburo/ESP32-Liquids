cmake_minimum_required(VERSION 3.16)
project(water_sim CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SKETCH_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../Water)

# main.cpp includes Water.ino itself
add_executable(water_sim main.cpp ${SKETCH_DIR}/Water.cpp)
target_include_directories(water_sim PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/fake ${SKETCH_DIR})

if(MSVC)
  target_compile_options(water_sim PRIVATE /W3 /wd4244 /wd4305 /D_CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(water_sim PRIVATE -Wall -Wextra)
endif()
