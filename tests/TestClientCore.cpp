#include "backage/client/AppSettings.hpp"
#include "backage/client/ManualPeerStore.hpp"
#include "backage/client/SettingsStore.hpp"
#include "backage/client/TransferTaskStore.hpp"
#include "backage/net/Address.hpp"

#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>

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

    const auto database_path =
        std::filesystem::temp_directory_path() / "BackageClientCoreTest.sqlite3";
    std::error_code ignored;
    std::filesystem::remove(database_path, ignored);

    {
        client::SettingsStore store(database_path);
        auto loaded = store.Load();
        CHECK(loaded.has_value());
        if (loaded) {
            CHECK(!loaded->has_value());
        }
        CHECK(std::filesystem::exists(database_path));

        const client::AppSettings settings{
            "TestUser",
            client::NetworkMode::Ipv4,
            client::Language::English,
            true,
            "ff02::1111:2222:3333",
            "D:/BackageProject",
        };
        CHECK(store.Save(settings).has_value());
    }

    {
        client::SettingsStore store(database_path);
        auto loaded = store.Load();
        CHECK(loaded.has_value());
        if (loaded && loaded->has_value()) {
            CHECK((*loaded)->display_name == "TestUser");
            CHECK((*loaded)->network_mode == client::NetworkMode::Ipv4);
            CHECK((*loaded)->language == client::Language::English);
            CHECK((*loaded)->local_discovery_enabled);
            CHECK((*loaded)->ipv6_group == "ff02::1111:2222:3333");
            CHECK((*loaded)->project_directory == "D:/BackageProject");
        }

        client::AppSettings too_long;
        too_long.display_name.assign(129, 'x');
        too_long.language = client::Language::English;
        CHECK(!store.Save(too_long).has_value());
    }

    {
        client::ManualPeerStore peers(database_path);
        auto loaded = peers.Load();
        CHECK(loaded.has_value());
        if (loaded) {
            CHECK(loaded->empty());
        }

        client::ManualPeer anonymous;
        anonymous.mode = client::PeerMode::Anonymous;
        anonymous.family = client::PeerFamily::Ipv4;
        anonymous.address = "192.168.1.8";
        auto anonymous_id = peers.Add(anonymous);
        CHECK(anonymous_id.has_value());
        CHECK(!peers.Add(anonymous).has_value());

        client::ManualPeer real;
        real.mode = client::PeerMode::RealName;
        real.family = client::PeerFamily::Ipv6;
        real.address = "fe80::1";
        real.name = "RealPeer";
        CHECK(peers.Add(real).has_value());

        loaded = peers.Load();
        CHECK(loaded.has_value());
        if (loaded) {
            CHECK(loaded->size() == 2);
        }

        if (anonymous_id) {
            CHECK(peers.Remove(*anonymous_id).has_value());
        }
        loaded = peers.Load();
        CHECK(loaded.has_value());
        if (loaded) {
            CHECK(loaded->size() == 1);
        }
    }

    {
        client::TransferTaskStore tasks(database_path);
        client::TransferTask task;
        task.type = client::TransferTaskType::DirectorySend;
        task.status = client::TransferTaskStatus::Pending;
        task.initiator = client::TransferTaskInitiator::Local;
        task.peer_id = "peer-1";
        task.peer_name = "Peer One";
        task.local_path = "D:/BackageProject";
        task.note = "directory transfer";
        auto task_id = tasks.Add(task);
        CHECK(task_id.has_value());
        CHECK(task.id > 0);

        if (task_id) {
            CHECK(tasks.UpdateStatus(*task_id,
                                     client::TransferTaskStatus::Success,
                                     "completed")
                      .has_value());
        }

        auto loaded = tasks.Load();
        CHECK(loaded.has_value());
        if (loaded) {
            CHECK(loaded->size() == 1);
            CHECK(loaded->front().type ==
                  client::TransferTaskType::DirectorySend);
            CHECK(loaded->front().status ==
                  client::TransferTaskStatus::Success);
            CHECK(loaded->front().note == "completed");
            CHECK(loaded->front().peer_name == "Peer One");
        }
    }

    const std::string english_name =
        client::DefaultDisplayName(client::Language::English);    const std::string chinese_name =
        client::DefaultDisplayName(client::Language::SimplifiedChinese);
    CHECK(english_name.starts_with("User"));
    CHECK(chinese_name.starts_with("用户"));
    CHECK(english_name.size() <= client::kMaxDisplayNameBytes);
    CHECK(chinese_name.size() <= client::kMaxDisplayNameBytes);

    const auto defaults = client::MakeDefaultSettings(
        client::Language::English, "D:/Project");
    CHECK(defaults.local_discovery_enabled);
    CHECK(defaults.ipv6_group == client::kDefaultIpv6DiscoveryGroup);
    CHECK(defaults.project_directory == "D:/Project");

    (void)net::GetLocalAddresses();

    std::filesystem::remove(database_path, ignored);

    if (g_failures != 0) {
        std::cerr << g_failures << " client core check(s) failed\n";
        return 1;
    }

    std::cout << "client core tests passed\n";
    return 0;
}
