#if !defined(_WIN32)

#include "AddressInternal.hpp"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <array>
#include <string>
#include <vector>

namespace backage::net::detail {

std::vector<LocalAddress> GetPlatformAddresses() {
    std::vector<LocalAddress> addresses;
    ifaddrs* interfaces = nullptr;
    if (getifaddrs(&interfaces) != 0) {
        return addresses;
    }

    for (auto* interface = interfaces; interface != nullptr;
         interface = interface->ifa_next) {
        if (interface->ifa_addr == nullptr ||
            (interface->ifa_flags & IFF_UP) == 0 ||
            (interface->ifa_flags & IFF_LOOPBACK) != 0) {
            continue;
        }

        const int family = interface->ifa_addr->sa_family;
        if (family != AF_INET && family != AF_INET6) {
            continue;
        }

        std::array<char, INET6_ADDRSTRLEN> text{};
        const void* source = nullptr;
        if (family == AF_INET) {
            source = &reinterpret_cast<const sockaddr_in*>(interface->ifa_addr)
                          ->sin_addr;
        } else {
            source =
                &reinterpret_cast<const sockaddr_in6*>(interface->ifa_addr)
                     ->sin6_addr;
        }

        if (inet_ntop(family, source, text.data(),
                      static_cast<socklen_t>(text.size())) == nullptr) {
            continue;
        }

        AddUnique(addresses, std::string(text.data()), family == AF_INET6,
                  if_nametoindex(interface->ifa_name));
    }

    freeifaddrs(interfaces);
    return addresses;
}

}  // namespace backage::net::detail

#endif
