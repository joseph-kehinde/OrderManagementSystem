cmake_minimum_required(VERSION 3.14)
project(OrderManagementSystem VERSION 1.0.0 LANGUAGES CXX)

# Set C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Project options
option(BUILD_TESTS "Build tests" ON)
option(ENABLE_COVERAGE "Enable code coverage" OFF)
option(ENABLE_ASAN "Enable Address Sanitizer" OFF)

# Include directories
include_directories(${CMAKE_CURRENT_SOURCE_DIR})

# Add source files
set(SOURCES
    OrderManagementSystem.cpp
    order_book.cpp
    concurrent_priority_queue.cpp
    simple_quote_adjuster.cpp
)

# Add executable
add_executable(OrderManagementSystem ${SOURCES} Main.cpp)

# Link libraries
target_link_libraries(OrderManagementSystem PRIVATE 
    Threads::Threads
)

# Enable testing if requested
if(BUILD_TESTS)
    enable_testing()
    
    # Find GTest
    find_package(GTest REQUIRED)
    include(GoogleTest)
    
    # Add test executable
    add_executable(OrderManagementSystemTests
        ${SOURCES}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/order_book_test.cpp
    )
    
    target_link_libraries(OrderManagementSystemTests PRIVATE
        GTest::GTest
        GTest::Main
    )
    
    # Add test cases
    gtest_discover_tests(OrderManagementSystemTests)
    
    # Enable code coverage if requested
    if(ENABLE_COVERAGE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(OrderManagementSystemTests PRIVATE --coverage -fprofile-arcs -ftest-coverage)
        target_link_libraries(OrderManagementSystemTests PRIVATE --coverage)
    endif()
    
    # Enable Address Sanitizer if requested
    if(ENABLE_ASAN AND NOT MSVC)
        target_compile_options(OrderManagementSystemTests PRIVATE -fsanitize=address -fno-omit-frame-pointer)
        target_link_libraries(OrderManagementSystemTests PRIVATE -fsanitize=address)
    endif()
endif()

# Installation
install(TARGETS OrderManagementSystem
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)

# Add uninstall target
if(NOT TARGET uninstall)
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake_uninstall.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/cmake_uninstall.cmake"
        IMMEDIATE @ONLY
    )

    add_custom_target(uninstall
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_BINARY_DIR}/cmake_uninstall.cmake
    )
endif()
