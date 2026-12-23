#pragma once

#include <string>
#include <vector>

#include "backage/net/Address.hpp"

namespace backage::net::detail {

void AddUnique(std::vector<LocalAddress>& addresses, std::string address,
               bool is_ipv6, unsigned int interface_index);

[[nodiscard]] std::vector<LocalAddress> GetPlatformAddresses();

}  // namespace backage::net::detail
