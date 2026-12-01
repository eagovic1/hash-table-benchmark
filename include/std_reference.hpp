#pragma once
// std::unordered_set kao dodatna tačka poređenja. Dobija istu univerzalnu funkciju (vraćamo
// (a·k + b) mod p, a tabela sama radi "mod broj kanti"), pa se razlikuje samo struktura. Memorija se
// mjeri alokatorom koji broji tražene bajtove, bez režije malloc-a.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <new>
#include <random>
#include <unordered_set>

#include "universal_hash.hpp"

namespace nasp {

template <class T>
struct CountingAllocator {
    using value_type = T;

    explicit CountingAllocator(size_t* allocated_bytes) noexcept : allocated_bytes(allocated_bytes) {}
    template <class U>
    CountingAllocator(const CountingAllocator<U>& other) noexcept : allocated_bytes(other.allocated_bytes) {}

    T* allocate(size_t count) {
        *allocated_bytes += count * sizeof(T);
        return static_cast<T*>(::operator new(count * sizeof(T)));
    }
    void deallocate(T* pointer, size_t count) noexcept {
        *allocated_bytes -= count * sizeof(T);
        ::operator delete(pointer);
    }

    template <class U>
    bool operator==(const CountingAllocator<U>& other) const noexcept { return allocated_bytes == other.allocated_bytes; }
    template <class U>
    bool operator!=(const CountingAllocator<U>& other) const noexcept { return allocated_bytes != other.allocated_bytes; }

    size_t* allocated_bytes;
};

struct UniversalHasher {
    UniversalHash hash;
    size_t operator()(uint64_t key) const noexcept { return size_t(hash.full_hash(key)); }
};

class StdUnorderedSet {
public:
    StdUnorderedSet(size_t expected_keys, uint64_t seed)
        : allocated_bytes_(new size_t(0)),
          set_(0, make_hasher(seed), std::equal_to<uint64_t>(), CountingAllocator<uint64_t>(allocated_bytes_.get())) {
        set_.reserve(expected_keys);  // kao kod ostalih tabela: veličina unaprijed, bez rehasha pri umetanju
    }
    StdUnorderedSet(const StdUnorderedSet&) = delete;
    StdUnorderedSet& operator=(const StdUnorderedSet&) = delete;

    bool insert(uint64_t key) { return set_.insert(key).second; }
    bool contains(uint64_t key) const { return set_.find(key) != set_.end(); }
    size_t size() const { return set_.size(); }
    size_t memory_bytes() const { return *allocated_bytes_; }

private:
    static UniversalHasher make_hasher(uint64_t seed) {
        std::mt19937_64 rng(seed);
        return UniversalHasher{UniversalHash(1, rng)};
    }

    std::unique_ptr<size_t> allocated_bytes_;
    std::unordered_set<uint64_t, UniversalHasher, std::equal_to<uint64_t>, CountingAllocator<uint64_t>> set_;
};

}  // namespace nasp
