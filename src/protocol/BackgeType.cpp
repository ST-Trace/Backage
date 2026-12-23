#include "backage/protocol/BackgeType.hpp"

namespace backage::protocol {

bool IsKnownBackgeType(std::uint32_t value) noexcept {
    return value == 1U || value == 2U ||
           (value >= 16U && value <= 21U) ||
           (value >= 64U && value <= 65U) ||
           (value >= 128U && value <= 133U) ||
           (value >= 192U && value <= 200U) ||
           (value >= 256U && value <= 264U) ||
           (value >= 320U && value <= 328U) ||
           (value >= 512U && value <= 535U) ||
           (value >= 1024U && value <= 1037U) ||
           (value >= 2048U && value <= 2077U);
}

}  // namespace backage::protocol
