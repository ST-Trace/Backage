#include "backage/transfer/FileTransfer.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

int main() {
    using namespace backage;

    std::error_code error;
    const auto root =
        std::filesystem::temp_directory_path() / "BackageTransferTest";
    std::filesystem::remove_all(root, error);
    std::filesystem::create_directories(root / "incoming", error);

    const auto source = root / "source.bin";
    {
        std::ofstream output(source, std::ios::binary);
        if (!output) {
            std::cerr << "cannot create source file\n";
            return 1;
        }
        for (int i = 0; i < 20000; ++i) {
            output.put(static_cast<char>(i % 251));
        }
    }

    transfer::Identity identity;
    identity.node_id = "test-node";
    identity.name = "TestUser";
    identity.ip = "127.0.0.1";
    identity.platform = "test";

    auto completion =
        std::make_shared<std::promise<transfer::IncomingFile>>();
    auto completed = completion->get_future();

    transfer::FileTransferServer server;
    auto started = server.Start(
        39102, identity,
        [&](const transfer::IncomingFile&) {
            transfer::ReceiveDecision decision;
            decision.accepted = true;
            decision.destination = root / "incoming";
            return decision;
        },
        [completion](const transfer::IncomingFile&,
                     const std::filesystem::path&, std::string,
                     std::string) { completion->set_value(transfer::IncomingFile{}); });
    if (!started) {
        std::cerr << "server start failed: " << started.error() << '\n';
        return 1;
    }

    auto sent = transfer::FileTransferClient::SendFile(
        "127.0.0.1", 39102, identity, source, {});
    if (!sent) {
        std::cerr << "send failed: " << sent.error() << '\n';
        server.Stop();
        return 1;
    }

    if (completed.wait_for(std::chrono::seconds(10)) !=
        std::future_status::ready) {
        std::cerr << "receive completion timeout\n";
        server.Stop();
        return 1;
    }
    (void)completed.get();

    const auto received = root / "incoming" / "source.bin";
    if (!std::filesystem::exists(received) ||
        !std::filesystem::exists(received.string() + ".info")) {
        std::cerr << "received file or sidecar missing\n";
        server.Stop();
        return 1;
    }

    std::ifstream a(source, std::ios::binary);
    std::ifstream b(received, std::ios::binary);
    const std::vector<char> adata((std::istreambuf_iterator<char>(a)),
                                  std::istreambuf_iterator<char>());
    const std::vector<char> bdata((std::istreambuf_iterator<char>(b)),
                                  std::istreambuf_iterator<char>());
    if (adata != bdata) {
        std::cerr << "received content mismatch\n";
        server.Stop();
        return 1;
    }

    server.Stop();

    // The same receiver port must also accept IPv6.
    std::filesystem::create_directories(root / "incoming6", error);
    auto completion6 =
        std::make_shared<std::promise<transfer::IncomingFile>>();
    auto completed6 = completion6->get_future();
    transfer::FileTransferServer server6;
    auto started6 = server6.Start(
        39103, identity,
        [&](const transfer::IncomingFile&) {
            transfer::ReceiveDecision decision;
            decision.accepted = true;
            decision.destination = root / "incoming6";
            return decision;
        },
        [completion6](const transfer::IncomingFile&,
                      const std::filesystem::path&, std::string,
                      std::string) { completion6->set_value({}); });
    if (!started6) {
        std::cerr << "IPv6 server start failed: " << started6.error() << '\n';
        return 1;
    }

    auto sent6 = transfer::FileTransferClient::SendFile(
        "::1", 39103, identity, source, {});
    if (!sent6) {
        std::cerr << "IPv6 send failed: " << sent6.error() << '\n';
        server6.Stop();
        return 1;
    }
    if (completed6.wait_for(std::chrono::seconds(10)) !=
        std::future_status::ready) {
        std::cerr << "IPv6 receive completion timeout\n";
        server6.Stop();
        return 1;
    }
    (void)completed6.get();
    if (!std::filesystem::exists(root / "incoming6" / "source.bin")) {
        std::cerr << "IPv6 received file missing\n";
        server6.Stop();
        return 1;
    }
    server6.Stop();

    const auto local_file = root / "local.txt";
    {
        std::ofstream local(local_file, std::ios::binary);
        local << "local info test";
    }
    auto local_info =
        transfer::FileTransferClient::WriteLocalInfo(local_file);
    if (!local_info) {
        std::cerr << "local info failed: " << local_info.error() << '\n';
        return 1;
    }
    std::ifstream local_info_file(local_file.string() + ".info",
                                  std::ios::binary);
    const std::string local_info_text{
        std::istreambuf_iterator<char>(local_info_file),
        std::istreambuf_iterator<char>()};
    if (local_info_text.find("\"source\": \"local\"") ==
            std::string::npos ||
        local_info_text.find("\"algorithm\": \"blake3\"") ==
            std::string::npos ||
        local_info_text.find("\"name\": \"local.txt\"") ==
            std::string::npos) {
        std::cerr << "local .info content mismatch\n";
        return 1;
    }

    std::filesystem::remove_all(root, error);
    std::cout << "file transfer tests passed\n";
    return 0;
}
