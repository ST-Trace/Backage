#pragma once

#include <string>
#include <vector>

namespace backage::net {

struct LocalAddress {
    std::string address;
    bool is_ipv6{};
    unsigned int interface_index{};
};

// Returns active, non-loopback IP addresses of this machine.  The result is
// deduplicated and sorted with IPv4 entries first.
[[nodiscard]] std::vector<LocalAddress> GetLocalAddresses();

}  // namespace backage::net
