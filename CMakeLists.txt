cmake_minimum_required(VERSION 4.5)

project(Backage
    VERSION 0.1.0
    DESCRIPTION "Backage server and client applications"
    LANGUAGES C CXX
)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

include(BackageCXX26)
include(BackageCompilerOptions)
include(BackageThirdParty)

# Every library in this project is static.  Setting this before third-party
# subdirectories are added also makes source-based dependencies default to
# static libraries.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build all libraries as static libraries" FORCE)

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/$<CONFIG>")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")

# The dedicated server is Linux-only.  It will use OpenSSL and is intentionally
# not built on Windows, where the native toolchain setup is not supported.
if(WIN32)
    set(BACKAGE_BUILD_SERVER OFF CACHE BOOL
        "Build the Linux-only BackageSever executable" FORCE)
    message(STATUS "BackageSever is disabled on Windows (Linux-only server)")
else()
    option(BACKAGE_BUILD_SERVER "Build the BackageSever executable" ON)
endif()
option(BACKAGE_BUILD_CLIENT_CLI "Build the BackageClientCli executable" ON)
option(BACKAGE_BUILD_CLIENT_TUI "Build the BackageClientTui executable" ON)
option(BACKAGE_BUILD_CLIENT_GUI "Build the BackageClientGui executable" ON)

include(GNUInstallDirs)
include(CTest)

# Generate the public version header from the single project version above.
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated/include/backage")
configure_file(
    "${PROJECT_SOURCE_DIR}/cmake/Version.hpp.in"
    "${CMAKE_BINARY_DIR}/generated/include/backage/Version.hpp"
    @ONLY
)

# Imported static libraries are declared in this directory.  The directory is
# intentionally empty of dependencies: place third-party SDKs here manually.
add_subdirectory(thirdparty)
add_subdirectory(src)
add_subdirectory(apps)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

# Guard the central requirement: no shared project libraries, ever.
set(_backage_libraries
    backage_core
    backage_protocol
    backage_net
    backage_discovery
    backage_transfer
    backage_client_core
)
if(BACKAGE_BUILD_SERVER AND NOT WIN32)
    list(APPEND _backage_libraries backage_server)
endif()

foreach(_backage_library IN LISTS _backage_libraries)
    get_target_property(_backage_library_type ${_backage_library} TYPE)
    if(NOT _backage_library_type STREQUAL "STATIC_LIBRARY")
        message(FATAL_ERROR
            "${_backage_library} must be a STATIC library, but is "
            "${_backage_library_type}."
        )
    endif()
endforeach()

install(TARGETS ${_backage_libraries}
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
)

if(TARGET BackageSever)
    install(TARGETS BackageSever RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()
if(TARGET BackageClientCli)
    install(TARGETS BackageClientCli RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()
if(TARGET BackageClientTui)
    install(TARGETS BackageClientTui RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()
if(TARGET BackageClientGui)
    install(TARGETS BackageClientGui RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()

install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(FILES "${CMAKE_BINARY_DIR}/generated/include/backage/Version.hpp"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/backage"
)

message(STATUS "")
message(STATUS "Backage ${PROJECT_VERSION}")
message(STATUS "  C++ standard     : C++26 (required, extensions disabled)")
message(STATUS "  Shared libraries : disabled (BUILD_SHARED_LIBS=OFF)")
message(STATUS "  Static CRT       : MSVC /MT, MinGW -static")
message(STATUS "  Server           : ${BACKAGE_BUILD_SERVER}")
message(STATUS "  Client CLI       : ${BACKAGE_BUILD_CLIENT_CLI}")
message(STATUS "  Client TUI       : ${BACKAGE_BUILD_CLIENT_TUI}")
message(STATUS "  Client GUI       : ${BACKAGE_BUILD_CLIENT_GUI}")
message(STATUS "  Tests            : ${BUILD_TESTING}")
message(STATUS "  Output           : ${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
message(STATUS "")
