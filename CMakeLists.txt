cmake_minimum_required(VERSION 3.20)
project(MultiOrderBook LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Threads REQUIRED)

add_library(orderbook Order.cpp Orderbook.cpp)
target_include_directories(orderbook PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(orderbook PUBLIC Threads::Threads)
if(NOT MSVC)
  target_compile_options(orderbook PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(orderbook_demo main.cpp)
target_link_libraries(orderbook_demo PRIVATE orderbook)

option(BUILD_TESTS "Build unit tests" ON)
if(BUILD_TESTS)
  enable_testing()
  include(FetchContent)
  FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.15.2)
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
  add_executable(orderbook_tests tests/OrderbookTest.cpp)
  target_link_libraries(orderbook_tests PRIVATE orderbook GTest::gtest_main)
  include(GoogleTest)
  gtest_discover_tests(orderbook_tests PROPERTIES TIMEOUT 10)
endif()
