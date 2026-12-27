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
    src/bitmap.cpp
    src/choices.cpp
    src/curve.cpp
    src/draw.cpp
    src/fields.cpp
    src/fonts.cpp
    src/form.cpp
    src/inspect.cpp
    src/json.cpp
    src/layout.cpp
    src/lists.cpp
    src/paint.cpp
    src/popups.cpp
    src/panes.cpp
    src/motion.cpp src/rich.cpp
    src/router.cpp
    src/scroll.cpp
    src/shortcut.cpp
    src/style.cpp
    src/text.cpp
    src/theme.cpp
    src/tree.cpp
    src/ui.cpp
    src/widget.cpp
    src/widgets.cpp
)
add_library(finlet STATIC ${FINLET_SOURCES})
add_library(finlet::finlet ALIAS finlet)
target_include_directories(finlet PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(finlet SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb)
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
    target_compile_options(finlet_flags INTERFACE -Wall -Wextra -Wpedantic
                           $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions> $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>)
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
        tests/test_bitmap.cpp
        tests/test_curve.cpp
        tests/test_draw.cpp
        tests/test_fields.cpp
        tests/test_paint.cpp
        tests/test_popups.cpp
        tests/test_theme.cpp
        tests/test_backend.cpp
        tests/test_focus.cpp
        tests/test_gestures.cpp
        tests/test_inspect.cpp
        tests/test_config.cpp
        tests/test_layout.cpp
        tests/test_random.cpp
        tests/test_motion.cpp
        tests/test_rich.cpp
        tests/test_router.cpp
        tests/test_scroll.cpp
        tests/test_style.cpp
        tests/test_text.cpp
        tests/test_tree.cpp
        tests/test_ui.cpp
        tests/test_lists.cpp
        tests/test_panes.cpp
        tests/test_widgets.cpp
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
    target_include_directories(finlet_foreign SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb)
    target_compile_features(finlet_foreign PUBLIC cxx_std_20)
    target_link_libraries(finlet_foreign PRIVATE finlet_flags)
    add_executable(finlet_tests_foreign ${FINLET_TEST_SOURCES})
    target_link_libraries(finlet_tests_foreign PRIVATE finlet_foreign finlet_flags)
    add_test(NAME finlet_tests_foreign COMMAND finlet_tests_foreign)
endif()

# The SDL3 backend (*_sdl3.cpp in backends/): optional; nothing else in Finlet uses SDL.
# SDL3 is the program's (an existing SDL3::SDL3 or SDL3::SDL3-static target, or
# find_package with FINLET_SDL3_SYSTEM=ON), or fetched at a pinned release and linked
# statically (FETCHCONTENT_SOURCE_DIR_SDL3 points it at a local checkout).
option(FINLET_SDL3 "Build the SDL3 backend" OFF)
option(FINLET_SDL3_SYSTEM "Use an installed SDL3 (find_package) for the SDL3 backend" OFF)
if(FINLET_SDL3)
    if(TARGET SDL3::SDL3)
        set(FINLET_SDL3_TARGET SDL3::SDL3)
    elseif(TARGET SDL3::SDL3-static)
        set(FINLET_SDL3_TARGET SDL3::SDL3-static)
    elseif(FINLET_SDL3_SYSTEM)
        find_package(SDL3 REQUIRED CONFIG)
        set(FINLET_SDL3_TARGET SDL3::SDL3)
    else()
        include(FetchContent)
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
        set(SDL_TESTS OFF CACHE BOOL "" FORCE)
        set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(SDL3
            GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
            GIT_TAG release-3.4.20
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(SDL3)
        set(FINLET_SDL3_TARGET SDL3::SDL3-static)
    endif()

    add_library(finlet_sdl3 STATIC
        backends/platform_sdl3.cpp
        backends/renderer_sdl3.cpp
    )
    add_library(finlet::sdl3 ALIAS finlet_sdl3)
    target_link_libraries(finlet_sdl3 PUBLIC finlet ${FINLET_SDL3_TARGET} PRIVATE finlet_flags)

    if(FINLET_TESTS)
        add_executable(finlet_sdl3_tests tests/main.cpp tests/test_sdl3.cpp)
        target_include_directories(finlet_sdl3_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        target_link_libraries(finlet_sdl3_tests PRIVATE finlet_sdl3 finlet_flags)
        add_test(NAME finlet_sdl3_tests COMMAND finlet_sdl3_tests)
    endif()
endif()

# Finlet's windowing library (platform_*.cpp in backends/): windows, input and input methods on the system's own
# API. On systems it does not know yet, make_window_system gives null.
option(FINLET_WINDOW "Build Finlet's windowing library" ON)
if(FINLET_WINDOW)
    if(WIN32)
        add_library(finlet_window STATIC backends/platform_win32.cpp)
        target_link_libraries(finlet_window PRIVATE user32 gdi32 imm32 shell32 ole32)
    elseif(UNIX AND NOT APPLE AND NOT EMSCRIPTEN)
        # (X11's and Wayland's libraries are loaded when a program runs: nothing to link, and no headers.)
        add_library(finlet_window STATIC
            backends/platform_linux.cpp backends/platform_x11.cpp backends/platform_wayland.cpp)
        target_link_libraries(finlet_window PRIVATE ${CMAKE_DL_LIBS})
    elseif(EMSCRIPTEN)
        add_library(finlet_window STATIC backends/platform_web.cpp)
    else()
        add_library(finlet_window STATIC backends/platform_none.cpp)
    endif()
    add_library(finlet::window ALIAS finlet_window)
    target_link_libraries(finlet_window PUBLIC finlet PRIVATE finlet_flags)

    if(FINLET_TESTS AND WIN32)
        add_executable(finlet_window_tests tests/main.cpp tests/test_platform_win32.cpp)
        target_include_directories(finlet_window_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        target_link_libraries(finlet_window_tests PRIVATE finlet_window finlet_flags user32 imm32)
        add_test(NAME finlet_window_tests COMMAND finlet_window_tests)
    elseif(FINLET_TESTS AND UNIX AND NOT APPLE AND NOT EMSCRIPTEN)
        add_executable(finlet_window_tests tests/main.cpp tests/test_platform_x11.cpp)
        target_include_directories(finlet_window_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests ${CMAKE_CURRENT_SOURCE_DIR}/backends)
        target_link_libraries(finlet_window_tests PRIVATE finlet_window finlet_flags ${CMAKE_DL_LIBS})
        add_test(NAME finlet_window_tests COMMAND finlet_window_tests)
        find_package(Threads REQUIRED)
        add_executable(finlet_wayland_tests tests/main.cpp tests/test_platform_wayland.cpp)
        target_include_directories(finlet_wayland_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests ${CMAKE_CURRENT_SOURCE_DIR}/backends)
        target_link_libraries(finlet_wayland_tests PRIVATE finlet_window finlet_flags Threads::Threads ${CMAKE_DL_LIBS})
        add_test(NAME finlet_wayland_tests COMMAND finlet_wayland_tests)
    endif()
endif()

# Finlet's renderers on graphics APIs (renderer*.cpp in backends/), for the windows of its windowing library:
# OpenGL 3.3, Direct3D 11 and Vulkan 1.0. Nothing is linked for OpenGL and Vulkan: their
# libraries are loaded when a program runs, and a system without one still starts. Vulkan needs
# its headers to build (the Vulkan SDK, or FINLET_VULKAN_HEADERS); without them it is left out.
option(FINLET_RENDERERS "Build Finlet's renderers" ON)
option(FINLET_VULKAN "Build the Vulkan renderer, where its headers are" ON)
option(FINLET_NEED_VULKAN "Stop when the Vulkan headers are not found (for CI)" OFF)
if(FINLET_RENDERERS AND FINLET_WINDOW)
    add_library(finlet_renderers STATIC backends/renderers.cpp)
    add_library(finlet::renderers ALIAS finlet_renderers)
    target_link_libraries(finlet_renderers PUBLIC finlet_window PRIVATE finlet_flags)
    if(WIN32)
        target_sources(finlet_renderers PRIVATE
            backends/renderer_opengl.cpp backends/gl_wgl.cpp backends/renderer_direct3d11.cpp)
        target_compile_definitions(finlet_renderers PRIVATE FINLET_HAS_OPENGL FINLET_HAS_DIRECT3D11)
        target_link_libraries(finlet_renderers PRIVATE user32 gdi32 opengl32 d3d11 dxgi d3dcompiler)
        set(FINLET_HAS_SYSTEM ON)
    elseif(UNIX AND NOT APPLE AND NOT EMSCRIPTEN)
        target_sources(finlet_renderers PRIVATE backends/renderer_opengl.cpp backends/gl_glx.cpp backends/gl_egl.cpp)
        target_compile_definitions(finlet_renderers PRIVATE FINLET_HAS_OPENGL)
        target_link_libraries(finlet_renderers PRIVATE ${CMAKE_DL_LIBS})
        set(FINLET_HAS_SYSTEM ON)
    elseif(EMSCRIPTEN)
        target_sources(finlet_renderers PRIVATE backends/renderer_opengl.cpp backends/gl_webgl.cpp)
        target_compile_definitions(finlet_renderers PRIVATE FINLET_HAS_OPENGL)
        set(FINLET_HAS_SYSTEM OFF)    # (its tests need a page)
    else()
        set(FINLET_HAS_SYSTEM OFF)
    endif()
    if(FINLET_HAS_SYSTEM AND FINLET_VULKAN)
        find_path(FINLET_VULKAN_HEADERS vulkan/vulkan.h
            HINTS ENV VULKAN_SDK PATH_SUFFIXES Include include
            DOC "The folder that has vulkan/vulkan.h")
        if(FINLET_VULKAN_HEADERS)
            target_sources(finlet_renderers PRIVATE backends/renderer_vulkan.cpp)
            target_compile_definitions(finlet_renderers PRIVATE FINLET_HAS_VULKAN)
            target_include_directories(finlet_renderers SYSTEM PRIVATE ${FINLET_VULKAN_HEADERS})
        elseif(FINLET_NEED_VULKAN)
            message(FATAL_ERROR "Finlet: no Vulkan headers (FINLET_VULKAN_HEADERS)")
        else()
            message(WARNING "Finlet: no Vulkan headers, no Vulkan renderer")
        endif()
    endif()

    if(FINLET_TESTS AND FINLET_HAS_SYSTEM)
        add_executable(finlet_renderer_tests tests/main.cpp tests/test_renderers.cpp)
        target_include_directories(finlet_renderer_tests PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        target_link_libraries(finlet_renderer_tests PRIVATE finlet_renderers finlet_flags ${CMAKE_DL_LIBS})
        get_target_property(FINLET_RENDERER_KINDS finlet_renderers COMPILE_DEFINITIONS)
        target_compile_definitions(finlet_renderer_tests PRIVATE ${FINLET_RENDERER_KINDS})
        add_test(NAME finlet_renderer_tests COMMAND finlet_renderer_tests)
    endif()
endif()

# A program of its own (app.hpp): windows, a renderer and the user interface together.
if(FINLET_RENDERERS AND FINLET_WINDOW)
    add_library(finlet_app STATIC src/app.cpp)
    add_library(finlet::app ALIAS finlet_app)
    target_link_libraries(finlet_app PUBLIC finlet_renderers PRIVATE finlet_flags)
    if(FINLET_TESTS AND FINLET_HAS_SYSTEM)
        add_executable(finlet_app_tests tests/main.cpp tests/test_app.cpp)
        target_include_directories(finlet_app_tests PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/tests
            ${CMAKE_CURRENT_SOURCE_DIR}/backends)
        target_link_libraries(finlet_app_tests PRIVATE finlet_app finlet_flags ${CMAKE_DL_LIBS})
        add_test(NAME finlet_app_tests COMMAND finlet_app_tests)
    endif()
    option(FINLET_SAMPLES "Build the samples in C++ and C" ${PROJECT_IS_TOP_LEVEL})
    if(FINLET_SAMPLES AND FINLET_HAS_SYSTEM)
        add_executable(finlet_form samples/form.cpp)
        target_link_libraries(finlet_form PRIVATE finlet_app finlet_flags)
        add_executable(finlet_hello samples/hello.cpp)
        target_link_libraries(finlet_hello PRIVATE finlet_app finlet_flags)
    endif()
endif()

# The C API (capi/finlet.h): a library that other languages load, and embed.hpp for an engine
# that has its own Ui. Where Finlet has no windows, fin_open fails and fin_open_test works.
option(FINLET_C "Build the C API, a shared library" ${PROJECT_IS_TOP_LEVEL})
add_library(finlet_c_embed STATIC EXCLUDE_FROM_ALL capi/finlet_c.cpp)
target_include_directories(finlet_c_embed PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/capi)
target_link_libraries(finlet_c_embed PUBLIC finlet PRIVATE finlet_flags)
if(FINLET_C AND EMSCRIPTEN)
    # For a browser all of Finlet in one static library, which a program compiled by Snakehead
    # links (ffi_library's web=).
    set(FINLET_C OFF)
    add_library(finlet_c STATIC capi/finlet_c.cpp backends/platform_web.cpp backends/renderers.cpp
        backends/renderer_opengl.cpp backends/gl_webgl.cpp src/app.cpp ${FINLET_SOURCES})
    target_include_directories(finlet_c PUBLIC include capi)
    target_include_directories(finlet_c SYSTEM PRIVATE third_party/stb)
    target_compile_features(finlet_c PUBLIC cxx_std_20)
    target_compile_definitions(finlet_c PRIVATE FINLET_C_APP FINLET_HAS_OPENGL)
    target_link_libraries(finlet_c PRIVATE finlet_flags)
    set_target_properties(finlet_c PROPERTIES ARCHIVE_OUTPUT_DIRECTORY $<1:${CMAKE_CURRENT_SOURCE_DIR}/python/build/web>)
endif()
if(FINLET_C)
    add_library(finlet_c SHARED capi/finlet_c.cpp)
    if(WIN32)
        # Exports what the header declares (whose declarations cffi reads: no dllexport there).
        file(STRINGS capi/finlet.h FINLET_C_LINES REGEX "^[a-z].*fin_[a-z0-9_]+\\(")
        set(FINLET_C_DEF "EXPORTS\n")
        foreach(FINLET_LINE IN LISTS FINLET_C_LINES)
            string(REGEX MATCH "fin_[a-z0-9_]+\\(" FINLET_NAME "${FINLET_LINE}")
            string(REPLACE "(" "" FINLET_NAME "${FINLET_NAME}")
            string(APPEND FINLET_C_DEF "    ${FINLET_NAME}\n")
        endforeach()
        file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/finlet_c.def CONTENT "${FINLET_C_DEF}")
        target_sources(finlet_c PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/finlet_c.def)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS capi/finlet.h)
    endif()
    target_include_directories(finlet_c PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/capi)
    target_link_libraries(finlet_c PRIVATE finlet finlet_flags)
    set_target_properties(finlet_c PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
    if(TARGET finlet_app)
        target_link_libraries(finlet_c PRIVATE finlet_app)
        target_compile_definitions(finlet_c PRIVATE FINLET_C_APP)
    endif()
    if(NOT WIN32)
        foreach(FINLET_PART finlet finlet_window finlet_renderers finlet_app)
            if(TARGET ${FINLET_PART})
                set_target_properties(${FINLET_PART} PROPERTIES POSITION_INDEPENDENT_CODE ON)
            endif()
        endforeach()
    endif()
    if(FINLET_SAMPLES AND FINLET_HAS_SYSTEM)
        enable_language(C)
        add_executable(finlet_hello_c samples/hello.c)
        target_compile_features(finlet_hello_c PRIVATE c_std_99)
        target_link_libraries(finlet_hello_c PRIVATE finlet_c finlet_flags)
    endif()
    if(FINLET_TESTS)
        add_executable(finlet_embed_tests tests/main.cpp tests/other_stb.cpp tests/test_embed.cpp)
        target_include_directories(finlet_embed_tests SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb)
        target_include_directories(finlet_embed_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        target_link_libraries(finlet_embed_tests PRIVATE finlet_c_embed finlet_flags)
        add_test(NAME finlet_embed_tests COMMAND finlet_embed_tests)
        add_executable(finlet_c_tests tests/main.cpp tests/test_capi.cpp)
        target_include_directories(finlet_c_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
        target_link_libraries(finlet_c_tests PRIVATE finlet_c finlet_flags)
        add_test(NAME finlet_c_tests COMMAND finlet_c_tests)
        # (Where the library is, also when FINLET_PYTHON puts it elsewhere.)
        set_tests_properties(finlet_c_tests PROPERTIES ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:finlet_c>")
    endif()
endif()

# The Python package (python/finlet) on CPython: the module _finlet, made by cffi. pip builds it with
# all of Finlet inside (pyproject.toml). Otherwise it and the C API's library are both in python/build,
# where the package's snakehead.build files look for the library too. Build it as Release: CPython's
# own library is one.
option(FINLET_PYTHON "Build the Python package's module (needs cffi)" OFF)
if(FINLET_PYTHON AND (SKBUILD OR TARGET finlet_c))
    enable_language(C)
    set(FINLET_SABI USE_SABI 3.12)
    set(FINLET_SABI_COMPONENT Development.SABIModule)
    if(SKBUILD AND NOT SKBUILD_SABI_VERSION)    # (a free-threaded CPython has no stable ABI)
        set(FINLET_SABI "")
        set(FINLET_SABI_COMPONENT "")
    endif()
    find_package(Python 3.12 REQUIRED COMPONENTS Interpreter Development.Module ${FINLET_SABI_COMPONENT})
    set(FINLET_PYTHON_DIR ${CMAKE_CURRENT_SOURCE_DIR}/python)
    add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/_finlet.c
        COMMAND ${Python_EXECUTABLE} finlet_build.py --emit ${CMAKE_CURRENT_BINARY_DIR}/_finlet.c
        WORKING_DIRECTORY ${FINLET_PYTHON_DIR}
        DEPENDS python/finlet_build.py capi/finlet.h
        VERBATIM)
    Python_add_library(_finlet MODULE ${FINLET_SABI} WITH_SOABI ${CMAKE_CURRENT_BINARY_DIR}/_finlet.c)
endif()
if(TARGET _finlet AND SKBUILD)
    add_library(finlet_c_inside STATIC capi/finlet_c.cpp)
    target_include_directories(finlet_c_inside PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/capi)
    target_compile_definitions(finlet_c_inside PRIVATE FINLET_C_APP)
    target_link_libraries(finlet_c_inside PUBLIC finlet_app PRIVATE finlet_flags)
    set_target_properties(finlet finlet_window finlet_renderers finlet_app finlet_c_inside PROPERTIES
        POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
    target_link_libraries(_finlet PRIVATE finlet_c_inside)
    install(TARGETS _finlet LIBRARY DESTINATION . COMPONENT python)
elseif(TARGET _finlet)
    target_link_libraries(_finlet PRIVATE finlet_c)
    # (A generator expression, so that a multi-configuration build adds no folder of its own.)
    set_target_properties(_finlet finlet_c PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY $<1:${FINLET_PYTHON_DIR}/build>
        LIBRARY_OUTPUT_DIRECTORY $<1:${FINLET_PYTHON_DIR}/build>
        ARCHIVE_OUTPUT_DIRECTORY $<1:${FINLET_PYTHON_DIR}/build>
        BUILD_RPATH $ORIGIN)
    if(FINLET_TESTS)
        set(FINLET_PATH ${FINLET_PYTHON_DIR} ${FINLET_PYTHON_DIR}/build)
        cmake_path(CONVERT "${FINLET_PATH}" TO_NATIVE_PATH_LIST FINLET_PATH)
        string(REPLACE ";" "\\;" FINLET_PATH "${FINLET_PATH}")
        foreach(FINLET_PART widgets popups docks paint custom more form actions inspect)
            add_test(NAME finlet_python_${FINLET_PART}
                COMMAND ${Python_EXECUTABLE} ${FINLET_PYTHON_DIR}/tests/test_${FINLET_PART}.py)
            set_tests_properties(finlet_python_${FINLET_PART} PROPERTIES ENVIRONMENT
                "PYTHONPATH=${FINLET_PATH};PYTHONUTF8=1;PYTHONDONTWRITEBYTECODE=1")
        endforeach()
        # (Not for Snakehead, so not a test_.)
        add_test(NAME finlet_python_reload COMMAND ${Python_EXECUTABLE} ${FINLET_PYTHON_DIR}/tests/cpython_reload.py)
        set_tests_properties(finlet_python_reload PROPERTIES ENVIRONMENT
            "PYTHONPATH=${FINLET_PATH};PYTHONUTF8=1;PYTHONDONTWRITEBYTECODE=1")
    endif()
endif()
