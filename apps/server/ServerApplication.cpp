#include "ServerApplication.hpp"

#include <iostream>
#include <string_view>
#include <vector>

#include "backage/Logging.hpp"
#include "backage/Paths.hpp"
#include "backage/CommandLine.hpp"
#include "backage/Version.hpp"
#include "backage/server/Server.hpp"

namespace backage::server_app {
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

int ServerApplication::Run(int argc, char** argv) {
    const auto executable_directory = backage::GetExecutableDirectory();
    const logging::LoggingGuard logging(
        "BackageSever", executable_directory / "logs", true);

    const std::string_view program = argc > 0 ? argv[0] : "BackageSever";
    auto options = parse_command_line(CollectArguments(argc, argv));

    if (!options) {
        std::cerr << "error: " << options.error() << "\n\n"
                  << make_usage(program, "Backage dedicated server");
        return 2;
    }

    if (options->help) {
        std::cout << make_usage(program, "Backage dedicated server");
        return 0;
    }

    if (options->version) {
        std::cout << build_summary() << '\n';
        return 0;
    }

    server::Server server({.bind_address = options->endpoint.host,
                           .port = options->endpoint.port});
    return server.Run();
}

}  // namespace backage::server_app
