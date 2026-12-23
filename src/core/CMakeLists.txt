add_library(backage_core STATIC
    Version.cpp
    Log.cpp
    Logging.cpp
    Paths.cpp
    CommandLine.cpp
    Terminal.cpp
)

add_library(Backage::Core ALIAS backage_core)

target_include_directories(backage_core PUBLIC
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/generated/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)

target_link_libraries(backage_core PUBLIC backage_thirdparty)

backage_apply_build_options(backage_core)
