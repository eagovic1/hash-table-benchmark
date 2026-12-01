#pragma once
// Cuckoo Hashing (Pagh i Rodler, 2004): dvije tabele veličine r i dvije nezavisno izabrane univerzalne
// funkcije. Ključ k može biti samo u table1[hash1(k)] ili table2[hash2(k)], pa pretraga provjerava
// najviše dva mjesta.
//
// Faktor popunjenosti je α = n / (2r) < 1/2, odnosno r = (1 + ε)·n uz 1 + ε = 1 / (2α). Umetanje
// izbacuje stanara i seli ga na njegovo drugo mjesto. Nakon ⌈3·log_{1+ε} r⌉ krugova izbacivanja
// (MaxLoop iz rada) biraju se nove funkcije i tabela se gradi ponovo.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <utility>
#include <vector>

#include "universal_hash.hpp"

namespace nasp {

class CuckooHashing {
public:
    CuckooHashing(size_t expected_keys, double load_factor, uint64_t seed) : load_factor_(load_factor), rng_(seed) {
        if (!(load_factor > 0 && load_factor < 0.5))
            throw std::invalid_argument("Cuckoo: faktor popunjenosti mora biti u (0, 0.5)");
        table_size_ = std::max<size_t>(1, size_t(std::ceil(double(expected_keys) / (2.0 * load_factor))));
        // Bar 1, da bi udvostručavanje pri rastu imalo smisla i za expected_keys = 0.
        max_keys_ = std::max<size_t>({expected_keys, size_t(std::floor(2.0 * double(table_size_) * load_factor)), 1});
        table1_.assign(table_size_, kEmptyKey);
        table2_.assign(table_size_, kEmptyKey);
        update_max_loop_rounds();
        choose_new_hash_functions();
    }

    bool contains(uint64_t key) const {
        return table1_[hash1_.index(key)] == key || table2_[hash2_.index(key)] == key;
    }

    bool insert(uint64_t key) {
        if (contains(key)) return false;
        if (size_ + 1 > max_keys_) grow();
        uint64_t homeless_key = key;
        if (!place(homeless_key)) rebuild_with(homeless_key);
        ++size_;
        return true;
    }

    size_t size() const { return size_; }
    size_t memory_bytes() const { return (table1_.size() + table2_.size()) * sizeof(uint64_t); }

    // kicks: koliko puta je umetanje istisnulo postojeći ključ; rehashes: izgradnje s novim
    // funkcijama, uključujući one pri rastu; grows: udvostručavanja tabela.
    uint64_t kicks() const { return kicks_; }
    uint64_t rehashes() const { return rehashes_; }
    uint64_t grows() const { return grows_; }

private:
    static constexpr unsigned kMaxConsecutiveRehashes = 1000;

    void choose_new_hash_functions() {
        hash1_ = UniversalHash(table_size_, rng_);
        hash2_ = UniversalHash(table_size_, rng_);
    }

    void update_max_loop_rounds() {
        const double one_plus_epsilon = 1.0 / (2.0 * load_factor_);
        const double rounds = 3.0 * std::log(double(std::max<size_t>(table_size_, 2))) / std::log(one_plus_epsilon);
        max_loop_rounds_ = std::max<size_t>(16, size_t(std::ceil(rounds)));
    }

    // Ako ne uspije, key_in_hand na kraju sadrži ključ koji je ostao bez mjesta.
    bool place(uint64_t& key_in_hand) {
        for (size_t round = 0; round < max_loop_rounds_; ++round) {
            std::swap(key_in_hand, table1_[hash1_.index(key_in_hand)]);
            if (key_in_hand == kEmptyKey) return true;
            ++kicks_;
            std::swap(key_in_hand, table2_[hash2_.index(key_in_hand)]);
            if (key_in_hand == kEmptyKey) return true;
            ++kicks_;
        }
        return false;
    }

    std::vector<uint64_t> collect_keys() const {
        std::vector<uint64_t> keys;
        keys.reserve(size_ + 1);
        for (uint64_t key : table1_)
            if (key != kEmptyKey) keys.push_back(key);
        for (uint64_t key : table2_)
            if (key != kEmptyKey) keys.push_back(key);
        return keys;
    }

    void rebuild_with(uint64_t homeless_key) {
        std::vector<uint64_t> keys = collect_keys();
        keys.push_back(homeless_key);
        rebuild(keys);
    }

    void rebuild(const std::vector<uint64_t>& keys) {
        for (unsigned attempt = 1;; ++attempt) {
            if (attempt > kMaxConsecutiveRehashes)
                throw std::runtime_error("Cuckoo: previše uzastopnih neuspjelih rehashova");
            ++rehashes_;
            choose_new_hash_functions();
            std::fill(table1_.begin(), table1_.end(), kEmptyKey);
            std::fill(table2_.begin(), table2_.end(), kEmptyKey);
            bool all_placed = true;
            for (uint64_t key : keys) {
                uint64_t key_in_hand = key;
                if (!place(key_in_hand)) {
                    all_placed = false;
                    break;
                }
            }
            if (all_placed) return;
        }
    }

    void grow() {
        const std::vector<uint64_t> keys = collect_keys();
        ++grows_;
        table_size_ *= 2;
        max_keys_ *= 2;
        table1_.assign(table_size_, kEmptyKey);
        table2_.assign(table_size_, kEmptyKey);
        update_max_loop_rounds();
        rebuild(keys);
    }

    double load_factor_;
    std::mt19937_64 rng_;
    UniversalHash hash1_, hash2_;
    std::vector<uint64_t> table1_, table2_;
    size_t table_size_ = 1;
    size_t max_keys_ = 0;
    size_t max_loop_rounds_ = 16;
    size_t size_ = 0;
    uint64_t kicks_ = 0;
    uint64_t rehashes_ = 0;
    uint64_t grows_ = 0;
};

}  // namespace nasp
