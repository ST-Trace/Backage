#include "backage/CommandLine.hpp"

#include <iostream>
#include <string_view>
#include <vector>

namespace {

int g_failures = 0;

void check(bool condition, std::string_view expression, int line) {
    if (!condition) {
        std::cerr << "FAILED (line " << line << "): " << expression << '\n';
        ++g_failures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

}  // namespace

int main() {
    using namespace backage;

    const std::vector<std::string_view> no_arguments;
    const auto defaults = parse_command_line(no_arguments);
    CHECK(defaults.has_value());
    if (defaults) {
        CHECK(defaults->endpoint.host == "127.0.0.1");
        CHECK(defaults->endpoint.port == 27015);
        CHECK(!defaults->help);
        CHECK(!defaults->version);
    }

    const std::vector<std::string_view> separate{
        "--host", "example.test", "--port", "4242"};
    const auto separate_result = parse_command_line(separate);
    CHECK(separate_result.has_value());
    if (separate_result) {
        CHECK(separate_result->endpoint.host == "example.test");
        CHECK(separate_result->endpoint.port == 4242);
    }

    const std::vector<std::string_view> equals{
        "--host=localhost", "--port=65535"};
    const auto equals_result = parse_command_line(equals);
    CHECK(equals_result.has_value());
    if (equals_result) {
        CHECK(equals_result->endpoint.host == "localhost");
        CHECK(equals_result->endpoint.port == 65535);
    }

    const std::vector<std::string_view> help{"--help"};
    const auto help_result = parse_command_line(help);
    CHECK(help_result.has_value());
    if (help_result) {
        CHECK(help_result->help);
    }

    const std::vector<std::string_view> version{"-V"};
    const auto version_result = parse_command_line(version);
    CHECK(version_result.has_value());
    if (version_result) {
        CHECK(version_result->version);
    }

    CommandLineOptions custom_defaults;
    custom_defaults.endpoint = {.host = "default.test", .port = 9000};
    const std::vector<std::string_view> only_port{"--port=9001"};
    const auto custom_result = parse_command_line(only_port, custom_defaults);
    CHECK(custom_result.has_value());
    if (custom_result) {
        CHECK(custom_result->endpoint.host == "default.test");
        CHECK(custom_result->endpoint.port == 9001);
    }

    const std::vector<std::string_view> unknown{"--bogus"};
    CHECK(!parse_command_line(unknown).has_value());

    const std::vector<std::string_view> positional{"server"};
    CHECK(!parse_command_line(positional).has_value());

    const std::vector<std::string_view> missing_host{"--host"};
    CHECK(!parse_command_line(missing_host).has_value());

    const std::vector<std::string_view> empty_host{"--host="};
    CHECK(!parse_command_line(empty_host).has_value());

    const std::vector<std::string_view> port_zero{"--port=0"};
    CHECK(!parse_command_line(port_zero).has_value());

    const std::vector<std::string_view> port_too_large{"--port=65536"};
    CHECK(!parse_command_line(port_too_large).has_value());

    const std::vector<std::string_view> port_text{"--port=abc"};
    CHECK(!parse_command_line(port_text).has_value());

    CHECK(make_usage("BackageClientCli", "test client").find("--host") !=
          std::string::npos);

    if (g_failures != 0) {
        std::cerr << g_failures << " command-line check(s) failed\n";
        return 1;
    }

    std::cout << "command-line tests passed\n";
    return 0;
}
