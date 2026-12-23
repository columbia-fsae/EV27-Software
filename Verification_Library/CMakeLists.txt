cmake_minimum_required(VERSION 3.22)

# EV verification library: peripheral and chip-connectivity checks for CubeMX projects.
#
# In a CubeMX CMake project's top-level CMakeLists.txt:
#
#   add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../Verification_Library ev_verify)
#   target_link_libraries(${CMAKE_PROJECT_NAME} stm32cubemx ev_verify)
#
# The library borrows include paths, defines and the HAL from the `stm32cubemx` target, so it
# builds against whichever family the .ioc was generated for.

option(EV_VERIFY_HOST_TESTS "Build host unit tests instead of the firmware library" OFF)

if(NOT EV_VERIFY_HOST_TESTS AND NOT TARGET ev_verify)
    add_library(ev_verify STATIC
        src/ev_verify.c
        src/ev_verify_can.c
        src/ev_verify_i2c.c
        src/ev_verify_spi.c
        src/ev_verify_uart.c
    )
    target_include_directories(ev_verify PUBLIC include)

    if(TARGET stm32cubemx)
        target_link_libraries(ev_verify PUBLIC stm32cubemx)
    else()
        message(WARNING "ev_verify: no stm32cubemx target; add_subdirectory(cmake/stm32cubemx) first")
    endif()
endif()

# Host-side unit tests against a fake HAL: cmake -S . -B build-host -DEV_VERIFY_HOST_TESTS=ON
if(EV_VERIFY_HOST_TESTS)
    project(ev_verify_host_tests C)
    add_executable(ev_verify_host_tests
        tests/test_main.c
        src/ev_verify.c
        src/ev_verify_i2c.c
        src/ev_verify_spi.c
        src/ev_verify_uart.c
    )
    target_include_directories(ev_verify_host_tests PRIVATE include tests)
    target_compile_definitions(ev_verify_host_tests PRIVATE EV_VERIFY_HAL_HEADER="fake_hal.h")
    target_compile_options(ev_verify_host_tests PRIVATE -Wall -Wextra -Wpedantic)
    enable_testing()
    add_test(NAME ev_verify_host_tests COMMAND ev_verify_host_tests)
endif()
