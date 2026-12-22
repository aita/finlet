# Finlet UI: a UI library with swappable renderer and platform backends.
# It builds on its own; nothing outside this directory is read.
#
#   cmake -S . -B build
#   cmake --build build
#   ctest --test-dir build --output-on-failure      (add -C Debug with a multi-config generator)
cmake_minimum_required(VERSION 3.21)
project(finlet LANGUAGES CXX)

option(FINLET_TESTS "Build Finlet's tests" ${PROJECT_IS_TOP_LEVEL})
option(FINLET_WERROR "Treat warnings as errors" OFF)
option(FINLET_SANITIZE "Build with AddressSanitizer and UBSan (gcc, clang)" OFF)

set(FINLET_SOURCES
    src/draw.cpp
)
add_library(finlet STATIC ${FINLET_SOURCES})
add_library(finlet::finlet ALIAS finlet)
target_include_directories(finlet PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(finlet PUBLIC cxx_std_20)
# A program that gives Finlet its own types (types.hpp) points FINLET_CONFIG_DIR at the
# directory holding its finlet_config.hpp.
set(FINLET_CONFIG_DIR "" CACHE PATH "Directory of a finlet_config.hpp to build with (empty: Finlet's own types)")
if(FINLET_CONFIG_DIR)
    target_include_directories(finlet PUBLIC ${FINLET_CONFIG_DIR})
    target_compile_definitions(finlet PUBLIC FINLET_USE_CONFIG)
endif()

# The rules of an engine core that embeds it: no exceptions thrown or caught, no RTTI.
# (MSVC keeps its default /EHsc, as an engine that embeds it may: the code throws
# nothing, and the standard library's headers are left as they are.)
add_library(finlet_flags INTERFACE)
if(MSVC)
    target_compile_options(finlet_flags INTERFACE /W4 /GR- /utf-8 /permissive-)
    if(FINLET_WERROR)
        target_compile_options(finlet_flags INTERFACE /WX)
    endif()
else()
    target_compile_options(finlet_flags INTERFACE -Wall -Wextra -Wpedantic -fno-exceptions -fno-rtti)
    if(FINLET_WERROR)
        target_compile_options(finlet_flags INTERFACE -Werror)
    endif()
    if(FINLET_SANITIZE)
        target_compile_options(finlet_flags INTERFACE -fsanitize=address,undefined
                               -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
        target_link_options(finlet_flags INTERFACE -fsanitize=address,undefined)
    endif()
endif()
target_link_libraries(finlet PRIVATE finlet_flags)

if(FINLET_TESTS)
    enable_testing()
    set(FINLET_TEST_SOURCES
        tests/main.cpp
        tests/test_types.cpp
        tests/test_draw.cpp
        tests/test_backend.cpp
        tests/test_config.cpp
    )
    add_executable(finlet_tests ${FINLET_TEST_SOURCES})
    target_link_libraries(finlet_tests PRIVATE finlet finlet_flags)
    add_test(NAME finlet_tests COMMAND finlet_tests)

    # The same tests with the program's own types and allocator injected
    # (tests/foreign/finlet_config.hpp), on a library built with that config.
    add_library(finlet_foreign STATIC ${FINLET_SOURCES})
    target_include_directories(finlet_foreign PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
                                                     ${CMAKE_CURRENT_SOURCE_DIR}/tests/foreign)
    target_compile_definitions(finlet_foreign PUBLIC FINLET_USE_CONFIG)
    target_compile_features(finlet_foreign PUBLIC cxx_std_20)
    target_link_libraries(finlet_foreign PRIVATE finlet_flags)
    add_executable(finlet_tests_foreign ${FINLET_TEST_SOURCES})
    target_link_libraries(finlet_tests_foreign PRIVATE finlet_foreign finlet_flags)
    add_test(NAME finlet_tests_foreign COMMAND finlet_tests_foreign)
endif()
