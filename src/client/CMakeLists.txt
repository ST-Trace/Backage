add_library(backage_client_core STATIC
    Client.cpp
    AppSettings.cpp
    ManualPeerStore.cpp
    Paths.cpp
    SettingsSchema.cpp
    SettingsStore.cpp
    TransferTaskStore.cpp
)

add_library(Backage::ClientCore ALIAS backage_client_core)

target_link_libraries(backage_client_core PUBLIC
    backage_core
    backage_protocol
    backage_net
    backage_discovery
)
target_link_libraries(backage_client_core PRIVATE Backage::SQLite3)

set_target_properties(backage_client_core PROPERTIES
    OUTPUT_NAME BackageClientCore
)

backage_apply_build_options(backage_client_core)
