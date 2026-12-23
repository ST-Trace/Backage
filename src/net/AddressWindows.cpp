#if defined(_WIN32)

#include "AddressInternal.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace backage::net::detail {

std::vector<LocalAddress> GetPlatformAddresses() {
    WSADATA winsock{};
    if (WSAStartup(MAKEWORD(2, 2), &winsock) != 0) {
        return {};
    }

    ULONG buffer_size = 16U * 1024U;
    std::vector<std::uint64_t> storage(buffer_size / sizeof(std::uint64_t) + 1);
    auto* adapters =
        reinterpret_cast<IP_ADAPTER_ADDRESSES*>(storage.data());

    ULONG result = GetAdaptersAddresses(
        AF_UNSPEC,
        GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
            GAA_FLAG_SKIP_DNS_SERVER,
        nullptr, adapters, &buffer_size);
    if (result == ERROR_BUFFER_OVERFLOW) {
        storage.assign(buffer_size / sizeof(std::uint64_t) + 1, 0);
        adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(storage.data());
        result = GetAdaptersAddresses(
            AF_UNSPEC,
            GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                GAA_FLAG_SKIP_DNS_SERVER,
            nullptr, adapters, &buffer_size);
    }

    std::vector<LocalAddress> addresses;
    if (result != NO_ERROR) {
        WSACleanup();
        return addresses;
    }

    for (auto* adapter = adapters; adapter != nullptr;
         adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp ||
            adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
            continue;
        }

        for (auto* unicast = adapter->FirstUnicastAddress; unicast != nullptr;
             unicast = unicast->Next) {
            const sockaddr* socket_address = unicast->Address.lpSockaddr;
            if (socket_address == nullptr) {
                continue;
            }

            std::array<char, INET6_ADDRSTRLEN> text{};
            bool is_ipv6 = false;

            if (socket_address->sa_family == AF_INET) {
                const auto* ipv4 =
                    reinterpret_cast<const sockaddr_in*>(socket_address);
                if (InetNtopA(AF_INET, &ipv4->sin_addr, text.data(),
                              static_cast<DWORD>(text.size())) == nullptr) {
                    continue;
                }
            } else if (socket_address->sa_family == AF_INET6) {
                const auto* ipv6 =
                    reinterpret_cast<const sockaddr_in6*>(socket_address);
                if (InetNtopA(AF_INET6, &ipv6->sin6_addr, text.data(),
                              static_cast<DWORD>(text.size())) == nullptr) {
                    continue;
                }
                is_ipv6 = true;
            } else {
                continue;
            }

            AddUnique(addresses, std::string(text.data()), is_ipv6,
                      is_ipv6 ? adapter->Ipv6IfIndex : adapter->IfIndex);
        }
    }

    WSACleanup();
    return addresses;
}

}  // namespace backage::net::detail

#endif
