#include "backage/net/Address.hpp"

#include <algorithm>
#include <utility>

#include "AddressInternal.hpp"

namespace backage::net {
namespace detail {

void AddUnique(std::vector<LocalAddress>& addresses, std::string address,
               bool is_ipv6, unsigned int interface_index) {
    const bool exists = std::any_of(
        addresses.begin(), addresses.end(),
        [&](const LocalAddress& current) {
            return current.address == address && current.is_ipv6 == is_ipv6;
        });
    if (!exists) {
        addresses.push_back({std::move(address), is_ipv6, interface_index});
    }
}

}  // namespace detail

std::vector<LocalAddress> GetLocalAddresses() {
    auto addresses = detail::GetPlatformAddresses();
    std::sort(addresses.begin(), addresses.end(),
              [](const LocalAddress& left, const LocalAddress& right) {
                  if (left.is_ipv6 != right.is_ipv6) {
                      return !left.is_ipv6;
                  }
                  return left.address < right.address;
              });
    return addresses;
}

}  // namespace backage::net
