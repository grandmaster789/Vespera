#ifndef VESPERA_GEN_HASH_H
#define VESPERA_GEN_HASH_H

#include <cstdint>

namespace vespera::gen {
    // splitmix64 finalizer, hashing from two grid coordinates
    [[nodiscard]] inline std::uint64_t hash(
        std::int32_t  x,
        std::int32_t  z,
        std::uint64_t seed
    );

    // in [0, 1), from the hash's top 24 bits (equivalent to a float's mantissa)
    [[nodiscard]] inline float hash_to_unit(std::uint64_t hash_value);
}

#include "hash.inl"

#endif
