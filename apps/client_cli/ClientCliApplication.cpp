#include "ClientCliApplication.hpp"

#include <format>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "backage/Log.hpp"
#include "backage/Logging.hpp"
#include "backage/client/Client.hpp"
#include "backage/client/Paths.hpp"
#include "backage/CommandLine.hpp"
#include "backage/protocol/Message.hpp"
#include "backage/Version.hpp"

namespace backage::cli {
namespace {

std::vector<std::string_view> CollectArguments(int argc, char** argv) {
    std::vector<std::string_view> arguments;
    if (argc > 1) {
        arguments.reserve(static_cast<std::size_t>(argc - 1));
    }
    for (int index = 1; index < argc; ++index) {
        arguments.emplace_back(argv[index]);
    }
    return arguments;
}

}  // namespace

int ClientCliApplication::Run(int argc, char** argv) {
    const auto executable_directory = client::GetExecutableDirectory();
    const logging::LoggingGuard logging(
        "BackageClientCli", executable_directory / "logs", true);
    log(LogLevel::info, std::format("client CLI starting: {}", build_summary()));

    const std::string_view program = argc > 0 ? argv[0] : "BackageClientCli";
    auto options = parse_command_line(CollectArguments(argc, argv));

    if (!options) {
        std::cerr << "error: " << options.error() << "\n\n"
                  << make_usage(program, "Backage command-line client");
        return 2;
    }

    if (options->help) {
        std::cout << make_usage(program, "Backage command-line client");
        return 0;
    }

    if (options->version) {
        std::cout << build_summary() << '\n';
        return 0;
    }

    const client::Client client(
        {.host = options->endpoint.host, .port = options->endpoint.port});
    const protocol::BackageMessage hello = client.MakeHello();
    const auto encoded = protocol::Encode(hello);

    std::cout << build_summary() << '\n'
              << "Endpoint: " << client.Endpoint() << '\n'
              << "Handshake type: "
              << protocol::ToString(
                     static_cast<protocol::BackgeType>(hello.Header.Type))
              << '\n'
              << "Handshake payload: "
              << std::string(
                     reinterpret_cast<const char*>(hello.Payload.data()),
                     hello.Payload.size())
              << '\n';

    if (encoded) {
        std::cout << "Handshake frame: " << encoded->size() << " bytes\n";
    } else {
        std::cerr << "error: could not encode handshake: "
                  << protocol::ToString(encoded.error()) << '\n';
        return 1;
    }

    std::cout << "Transport: not configured (this is the build scaffold).\n";
    return 0;
}

}  // namespace backage::cli
