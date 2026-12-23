set(BACKAGE_NET_SOURCES
    AsyncTcpClient.cpp
    AsyncTcpListener.cpp
    TcpClient.cpp
    TcpListener.cpp
    UdpSocket.cpp
    Address.cpp
)

if(WIN32)
    list(APPEND BACKAGE_NET_SOURCES AddressWindows.cpp)
else()
    list(APPEND BACKAGE_NET_SOURCES AddressPosix.cpp)
endif()

add_library(backage_net STATIC ${BACKAGE_NET_SOURCES})

add_library(Backage::Net ALIAS backage_net)

target_include_directories(backage_net PUBLIC
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/generated/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)

target_link_libraries(backage_net PUBLIC Backage::Asio)

if(WIN32)
    target_link_libraries(backage_net PRIVATE iphlpapi ws2_32)
endif()

backage_apply_build_options(backage_net)
