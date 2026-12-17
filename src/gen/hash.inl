#ifndef VESPERA_GEN_HASH_INL
#define VESPERA_GEN_HASH_INL

#include "hash.h"

namespace vespera::gen {
    inline std::uint64_t hash(
        std::int32_t  x,
        std::int32_t  z,
        std::uint64_t seed
    ) {
        // https://zimbry.blogspot.com/2011/09/better-bit-mixing-improving-on.html
        // https://algorithm.tamnd.com/splitmix64/
        // https://prng.di.unimi.it/splitmix64.c
        // https://www.ietf.org/archive/id/draft-josefsson-xxhash-00.html
        constexpr std::uint64_t k_golden_ratio64 = 0x9E37'79B9'7F4A'7C15ull;
        constexpr std::uint64_t k_xxh_prime64_2  = 0xC2B2'AE3D'27D4'EB4Full;

        // finalizer multiplier constants from David Stafford's Mix13 variant of MurmurHash3
        // https://docs.rs/tightbeam-rs/latest/src/tightbeam/constants.rs.html
        constexpr std::uint64_t k_splitmix_finalizer_multiplier64_1 = 0xBF58'476D'1CE4'E5B9ull;
        constexpr std::uint64_t k_splitmix_finalizer_multiplier64_2 = 0x94D0'49BB'1331'11EBull;

        std::uint64_t hash_value =
            seed ^
                (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) * k_golden_ratio64) ^
                (static_cast<std::uint64_t>(static_cast<std::uint32_t>(z)) * k_xxh_prime64_2);

        hash_value ^= hash_value >> 30;
        hash_value *= k_splitmix_finalizer_multiplier64_1;
        hash_value ^= hash_value >> 27;
        hash_value *= k_splitmix_finalizer_multiplier64_2;
        hash_value ^= hash_value >> 31;

        return hash_value;
    }

    inline float hash_to_unit(std::uint64_t hash_value) {
        return
            static_cast<float>(hash_value >> 40) /
            static_cast<float>(1 << 24);
    }
}

#endif
