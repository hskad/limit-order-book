cmake_minimum_required(VERSION 3.21)
project(limit_order_book LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# An unset build type means no optimisation at all, which would silently ruin a benchmark.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(OB_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(OB_WERROR "Treat warnings as errors" OFF)

# Applied globally so that every target, including GoogleTest, is instrumented the same way.
if(OB_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

# Linked only by our own targets, so third-party code does not produce warnings we cannot fix.
add_library(ob_warnings INTERFACE)
target_compile_options(ob_warnings INTERFACE -Wall -Wextra $<$<BOOL:${OB_WERROR}>:-Werror>)

add_library(orderbook src/order_book.cpp)
target_include_directories(orderbook PUBLIC include)
target_link_libraries(orderbook PRIVATE ob_warnings)

add_library(ob_command app/command.cpp)
target_include_directories(ob_command PUBLIC app)
target_link_libraries(ob_command PUBLIC orderbook PRIVATE ob_warnings)

add_executable(orderbook_cli app/main.cpp)
target_link_libraries(orderbook_cli PRIVATE ob_command ob_warnings)

add_executable(orderbook_bench bench/main.cpp bench/workload.cpp)
target_link_libraries(orderbook_bench PRIVATE orderbook ob_warnings)
string(TOUPPER "${CMAKE_BUILD_TYPE}" build_type_upper)
target_compile_definitions(orderbook_bench PRIVATE
  OB_BUILD_TYPE="${CMAKE_BUILD_TYPE}"
  OB_BUILD_FLAGS="${CMAKE_CXX_FLAGS_${build_type_upper}}")

include(CTest)  # defines BUILD_TESTING, which is ON by default
if(BUILD_TESTING)
  include(FetchContent)
  if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)  # timestamp downloaded files at extraction; silences a warning
  endif()
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.tar.gz
    URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)

  add_executable(orderbook_tests
    tests/order_book_test.cpp
    tests/command_test.cpp
    tests/randomised_test.cpp)
  target_link_libraries(orderbook_tests PRIVATE ob_command ob_warnings GTest::gtest_main)

  include(GoogleTest)
  gtest_discover_tests(orderbook_tests)
endif()
