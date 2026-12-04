#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>

inline constexpr std::uint32_t PLUT_MAGIC = 0x54554C50;
inline constexpr std::uint16_t PLUT_VERSION = 1;
inline constexpr std::uint16_t PLUT_LUT_SIZE = 33;
inline constexpr std::size_t PLUT_PAYLOAD_BYTES = 33u * 33u * 33u * 4u;
inline constexpr std::size_t PLUT_TOTAL_BYTES = 64u + PLUT_PAYLOAD_BYTES;

enum PlutFlags : std::uint32_t {
    PLUT_FLAG_NONE = 0,
    PLUT_FLAG_VIGNETTE = 1u << 0,
    PLUT_FLAG_GRAIN = 1u << 1,
    PLUT_FLAG_TONE_APPROX = 1u << 2,
};

struct alignas(4) PlutHeader {
    std::uint32_t magic;
    std::uint16_t version;
    std::uint16_t lutSize;
    std::uint32_t flags;
    float vignetteAmount;
    float vignetteMidpoint;
    float grainAmount;
    float grainSize;
    float highlightsApprox;
    float shadowsApprox;
    std::uint8_t reserved[28];
};

static_assert(std::endian::native == std::endian::little);
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
static_assert(std::is_standard_layout_v<PlutHeader> && std::is_trivially_copyable_v<PlutHeader>);
static_assert(sizeof(PlutHeader) == 64);
static_assert(alignof(PlutHeader) == 4);
static_assert(PLUT_PAYLOAD_BYTES == 143748 && PLUT_TOTAL_BYTES == 143812);
static_assert(offsetof(PlutHeader, magic) == 0);
static_assert(offsetof(PlutHeader, version) == 4);
static_assert(offsetof(PlutHeader, lutSize) == 6);
static_assert(offsetof(PlutHeader, flags) == 8);
static_assert(offsetof(PlutHeader, vignetteAmount) == 12);
static_assert(offsetof(PlutHeader, vignetteMidpoint) == 16);
static_assert(offsetof(PlutHeader, grainAmount) == 20);
static_assert(offsetof(PlutHeader, grainSize) == 24);
static_assert(offsetof(PlutHeader, highlightsApprox) == 28);
static_assert(offsetof(PlutHeader, shadowsApprox) == 32);
static_assert(offsetof(PlutHeader, reserved) == 36);

// PIDX is an unaligned wire format. Its count starts at byte 6, so native
// readers copy each field instead of casting a mapped address to a struct.
namespace presetcam::pidx {
inline constexpr std::uint32_t magic = 0x58444950;
inline constexpr std::uint16_t version = 1;
inline constexpr std::size_t headerBytes = 16;
inline constexpr std::size_t recordPrefixBytes = 24;
inline constexpr std::uint32_t favorite = 1u;
inline constexpr std::uint32_t hidden = 2u;
}
