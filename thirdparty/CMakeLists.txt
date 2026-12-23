# Third-party dependencies
# =========================
#
# The SDK sources are placed in this directory manually.  This file only wires
# the libraries that are self-contained; it never downloads or vendors code.
#
# Header-only libraries are exposed as INTERFACE targets.  Compiled libraries
# are always static, because the project sets BUILD_SHARED_LIBS=OFF before this
# directory is processed and the type of every compiled target is checked
# below.
#
# Build every enabled compiled third-party library with:
#   cmake --build --preset vs2026-release --target backage_thirdparty_all
#
# Quill is the C++ logging library used by the project.  WebView is left
# unwired until the GUI decision is made (see README.md).

add_custom_target(backage_thirdparty_all
    COMMENT "Building all enabled third-party static libraries"
)

option(BACKAGE_WITH_ASIO "Expose the bundled standalone Asio headers" ON)
option(BACKAGE_WITH_GLAZE "Expose the bundled glaze headers" ON)
option(BACKAGE_WITH_FTXUI "Build the bundled FTXUI static libraries" ON)
option(BACKAGE_WITH_WAMR "Build the bundled WAMR static library" ON)
option(BACKAGE_WITH_QUILL "Expose the bundled C++ Quill logging headers" ON)
option(BACKAGE_WITH_SQLITE3 "Build the bundled SQLite static library" ON)
option(BACKAGE_WITH_BLAKE3 "Build the bundled BLAKE3 C static library" ON)
option(BACKAGE_WITH_DOCTEST "Expose doctest for unit tests" ON)

# ---------------------------------------------------------------------------
# doctest (test-only header/static main)
# ---------------------------------------------------------------------------
if(BACKAGE_WITH_DOCTEST)
    set(DOCTEST_WITH_TESTS OFF CACHE BOOL "doctest self-tests" FORCE)
    set(DOCTEST_WITH_MAIN_IN_STATIC_LIB ON CACHE BOOL "doctest main library" FORCE)
    set(DOCTEST_NO_INSTALL ON CACHE BOOL "doctest install rules" FORCE)

    add_subdirectory(
        "${CMAKE_CURRENT_SOURCE_DIR}/doctest"
        "${CMAKE_CURRENT_BINARY_DIR}/doctest"
        EXCLUDE_FROM_ALL
    )

    add_library(backage_doctest INTERFACE)
    add_library(Backage::Doctest ALIAS backage_doctest)
    target_link_libraries(backage_doctest INTERFACE doctest::doctest_with_main)

    message(STATUS "Thirdparty: doctest enabled")
endif()

# ---------------------------------------------------------------------------
# SQLite 3 (compiled static library)
# ---------------------------------------------------------------------------
if(BACKAGE_WITH_SQLITE3)
    add_library(backage_sqlite3 STATIC
        "${CMAKE_CURRENT_SOURCE_DIR}/sqlite/sqlite3.c"
    )
    add_library(Backage::SQLite3 ALIAS backage_sqlite3)

    target_include_directories(backage_sqlite3 PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/sqlite>"
    )
    target_compile_definitions(backage_sqlite3 PRIVATE
        SQLITE_THREADSAFE=1
    )
    set_target_properties(backage_sqlite3 PROPERTIES
        OUTPUT_NAME sqlite3
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
    )

    add_dependencies(backage_thirdparty_all backage_sqlite3)
    message(STATUS "Thirdparty: SQLite3 static library enabled")
endif()

# ---------------------------------------------------------------------------
# BLAKE3 (compiled C static library, portable C only)
# ---------------------------------------------------------------------------
if(BACKAGE_WITH_BLAKE3)
    # Compile the C sources directly and disable all SIMD/assembly paths. This
    # keeps the build portable and avoids MASM/YASM requirements on Windows.
    add_library(backage_blake3 STATIC
        "${CMAKE_CURRENT_SOURCE_DIR}/BLAKE3/c/blake3.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/BLAKE3/c/blake3_dispatch.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/BLAKE3/c/blake3_portable.c"
    )
    add_library(Backage::BLAKE3 ALIAS backage_blake3)

    target_include_directories(backage_blake3 SYSTEM PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/BLAKE3/c>"
    )
    target_compile_definitions(backage_blake3 PRIVATE
        BLAKE3_USE_NEON=0
        BLAKE3_NO_SSE2
        BLAKE3_NO_SSE41
        BLAKE3_NO_AVX2
        BLAKE3_NO_AVX512
    )
    set_target_properties(backage_blake3 PROPERTIES
        OUTPUT_NAME blake3
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF
    )

    add_dependencies(backage_thirdparty_all backage_blake3)
    message(STATUS "Thirdparty: BLAKE3 portable C static library enabled")
endif()

# ---------------------------------------------------------------------------
# Header-only: Asio (standalone)
# ---------------------------------------------------------------------------
if(BACKAGE_WITH_ASIO)
    find_package(Threads REQUIRED)

    add_library(backage_asio INTERFACE)
    add_library(Backage::Asio ALIAS backage_asio)

    target_compile_definitions(backage_asio INTERFACE ASIO_STANDALONE)
    target_include_directories(backage_asio SYSTEM INTERFACE
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/asio/include>"
    )
    target_link_libraries(backage_asio INTERFACE Threads::Threads)
    target_link_libraries(backage_thirdparty INTERFACE backage_asio)

    message(STATUS "Thirdparty: Asio headers enabled")
endif()

# ---------------------------------------------------------------------------
# Header-only: glaze
# ---------------------------------------------------------------------------
if(BACKAGE_WITH_GLAZE)
    add_library(backage_glaze INTERFACE)
    add_library(Backage::Glaze ALIAS backage_glaze)

    target_compile_features(backage_glaze INTERFACE cxx_std_23)
    target_include_directories(backage_glaze SYSTEM INTERFACE
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/glaze/include>"
    )
    target_link_libraries(backage_thirdparty INTERFACE backage_glaze)

    message(STATUS "Thirdparty: glaze headers enabled")
endif()

# ---------------------------------------------------------------------------
# Quill C++ logging (header-only)
# ---------------------------------------------------------------------------
if(BACKAGE_WITH_QUILL)
    set(QUILL_BUILD_BENCHMARKS OFF CACHE BOOL "Quill benchmarks" FORCE)
    set(QUILL_BUILD_EXAMPLES OFF CACHE BOOL "Quill examples" FORCE)
    set(QUILL_BUILD_EXAMPLE_PROMETHEUS OFF CACHE BOOL "Quill Prometheus example" FORCE)
    set(QUILL_BUILD_FUZZING OFF CACHE BOOL "Quill fuzzing" FORCE)
    set(QUILL_BUILD_MODULE OFF CACHE BOOL "Quill C++ module" FORCE)
    set(QUILL_BUILD_TESTS OFF CACHE BOOL "Quill tests" FORCE)
    set(QUILL_ENABLE_INSTALL OFF CACHE BOOL "Quill install rules" FORCE)

    add_subdirectory(
        "${CMAKE_CURRENT_SOURCE_DIR}/quill"
        "${CMAKE_CURRENT_BINARY_DIR}/quill"
        EXCLUDE_FROM_ALL
    )

    add_library(backage_quill INTERFACE)
    add_library(Backage::Quill ALIAS backage_quill)
    target_link_libraries(backage_quill INTERFACE quill::quill)
    get_target_property(BACKAGE_QUILL_INCLUDE_DIRS quill
        INTERFACE_INCLUDE_DIRECTORIES)
    if(BACKAGE_QUILL_INCLUDE_DIRS)
        set_target_properties(quill PROPERTIES
            INTERFACE_SYSTEM_INCLUDE_DIRECTORIES
            "${BACKAGE_QUILL_INCLUDE_DIRS}"
        )
    endif()
    target_link_libraries(backage_thirdparty INTERFACE backage_quill)

    message(STATUS "Thirdparty: Quill C++ logging headers enabled")
endif()

# ---------------------------------------------------------------------------
# FTXUI (compiled static libraries)
# ---------------------------------------------------------------------------
if(BACKAGE_WITH_FTXUI)
    set(FTXUI_BUILD_DOCS OFF CACHE BOOL "FTXUI documentation" FORCE)
    set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "FTXUI examples" FORCE)
    set(FTXUI_BUILD_MODULES OFF CACHE BOOL "FTXUI modules" FORCE)
    set(FTXUI_BUILD_TESTS OFF CACHE BOOL "FTXUI tests" FORCE)
    set(FTXUI_BUILD_TESTS_FUZZER OFF CACHE BOOL "FTXUI fuzzing" FORCE)
    set(FTXUI_CLANG_TIDY OFF CACHE BOOL "FTXUI clang-tidy" FORCE)
    set(FTXUI_DEV_WARNINGS OFF CACHE BOOL "FTXUI developer warnings" FORCE)
    set(FTXUI_ENABLE_CCACHE OFF CACHE BOOL "FTXUI ccache" FORCE)
    set(FTXUI_ENABLE_COVERAGE OFF CACHE BOOL "FTXUI coverage" FORCE)
    set(FTXUI_ENABLE_INSTALL OFF CACHE BOOL "FTXUI install rules" FORCE)

    add_subdirectory(
        "${CMAKE_CURRENT_SOURCE_DIR}/FTXUI"
        "${CMAKE_CURRENT_BINARY_DIR}/FTXUI"
        EXCLUDE_FROM_ALL
    )

    add_library(backage_ftxui INTERFACE)
    add_library(Backage::FTXUI ALIAS backage_ftxui)
    target_link_libraries(backage_ftxui INTERFACE ftxui::ftxui)

    add_dependencies(backage_thirdparty_all screen dom component)
    message(STATUS "Thirdparty: FTXUI static libraries enabled")
endif()

# ---------------------------------------------------------------------------
# WebAssembly Micro Runtime (compiled static library)
# ---------------------------------------------------------------------------
if(BACKAGE_WITH_WAMR)
    # Interpreter only.  AOT would pull zycore via FetchContent/git, adding a
    # network and toolchain dependency to a build that must stay reproducible
    # and cross-platform.  JIT and threading stay disabled as well.
    set(WAMR_BUILD_INTERP 1)
    set(WAMR_BUILD_FAST_INTERP 1)
    set(WAMR_BUILD_AOT 0)
    set(WAMR_BUILD_JIT 0)
    set(WAMR_BUILD_FAST_JIT 0)
    set(WAMR_BUILD_LIB_PTHREAD 0)
    set(WAMR_BUILD_LIB_WASI_THREADS 0)

    add_subdirectory(
        "${CMAKE_CURRENT_SOURCE_DIR}/wasm-micro-runtime"
        "${CMAKE_CURRENT_BINARY_DIR}/wasm-micro-runtime"
        EXCLUDE_FROM_ALL
    )

    # WAMR's C sources use C11 _Alignof.  WAMR requests C99 in its own
    # CMakeLists, which MSVC does not support well for this header.
    if(MSVC)
        set_target_properties(vmlib PROPERTIES
            C_STANDARD 11
            C_STANDARD_REQUIRED ON
        )

        # WAMR unconditionally exports Unix link flags.  MSVC turns them into
        # unrecognized /lm and /ldl linker options, so remove them here.
        get_target_property(_wamr_link_libraries vmlib INTERFACE_LINK_LIBRARIES)
        if(_wamr_link_libraries)
            list(REMOVE_ITEM _wamr_link_libraries "-lm" "-ldl")
            set_target_properties(vmlib PROPERTIES
                INTERFACE_LINK_LIBRARIES "${_wamr_link_libraries}"
            )
        endif()
    endif()

    add_library(backage_wamr INTERFACE)
    add_library(Backage::WAMR ALIAS backage_wamr)
    target_link_libraries(backage_wamr INTERFACE vmlib)

    add_dependencies(backage_thirdparty_all vmlib)
    message(STATUS "Thirdparty: WAMR static library enabled")
endif()

# ---------------------------------------------------------------------------
# Static type guard
# ---------------------------------------------------------------------------
function(_backage_assert_static_target target)
    if(NOT TARGET ${target})
        return()
    endif()

    get_target_property(_type ${target} TYPE)
    if(NOT _type STREQUAL "STATIC_LIBRARY")
        message(FATAL_ERROR
            "Third-party target '${target}' must be STATIC, but is '${_type}'."
        )
    endif()
endfunction()

if(BACKAGE_WITH_FTXUI)
    _backage_assert_static_target(screen)
    _backage_assert_static_target(dom)
    _backage_assert_static_target(component)
endif()

if(BACKAGE_WITH_WAMR)
    _backage_assert_static_target(vmlib)
endif()

if(BACKAGE_WITH_SQLITE3)
    _backage_assert_static_target(backage_sqlite3)
endif()

if(BACKAGE_WITH_BLAKE3)
    _backage_assert_static_target(backage_blake3)
endif()

if(BACKAGE_WITH_FTXUI)
    message(STATUS "Thirdparty: run 'backage_thirdparty_all' to build FTXUI")
endif()
if(BACKAGE_WITH_WAMR)
    message(STATUS "Thirdparty: run 'backage_thirdparty_all' to build WAMR")
endif()
