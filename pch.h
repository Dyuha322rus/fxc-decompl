#pragma once

#define SPEC_CONSTANT_ALPHA_TEST (1 << 0)
#define SPEC_CONSTANT_R11G11B10_NORMAL (1 << 1)
#define SPEC_CONSTANT_BICUBIC_GI_FILTER (1 << 2)

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cassert>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <format>
#include <iterator>
#include <intrin.h>

template<typename T>
inline T ByteSwap(T value) {
    if constexpr (sizeof(T) == 1) return value;
    else if constexpr (sizeof(T) == 2) return static_cast<T>(_byteswap_ushort(static_cast<uint16_t>(value)));
    else if constexpr (sizeof(T) == 4) return static_cast<T>(_byteswap_ulong(static_cast<uint32_t>(value)));
    else if constexpr (sizeof(T) == 8) return static_cast<T>(_byteswap_uint64(static_cast<uint64_t>(value)));
    assert(false && "Unexpected byte size.");
    return value;
}

template<typename T>
struct be {
    T value;
    T get() const { return ByteSwap(value); }
    operator T() const { return get(); }
};
