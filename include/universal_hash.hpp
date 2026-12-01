#pragma once
// Univerzalna familija heš funkcija (Carter i Wegman, 1979), ista za sve tabele u projektu:
//
//     h(k) = ((a·k + b) mod p) mod m,   p = 2^61 − 1,  a ∈ [1, p−1],  b ∈ [0, p−1]
//
// U kodu je a "multiplier", b "increment", a m veličina tabele. Familija je univerzalna samo za
// ključeve manje od p, pa svi ključevi u projektu dolaze iz opsega [0, p − 1].

#include <cstdint>
#include <random>

namespace nasp {

__extension__ typedef unsigned __int128 uint128;

constexpr uint64_t kPrime = (uint64_t(1) << 61) - 1;
constexpr uint64_t kMaxKey = kPrime - 1;
constexpr uint64_t kEmptyKey = ~uint64_t(0);  // oznaka praznog mjesta; veća je od svakog ključa

// value mod (2^61 − 1) bez dijeljenja, za value < 2^123.
// Koristi 2^61 ≡ 1 (mod p): value = high·2^61 + low ≡ high + low.
inline uint64_t mod_prime(uint128 value) {
    uint64_t folded = (uint64_t(value) & kPrime) + uint64_t(value >> 61);
    folded = (folded & kPrime) + (folded >> 61);
    return folded >= kPrime ? folded - kPrime : folded;
}

inline uint64_t affine_mod_prime(uint64_t multiplier, uint64_t increment, uint64_t key) {
    return mod_prime(uint128(multiplier) * key + increment);
}

// Namjerno rng() % ... umjesto std::uniform_int_distribution: njen algoritam se razlikuje između
// libc++ i libstdc++, a ovako isti seed daje iste funkcije na svakom računaru.
inline uint64_t random_multiplier(std::mt19937_64& rng) { return 1 + rng() % (kPrime - 1); }
inline uint64_t random_increment(std::mt19937_64& rng) { return rng() % kPrime; }

class UniversalHash {
public:
    UniversalHash() = default;
    UniversalHash(uint64_t table_size, std::mt19937_64& rng)
        : multiplier_(random_multiplier(rng)),
          increment_(random_increment(rng)),
          table_size_(table_size == 0 ? 1 : table_size) {}

    // (a·k + b) mod p, prije svođenja na veličinu tabele
    uint64_t full_hash(uint64_t key) const { return affine_mod_prime(multiplier_, increment_, key); }

    uint64_t index(uint64_t key) const { return full_hash(key) % table_size_; }

private:
    uint64_t multiplier_ = 1;
    uint64_t increment_ = 0;
    uint64_t table_size_ = 1;
};

}  // namespace nasp
