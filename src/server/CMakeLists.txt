add_library(backage_server STATIC
    Server.cpp
)

add_library(Backage::Server ALIAS backage_server)

target_link_libraries(backage_server PUBLIC backage_core backage_protocol)
target_link_libraries(backage_server PRIVATE backage_net Backage::Asio)

backage_apply_build_options(backage_server)
