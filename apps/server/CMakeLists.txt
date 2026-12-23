add_executable(BackageSever
    Main.cpp
    ServerApplication.cpp
)

target_link_libraries(BackageSever PRIVATE backage_server)
backage_apply_build_options(BackageSever)
