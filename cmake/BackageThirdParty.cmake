# Support for manually supplied static third-party libraries.
#
# Usage from thirdparty/CMakeLists.txt:
#
#   backage_import_static_library(thirdparty_example
#       STATIC_LIBRARY "example/lib/example.lib"
#       DEBUG_STATIC_LIBRARY "example/lib/exampled.lib"
#       INCLUDE_DIRECTORIES "example/include"
#   )
#   target_link_libraries(backage_thirdparty INTERFACE thirdparty_example)
#
# Every helper invocation creates an IMPORTED STATIC library.  Shared and
# dynamic libraries are rejected by design.

add_library(backage_thirdparty INTERFACE)
add_library(Backage::ThirdParty ALIAS backage_thirdparty)

target_include_directories(backage_thirdparty INTERFACE
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)

function(_backage_absolute_path out_var path)
    if(NOT IS_ABSOLUTE "${path}")
        set(path "${CMAKE_CURRENT_LIST_DIR}/${path}")
    endif()
    cmake_path(NORMAL_PATH path)
    set(${out_var} "${path}" PARENT_SCOPE)
endfunction()

function(_backage_resolve_static_library out_var path)
    _backage_absolute_path(absolute "${path}")

    if(NOT EXISTS "${absolute}")
        message(FATAL_ERROR
            "Static library not found: ${absolute}\n"
            "Place the file under thirdparty/ or correct the path in "
            "thirdparty/CMakeLists.txt."
        )
    endif()

    if(absolute MATCHES "\\.(dll|so|dylib)$")
        message(FATAL_ERROR
            "Dynamic library rejected: ${absolute}\n"
            "Backage only links static libraries."
        )
    endif()

    set(${out_var} "${absolute}" PARENT_SCOPE)
endfunction()

function(backage_import_static_library target)
    if(TARGET ${target})
        message(FATAL_ERROR "A target named '${target}' already exists.")
    endif()

    cmake_parse_arguments(PARSE_ARGV 1 arg
        ""
        "STATIC_LIBRARY;DEBUG_STATIC_LIBRARY"
        "INCLUDE_DIRECTORIES;INTERFACE_LINK_LIBRARIES"
    )

    if(NOT arg_STATIC_LIBRARY)
        message(FATAL_ERROR
            "${target}: STATIC_LIBRARY is required."
        )
    endif()

    _backage_resolve_static_library(_release_library "${arg_STATIC_LIBRARY}")

    add_library(${target} STATIC IMPORTED)
    set_target_properties(${target} PROPERTIES
        IMPORTED_GLOBAL TRUE
        IMPORTED_LOCATION "${_release_library}"
    )

    if(arg_DEBUG_STATIC_LIBRARY)
        _backage_resolve_static_library(_debug_library "${arg_DEBUG_STATIC_LIBRARY}")

        set_target_properties(${target} PROPERTIES
            IMPORTED_CONFIGURATIONS "DEBUG;RELEASE"
            IMPORTED_LOCATION_DEBUG "${_debug_library}"
            IMPORTED_LOCATION_RELEASE "${_release_library}"
            MAP_IMPORTED_CONFIG_RELWITHDEBINFO "RELEASE"
            MAP_IMPORTED_CONFIG_MINSIZEREL "RELEASE"
        )
    endif()

    if(arg_INCLUDE_DIRECTORIES)
        set(_include_dirs "")
        foreach(_include_dir IN LISTS arg_INCLUDE_DIRECTORIES)
            _backage_absolute_path(_absolute_include "${_include_dir}")
            if(NOT IS_DIRECTORY "${_absolute_include}")
                message(FATAL_ERROR
                    "${target}: include directory not found: "
                    "${_absolute_include}"
                )
            endif()
            list(APPEND _include_dirs "${_absolute_include}")
        endforeach()
        set_target_properties(${target} PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES "${_include_dirs}"
        )
    endif()

    if(arg_INTERFACE_LINK_LIBRARIES)
        set_target_properties(${target} PROPERTIES
            INTERFACE_LINK_LIBRARIES "${arg_INTERFACE_LINK_LIBRARIES}"
        )
    endif()
endfunction()
