add_executable(BackageClientCli
    Main.cpp
    ClientCliApplication.cpp
)

target_link_libraries(BackageClientCli PRIVATE Backage::ClientCore)
backage_apply_build_options(BackageClientCli)
