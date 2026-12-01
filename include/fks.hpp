#pragma once
// FKS Perfect Hashing (Fredman, Komlós, Szemerédi, 1984; CLRS, pogl. 11.5): statička dvonivojska
// tabela za unaprijed poznat skup od n različitih ključeva.
//   1. nivo: univerzalna funkcija raspoređuje ključeve u n kanti. Bira se ponovo dok suma kvadrata
//            veličina kanti ne bude ≤ 4n (E[Σ n_j²] < 2n, pa u prosjeku trebaju najviše 2 pokušaja).
//   2. nivo: kanta s n_j ključeva dobija n_j² mjesta i vlastitu funkciju, koja se bira ponovo dok
//            ne bude bez kolizija (vjerovatnoća uspjeha je bar 1/2).
// Pretraga: dva heširanja i jedno poređenje, dakle O(1) u najgorem slučaju.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <vector>

#include "universal_hash.hpp"

namespace nasp {

class FKSPerfectHashing {
public:
    explicit FKSPerfectHashing(uint64_t seed) : rng_(seed) {}

    // Ključevi moraju biti međusobno različiti.
    void build(const std::vector<uint64_t>& keys) {
        reset();
        key_count_ = keys.size();
        if (key_count_ == 0) return;
        if (key_count_ >= (size_t(1) << 30)) throw std::length_error("FKS: previše ključeva za 32-bitne pomake");

        std::vector<uint32_t> bucket_sizes(key_count_);
        choose_first_level(keys, bucket_sizes);
        std::vector<uint32_t> bucket_start;
        const std::vector<uint64_t> keys_by_bucket = group_by_bucket(keys, bucket_sizes, bucket_start);
        build_second_level(keys_by_bucket, bucket_sizes, bucket_start);
    }

    bool contains(uint64_t key) const {
        if (buckets_.empty()) return false;
        const Bucket& bucket = buckets_[first_level_.index(key)];
        if (bucket.slot_count == 0) return false;
        const uint64_t slot = affine_mod_prime(bucket.multiplier, bucket.increment, key) % bucket.slot_count;
        return slots_[bucket.first_slot + slot] == key;
    }

    size_t size() const { return key_count_; }
    size_t memory_bytes() const { return buckets_.size() * sizeof(Bucket) + slots_.size() * sizeof(uint64_t); }

    uint64_t first_level_attempts() const { return first_level_attempts_; }
    uint64_t second_level_attempts_total() const { return second_level_attempts_total_; }
    uint32_t second_level_attempts_max() const { return second_level_attempts_max_; }
    size_t nonempty_buckets() const { return nonempty_buckets_; }
    size_t second_level_slots() const { return slots_.size(); }

private:
    // multiplier i increment trebaju po 61 bit; first_slot i slot_count staju u 32 bita jer je Σ n_j² ≤ 4n.
    struct Bucket {
        uint64_t multiplier = 1;
        uint64_t increment = 0;
        uint32_t first_slot = 0;
        uint32_t slot_count = 0;
    };

    // Uz različite ključeve 1000 uzastopnih neuspjeha ima vjerovatnoću ≤ 2^-1000, pa toliko pokušaja
    // znači da se neki ključ ponavlja (bez ove granice petlja bi se vrtila beskonačno).
    static constexpr uint32_t kMaxAttempts = 1000;

    void choose_first_level(const std::vector<uint64_t>& keys, std::vector<uint32_t>& bucket_sizes) {
        uint64_t sum_of_squares = 0;
        do {
            if (++first_level_attempts_ > kMaxAttempts)
                throw std::invalid_argument("FKS: ključevi nisu međusobno različiti");
            first_level_ = UniversalHash(key_count_, rng_);
            std::fill(bucket_sizes.begin(), bucket_sizes.end(), 0);
            for (uint64_t key : keys) ++bucket_sizes[first_level_.index(key)];
            sum_of_squares = 0;
            for (uint32_t size : bucket_sizes) sum_of_squares += uint64_t(size) * size;
        } while (sum_of_squares > 4 * uint64_t(key_count_));
    }

    // Counting sort: ključevi kante j završe u keys_by_bucket[bucket_start[j], bucket_start[j + 1]).
    std::vector<uint64_t> group_by_bucket(const std::vector<uint64_t>& keys, const std::vector<uint32_t>& bucket_sizes,
                                          std::vector<uint32_t>& bucket_start) const {
        bucket_start.assign(bucket_sizes.size() + 1, 0);
        for (size_t j = 0; j < bucket_sizes.size(); ++j) bucket_start[j + 1] = bucket_start[j] + bucket_sizes[j];
        std::vector<uint64_t> keys_by_bucket(keys.size());
        std::vector<uint32_t> next_position(bucket_start.begin(), bucket_start.end() - 1);
        for (uint64_t key : keys) keys_by_bucket[next_position[first_level_.index(key)]++] = key;
        return keys_by_bucket;
    }

    void build_second_level(const std::vector<uint64_t>& keys_by_bucket, const std::vector<uint32_t>& bucket_sizes,
                            const std::vector<uint32_t>& bucket_start) {
        buckets_.resize(bucket_sizes.size());
        uint64_t next_free_slot = 0;
        for (size_t j = 0; j < bucket_sizes.size(); ++j) {
            buckets_[j].first_slot = uint32_t(next_free_slot);
            buckets_[j].slot_count = bucket_sizes[j] * bucket_sizes[j];
            next_free_slot += buckets_[j].slot_count;
        }
        slots_.assign(next_free_slot, kEmptyKey);

        for (size_t j = 0; j < bucket_sizes.size(); ++j) {
            if (bucket_sizes[j] == 0) continue;
            Bucket& bucket = buckets_[j];
            const uint64_t* bucket_keys_begin = keys_by_bucket.data() + bucket_start[j];
            const uint64_t* bucket_keys_end = keys_by_bucket.data() + bucket_start[j + 1];
            uint32_t attempts = 0;
            for (;;) {
                if (++attempts > kMaxAttempts) throw std::invalid_argument("FKS: ključevi nisu međusobno različiti");
                bucket.multiplier = random_multiplier(rng_);
                bucket.increment = random_increment(rng_);
                if (try_place_without_collisions(bucket, bucket_keys_begin, bucket_keys_end)) break;
                std::fill(slots_.begin() + bucket.first_slot, slots_.begin() + bucket.first_slot + bucket.slot_count,
                          kEmptyKey);
            }
            second_level_attempts_total_ += attempts;
            second_level_attempts_max_ = std::max(second_level_attempts_max_, attempts);
            ++nonempty_buckets_;
        }
    }

    bool try_place_without_collisions(const Bucket& bucket, const uint64_t* keys_begin, const uint64_t* keys_end) {
        for (const uint64_t* key = keys_begin; key != keys_end; ++key) {
            uint64_t& slot = slots_[bucket.first_slot + affine_mod_prime(bucket.multiplier, bucket.increment, *key) %
                                                            bucket.slot_count];
            if (slot != kEmptyKey) return false;
            slot = *key;
        }
        return true;
    }

    void reset() {
        buckets_.clear();
        slots_.clear();
        key_count_ = 0;
        first_level_attempts_ = 0;
        second_level_attempts_total_ = 0;
        second_level_attempts_max_ = 0;
        nonempty_buckets_ = 0;
    }

    std::mt19937_64 rng_;
    UniversalHash first_level_;
    std::vector<Bucket> buckets_;
    std::vector<uint64_t> slots_;  // sve sekundarne tabele, jedna za drugom
    size_t key_count_ = 0;
    uint64_t first_level_attempts_ = 0;
    uint64_t second_level_attempts_total_ = 0;
    uint32_t second_level_attempts_max_ = 0;
    size_t nonempty_buckets_ = 0;
};

}  // namespace nasp
