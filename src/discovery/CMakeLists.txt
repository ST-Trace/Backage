add_library(backage_discovery STATIC
    DiscoveryPacket.cpp
    HandshakeClient.cpp
    LocalDiscovery.cpp
)

add_library(Backage::Discovery ALIAS backage_discovery)

target_include_directories(backage_discovery PUBLIC
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/generated/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)

target_link_libraries(backage_discovery PRIVATE
    backage_core
    Backage::Asio
    Backage::Glaze
)

backage_apply_build_options(backage_discovery)
