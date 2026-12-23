#pragma once

#include <asio.hpp>

#include <memory>
#include <utility>
#include <vector>

namespace backage::net::detail {

struct TcpClientImpl {
    TcpClientImpl() : io(std::make_shared<asio::io_context>()), socket(*io) {}

    TcpClientImpl(std::shared_ptr<asio::io_context> context,
                  asio::ip::tcp::socket accepted)
        : io(std::move(context)), socket(std::move(accepted)) {
        AcquireBuffer();
    }

    void AcquireBuffer() {
        if (receive_buffer.empty()) {
            receive_buffer.resize(kConnectionBufferSize);
        }
    }

    void ReleaseBuffer() {
        receive_buffer.clear();
        receive_buffer.shrink_to_fit();
    }

    std::shared_ptr<asio::io_context> io;
    asio::ip::tcp::socket socket;
    std::vector<std::byte> receive_buffer;
};

}  // namespace backage::net::detail
