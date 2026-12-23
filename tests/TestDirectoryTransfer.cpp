#include "backage/transfer/DirectoryTransfer.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <string>

namespace {

int Fail(const std::string& message) {
    std::cerr << message << '\n';
    return 1;
}

}  // namespace

int main() {
    using namespace backage;
    std::error_code error;
    const auto root =
        std::filesystem::temp_directory_path() / "BackageDirectoryTest";
    std::filesystem::remove_all(root, error);
    std::filesystem::create_directories(root / "source" / "nested" / "empty",
                                        error);

    {
        std::ofstream a(root / "source" / "a.txt", std::ios::binary);
        a << "directory transfer a";
        std::ofstream unicode(
            root / "source" / std::filesystem::path(std::u8string(u8"中文.txt")),
            std::ios::binary);
        unicode << "unicode file name";
        std::ofstream b(root / "source" / "nested" / "b.bin",
                        std::ios::binary);
        b << std::string(150000, 'x');
    }

    auto manifest = transfer::BuildDirectoryManifest(root / "source");
    if (!manifest) {
        return Fail("manifest failed: " + manifest.error());
    }
    if (manifest->file_count != 3 || manifest->directory_count != 2) {
        return Fail("manifest counts mismatch");
    }
    if (manifest->entries.empty() ||
        manifest->entries.front().relative_path.empty()) {
        return Fail("manifest entries missing");
    }

    transfer::Identity identity;
    identity.node_id = "directory-test";
    identity.name = "Directory Test";
    identity.ip = "127.0.0.1";
    identity.platform = "Test";

    auto completion =
        std::make_shared<std::promise<std::filesystem::path>>();
    auto completed = completion->get_future();
    transfer::DirectoryTransferServer server;
    auto started = server.Start(
        39104, identity,
        [&](const transfer::IncomingDirectory& incoming) {
            transfer::DirectoryReceiveDecision decision;
            decision.accepted = true;
            decision.destination = root / "incoming";
            std::cout << "offer: " << incoming.name << " files="
                      << incoming.file_count << " dirs="
                      << incoming.directory_count << '\n';
            return decision;
        },
        [completion](const transfer::IncomingDirectory&,
                     const std::filesystem::path& path, std::string error) {
            if (!error.empty()) {
                std::cerr << "directory completion error: " << error << '\n';
            }
            completion->set_value(path);
        });
    if (!started) {
        return Fail("server start failed: " + started.error());
    }

    auto sent = transfer::DirectoryTransferClient::SendDirectory(
        "127.0.0.1", 39104, identity, root / "source", {});
    if (!sent) {
        server.Stop();
        return Fail("directory send failed: " + sent.error());
    }
    if (completed.wait_for(std::chrono::seconds(10)) !=
        std::future_status::ready) {
        server.Stop();
        return Fail("directory completion timeout");
    }
    const auto path = completed.get();
    server.Stop();

    if (!std::filesystem::exists(path / "a.txt") ||
        !std::filesystem::exists(
            path / std::filesystem::path(std::u8string(u8"中文.txt"))) ||
        !std::filesystem::exists(path / "nested" / "b.bin") ||
        !std::filesystem::is_directory(path / "nested" / "empty")) {
        return Fail("received directory is incomplete");
    }
    if (std::filesystem::file_size(path / "nested" / "b.bin") != 150000) {
        return Fail("received file size mismatch");
    }
    if (std::filesystem::exists(path.string() + ".part")) {
        return Fail("staging directory was left behind");
    }

    auto report = transfer::WriteDirectoryHashReport(root / "source");
    if (!report) {
        return Fail("directory hash report failed: " + report.error());
    }
    if (!std::filesystem::exists(report->hash_file) ||
        !std::filesystem::exists(report->state_file)) {
        return Fail("directory hash report files missing");
    }
    std::ifstream hash_stream(report->hash_file, std::ios::binary);
    const std::string tree_text{
        std::istreambuf_iterator<char>(hash_stream),
        std::istreambuf_iterator<char>()};
    if (tree_text.find("source/") == std::string::npos ||
        tree_text.find("a.txt-") == std::string::npos ||
        tree_text.find("nested/") == std::string::npos ||
        tree_text.find("empty/") == std::string::npos) {
        return Fail("directory hash tree content mismatch");
    }
    auto tree_info = transfer::FileTransferClient::ComputeFileInfo(
        report->hash_file);
    if (!tree_info || tree_info->hash != report->hash) {
        return Fail("directory hash file hash mismatch");
    }
    std::ifstream state_stream(report->state_file, std::ios::binary);
    const std::string state_text{
        std::istreambuf_iterator<char>(state_stream),
        std::istreambuf_iterator<char>()};
    if (state_text.find("completed_at:") == std::string::npos ||
        state_text.find(report->hash) == std::string::npos) {
        return Fail("directory state content mismatch");
    }

    std::filesystem::remove_all(root, error);
    std::cout << "directory transfer tests passed\n";
    return 0;
}
