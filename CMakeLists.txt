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
