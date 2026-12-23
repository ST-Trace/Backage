#include "backage/discovery/LocalDiscovery.hpp"
#include "backage/discovery/HandshakeClient.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <thread>

namespace {

backage::discovery::DiscoveryOptions TestOptions() {
    backage::discovery::DiscoveryOptions options;
    options.ipv6 = false;
    options.display_name = "DoctestUser";
    options.local_ip = "127.0.0.1";
    options.port = 39099;
    return options;
}

bool HasPeer(const std::vector<backage::discovery::DiscoveryPeer>& peers,
             std::string_view name) {
    return std::any_of(peers.begin(), peers.end(),
                       [&](const auto& peer) { return peer.name == name; });
}

}  // namespace

TEST_CASE("local discovery starts, refreshes, and stops") {
    backage::discovery::LocalDiscovery discovery;
    CHECK(!discovery.IsRunning());

    const auto started = discovery.Start(TestOptions());
    CHECK(started.has_value());
    CHECK(discovery.IsRunning());
    CHECK(discovery.Refresh().has_value());

    discovery.Stop();
    CHECK(!discovery.IsRunning());
    CHECK(discovery.Peers().empty());
}

TEST_CASE("local discovery can stop and restart cleanly") {
    backage::discovery::LocalDiscovery discovery;
    auto options = TestOptions();
    options.port = 39096;

    for (int restart = 0; restart < 3; ++restart) {
        CHECK(discovery.Start(options).has_value());
        CHECK(discovery.Refresh().has_value());
        discovery.Stop();
        CHECK(!discovery.IsRunning());
        CHECK(discovery.Peers().empty());
    }
}

TEST_CASE("invalid IPv6 discovery group is rejected") {
    backage::discovery::LocalDiscovery discovery;
    auto options = TestOptions();
    options.ipv6 = true;
    options.ipv6_group = "not-an-ipv6-address";

    const auto started = discovery.Start(options);
    CHECK(!started.has_value());
    CHECK(!discovery.IsRunning());
}

TEST_CASE("handshake client distinguishes anonymous and real-name replies") {
    using namespace backage::discovery;

    auto options = TestOptions();
    options.display_name = "HandshakeTarget";
    options.local_ip = "127.0.0.1";
    options.port = 39100;

    LocalDiscovery target;
    CHECK(target.Start(options).has_value());

    HandshakeTarget request;
    request.ipv6 = false;
    request.address = "127.0.0.1";
    request.local_address = "127.0.0.1";
    request.port = 39100;

    const auto anonymous =
        HandshakeClient::Probe(request, HandshakeMode::Anonymous);
    CHECK(anonymous.status == HandshakeStatus::Online);
    CHECK(anonymous.responder_name == "HandshakeTarget");

    request.expected_name = "HandshakeTarget";
    const auto matching =
        HandshakeClient::Probe(request, HandshakeMode::RealName);
    CHECK(matching.status == HandshakeStatus::Online);

    request.expected_name = "OtherUser";
    const auto mismatch =
        HandshakeClient::Probe(request, HandshakeMode::RealName);
    CHECK(mismatch.status == HandshakeStatus::NameMismatch);

    request.port = 39101;
    const auto missing =
        HandshakeClient::Probe(request, HandshakeMode::Anonymous);
    CHECK(missing.status == HandshakeStatus::NotFound);

    target.Stop();
}

TEST_CASE("IPv4 discovery exchanges announcements and ignores self") {
    auto options_a = TestOptions();
    options_a.display_name = "PeerA";
    options_a.port = 39098;

    auto options_b = TestOptions();
    options_b.display_name = "PeerB";
    options_b.port = 39098;

    backage::discovery::LocalDiscovery peer_a;
    backage::discovery::LocalDiscovery peer_b;
    CHECK(peer_a.Start(options_a).has_value());
    CHECK(peer_b.Start(options_b).has_value());
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(peer_a.Peers().empty());
    CHECK(peer_b.Peers().empty());

    CHECK(peer_a.Refresh().has_value());
    CHECK(peer_b.Refresh().has_value());
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    const auto peers_a = peer_a.Peers();
    const auto peers_b = peer_b.Peers();
    CHECK(HasPeer(peers_a, "PeerB"));
    CHECK(HasPeer(peers_b, "PeerA"));
    CHECK(!HasPeer(peers_a, "PeerA"));
    CHECK(!HasPeer(peers_b, "PeerB"));

    peer_a.Stop();
    peer_b.Stop();
}

TEST_CASE("dual-stack discovery starts both transports") {
    auto options_a = TestOptions();
    options_a.local_ipv4 = "127.0.0.1";
    options_a.local_ipv6 = "::1";
    options_a.display_name = "DualA";
    options_a.port = 39095;

    auto options_b = options_a;
    options_b.display_name = "DualB";

    backage::discovery::LocalDiscovery peer_a;
    backage::discovery::LocalDiscovery peer_b;
    CHECK(peer_a.Start(options_a).has_value());
    CHECK(peer_b.Start(options_b).has_value());
    CHECK(peer_a.Refresh().has_value());
    CHECK(peer_b.Refresh().has_value());
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    CHECK(HasPeer(peer_a.Peers(), "DualB"));
    CHECK(HasPeer(peer_b.Peers(), "DualA"));
}

TEST_CASE("IPv6 multicast discovery exchanges announcements") {
    auto options_a = TestOptions();
    options_a.ipv6 = true;
    options_a.ipv6_group = std::string(backage::discovery::kDefaultIpv6Group);
    options_a.display_name = "Ipv6PeerA";
    options_a.local_ip = "::1";
    options_a.port = 39097;

    auto options_b = options_a;
    options_b.display_name = "Ipv6PeerB";

    backage::discovery::LocalDiscovery peer_a;
    backage::discovery::LocalDiscovery peer_b;
    const auto started_a = peer_a.Start(options_a);
    const auto started_b = peer_b.Start(options_b);
    if (!started_a || !started_b) {
        MESSAGE("IPv6 multicast unavailable in this environment");
        peer_a.Stop();
        peer_b.Stop();
        return;
    }

    CHECK(peer_a.Refresh().has_value());
    CHECK(peer_b.Refresh().has_value());
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    const auto peers_a = peer_a.Peers();
    const auto peers_b = peer_b.Peers();
    CHECK(HasPeer(peers_a, "Ipv6PeerB"));
    CHECK(HasPeer(peers_b, "Ipv6PeerA"));
    CHECK(!HasPeer(peers_a, "Ipv6PeerA"));
    CHECK(!HasPeer(peers_b, "Ipv6PeerB"));

    peer_a.Stop();
    peer_b.Stop();
}
