# Enforce C++26 for every Backage target.
#
# CMake 4.5 exposes cxx_std_26 for MSVC but does not provide a C++26 flag
# mapping.  It also propagates CMAKE_CXX_STANDARD=26 into try_compile probes
# (used by find_package(Threads), for example), which then fail to generate.
#
# To keep try_compile working and still compile with C++26 semantics, use the
# C++23 standard slot and override its flag:
#   MSVC 19.50+ : /std:c++latest
#   GCC/Clang   : -std=c++26
#
# The resulting translation units are compiled in C++26 mode.  Once CMake maps
# CXX_STANDARD 26 natively, this compatibility layer can be removed.

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Modules are not used yet.  Keep scanning off for maximum cross-platform
# compatibility and faster builds.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if(MSVC AND NOT DEFINED CMAKE_CXX23_STANDARD_COMPILE_OPTION_OVERRIDE)
    if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS "19.50")
        message(FATAL_ERROR
            "Backage requires C++26. MSVC 19.50 or newer is required, but "
            "MSVC ${CMAKE_CXX_COMPILER_VERSION} was found."
        )
    endif()

    set(CMAKE_CXX23_STANDARD_COMPILE_OPTION "-std:c++latest")
    set(CMAKE_CXX23_EXTENSION_COMPILE_OPTION "-std:c++latest")
    set(CMAKE_CXX23_STANDARD_COMPILE_OPTION_OVERRIDE ON)
    message(STATUS "C++26: using MSVC /std:c++latest (preview mode)")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    include(CheckCXXCompilerFlag)
    check_cxx_compiler_flag("-std=c++26" BACKAGE_COMPILER_HAS_CXX26_FLAG)
    if(NOT BACKAGE_COMPILER_HAS_CXX26_FLAG)
        message(FATAL_ERROR
            "The selected ${CMAKE_CXX_COMPILER_ID} compiler does not accept "
            "-std=c++26. Use a compiler with C++26 support."
        )
    endif()

    set(CMAKE_CXX23_STANDARD_COMPILE_OPTION "-std=c++26")
    set(CMAKE_CXX23_EXTENSION_COMPILE_OPTION "-std=gnu++26")
    message(STATUS "C++26: using ${CMAKE_CXX_COMPILER_ID} -std=c++26")
endif()
