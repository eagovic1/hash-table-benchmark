#pragma once
// Generisanje ključeva i upita. Isti seed daje iste ključeve na svakom računaru: mt19937_64 je
// potpuno specificiran, a miješanje radimo sami.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "universal_hash.hpp"

namespace nasp {

enum class Distribution { Uniform, Dense };

inline const char* to_string(Distribution distribution) {
    return distribution == Distribution::Uniform ? "uniform" : "dense";
}

inline Distribution parse_distribution(const std::string& name) {
    if (name == "uniform") return Distribution::Uniform;
    if (name == "dense") return Distribution::Dense;
    throw std::invalid_argument("nepoznata raspodjela: " + name);
}

struct Workload {
    std::vector<uint64_t> keys;          // bez ponavljanja
    std::vector<uint64_t> hit_queries;   // uzorak iz keys
    std::vector<uint64_t> miss_queries;  // nijedan nije u keys
};

inline uint64_t random_key(std::mt19937_64& rng) {
    for (;;) {
        const uint64_t candidate = rng() >> 3;  // 61 bit, odbacuje se samo 2^61 − 1 = p
        if (candidate <= kMaxKey) return candidate;
    }
}

// Fisher–Yates; std::shuffle nije isti u svim standardnim bibliotekama.
inline void shuffle(std::vector<uint64_t>& values, std::mt19937_64& rng) {
    for (size_t i = values.size(); i > 1; --i) std::swap(values[i - 1], values[rng() % i]);
}

// Uniform: key_count + query_count različitih nasumičnih ključeva; prvih key_count se umeće, a ostali
// su promašaji. Dense: umeću se ključevi 0, 1, ..., key_count − 1 redom, a promašaji su sljedećih
// query_count brojeva, izmiješani. Uspješne pretrage su nasumičan uzorak iz skupa (s ponavljanjem).
inline Workload make_workload(Distribution distribution, size_t key_count, size_t query_count, uint64_t seed) {
    std::mt19937_64 rng(seed);
    Workload workload;
    const size_t total = key_count + query_count;
    if (distribution == Distribution::Uniform) {
        std::vector<uint64_t> candidates;
        candidates.reserve(total);
        while (candidates.size() < total) {
            while (candidates.size() < total) candidates.push_back(random_key(rng));
            std::sort(candidates.begin(), candidates.end());
            candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
        }
        shuffle(candidates, rng);
        workload.keys.assign(candidates.begin(), candidates.begin() + key_count);
        workload.miss_queries.assign(candidates.begin() + key_count, candidates.end());
    } else {
        if (total > kMaxKey) throw std::invalid_argument("previše ključeva za gustu raspodjelu");
        workload.keys.resize(key_count);
        for (size_t i = 0; i < key_count; ++i) workload.keys[i] = i;
        workload.miss_queries.resize(query_count);
        for (size_t i = 0; i < query_count; ++i) workload.miss_queries[i] = key_count + i;
        shuffle(workload.miss_queries, rng);
    }
    if (key_count > 0) {
        workload.hit_queries.resize(query_count);
        for (size_t i = 0; i < query_count; ++i) workload.hit_queries[i] = workload.keys[rng() % key_count];
    }
    return workload;
}

}  // namespace nasp
