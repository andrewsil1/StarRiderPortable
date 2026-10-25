#pragma once
#include <array>
#include <cstdint>
namespace sr {struct PreparedField;}
namespace sr::test {
// Same semantic digest as the original cache test: request members (no padding),
// every PCM sample and every visible overlay texel.
std::array<std::uint8_t,32> field_digest(const PreparedField& field);
}
