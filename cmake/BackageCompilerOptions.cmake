add_library(backage_build_options INTERFACE)
add_library(Backage::BuildOptions ALIAS backage_build_options)

# C++26 comes from the global CMAKE_CXX_STANDARD setting in
# BackageCXX26.cmake.  Do not use target_compile_features(cxx_std_26) here:
# CMake 4.5 does not expose that meta-feature for MSVC yet, even though the
# compiler accepts /std:c++latest.

# All MSVC targets use the static C runtime (/MT and /MTd).
set(CMAKE_MSVC_RUNTIME_LIBRARY
    "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    CACHE STRING "Use the static MSVC runtime" FORCE
)

if(MSVC)
    target_compile_options(backage_build_options INTERFACE
        /W4
        /permissive-
        /utf-8
        /Zc:__cplusplus
        /EHsc
    )

    # Debug is deliberately unoptimized and fully checked.
    target_compile_options(backage_build_options INTERFACE
        $<$<CONFIG:Debug>:/Od>
        $<$<CONFIG:Debug>:/RTC1>
        $<$<CONFIG:Debug>:/sdl>
        $<$<CONFIG:Debug>:/Zi>
        $<$<CONFIG:Debug>:/WX>
    )

    # Release favors speed while also enabling the linker/compiler features that
    # remove dead code and duplicate data.
    target_compile_options(backage_build_options INTERFACE
        $<$<CONFIG:Release>:/O2>
        $<$<CONFIG:Release>:/Ob2>
        $<$<CONFIG:Release>:/Oi>
        $<$<CONFIG:Release>:/Ot>
        $<$<CONFIG:Release>:/Oy>
        $<$<CONFIG:Release>:/GF>
        $<$<CONFIG:Release>:/Gy>
        $<$<CONFIG:Release>:/Gw>
        $<$<CONFIG:Release>:/GL>
    )
    target_link_options(backage_build_options INTERFACE
        $<$<CONFIG:Release>:/LTCG>
        $<$<CONFIG:Release>:/OPT:REF>
        $<$<CONFIG:Release>:/OPT:ICF>
        $<$<CONFIG:Release>:/INCREMENTAL:NO>
    )
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(backage_build_options INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wshadow
    )

    target_compile_options(backage_build_options INTERFACE
        $<$<CONFIG:Debug>:-O0>
        $<$<CONFIG:Debug>:-g3>
        $<$<CONFIG:Debug>:-Werror>
        $<$<CONFIG:Release>:-O3>
        $<$<CONFIG:Release>:-DNDEBUG>
        $<$<CONFIG:Release>:-ffunction-sections>
        $<$<CONFIG:Release>:-fdata-sections>
    )
    target_link_options(backage_build_options INTERFACE
        $<$<CONFIG:Release>:-Wl,--gc-sections>
    )
endif()

# MinGW: statically link the GCC runtime and all Windows system libraries.
if(MINGW)
    target_link_options(backage_build_options INTERFACE
        -static
        -static-libgcc
        -static-libstdc++
    )
endif()

target_compile_definitions(backage_build_options INTERFACE
    $<$<PLATFORM_ID:Windows>:_WIN32_WINNT=0x0601>
    $<$<PLATFORM_ID:Windows>:WINVER=0x0601>
    $<$<PLATFORM_ID:Windows>:NOMINMAX>
    $<$<PLATFORM_ID:Windows>:WIN32_LEAN_AND_MEAN>
)

function(backage_apply_build_options target)
    target_link_libraries(${target} PRIVATE backage_build_options)
endfunction()
