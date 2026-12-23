if(BACKAGE_BUILD_SERVER)
    add_subdirectory(server)
endif()

if(BACKAGE_BUILD_CLIENT_CLI)
    add_subdirectory(client_cli)
endif()

if(BACKAGE_BUILD_CLIENT_TUI)
    add_subdirectory(client_tui)
endif()

if(BACKAGE_BUILD_CLIENT_GUI)
    add_subdirectory(client_gui)
endif()
