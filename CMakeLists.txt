cmake_minimum_required(VERSION 3.25)
project(ThreadPool CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

add_compile_options(
  -Wall -Wextra -Wpedantic
  $<$<CONFIG:Release>:-O3>
  $<$<CONFIG:Release>:-DNDEBUG>
  $<$<CONFIG:Release>:-march=native>
  $<$<CONFIG:Debug>:-g>
  $<$<CONFIG:Debug>:-fsanitize=address>
)

add_link_options(
  $<$<CONFIG:Debug>:-fsanitize=address>
)

add_executable(threadpool_demo src/main.cpp)
target_include_directories(threadpool_demo PRIVATE include)
target_link_libraries(threadpool_demo PRIVATE pthread)

add_executable(benchmark src/benchmark.cpp)
target_include_directories(benchmark PRIVATE include)
target_link_libraries(benchmark PRIVATE pthread)
