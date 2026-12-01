#pragma once
// Universal Chaining (CLRS, pogl. 11.2–11.3): svako mjesto tabele čuva povezanu listu ključeva,
// a broj mjesta je ⌈n / α⌉.
//
// Čvorovi dolaze iz unaprijed alociranih blokova, da mjerenje ne zavisi od brzine malloc-a.
// Liste su i dalje rasute po memoriji, jer povezuju čvorove umetnute u različito vrijeme.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

#include "universal_hash.hpp"

namespace nasp {

class UniversalChaining {
public:
    UniversalChaining(size_t expected_keys, double load_factor, uint64_t seed) {
        if (!(load_factor > 0)) throw std::invalid_argument("Chaining: faktor popunjenosti mora biti > 0");
        const size_t bucket_count = std::max<size_t>(1, size_t(std::ceil(double(expected_keys) / load_factor)));
        std::mt19937_64 rng(seed);
        hash_ = UniversalHash(bucket_count, rng);
        list_heads_.assign(bucket_count, nullptr);
        add_node_block(std::max<size_t>(expected_keys, 64));
    }

    // Kao std::unordered_set: duplikat se ne umeće, pa umetanje prvo prođe kroz listu.
    bool insert(uint64_t key) {
        Node*& head = list_heads_[hash_.index(key)];
        for (const Node* node = head; node != nullptr; node = node->next)
            if (node->key == key) return false;
        Node* new_node = allocate_node();
        new_node->key = key;
        new_node->next = head;
        head = new_node;
        ++size_;
        return true;
    }

    bool contains(uint64_t key) const {
        for (const Node* node = list_heads_[hash_.index(key)]; node != nullptr; node = node->next)
            if (node->key == key) return true;
        return false;
    }

    size_t size() const { return size_; }

    // Pokazivači na liste i čvorovi koji su u upotrebi, bez neiskorištenog dijela blokova.
    size_t memory_bytes() const { return list_heads_.size() * sizeof(Node*) + size_ * sizeof(Node); }

    size_t longest_chain() const {
        size_t longest = 0;
        for (const Node* head : list_heads_) {
            size_t length = 0;
            for (const Node* node = head; node != nullptr; node = node->next) ++length;
            longest = std::max(longest, length);
        }
        return longest;
    }

private:
    struct Node {
        uint64_t key;
        Node* next;
    };

    void add_node_block(size_t capacity) {
        // "()" nulira memoriju, pa se stranice dodirnu odmah, a ne tokom mjerenja umetanja.
        node_blocks_.emplace_back(new Node[capacity]());
        block_capacity_ = capacity;
        used_in_block_ = 0;
    }

    Node* allocate_node() {
        if (used_in_block_ == block_capacity_) add_node_block(block_capacity_);
        return &node_blocks_.back()[used_in_block_++];
    }

    UniversalHash hash_;
    std::vector<Node*> list_heads_;
    std::vector<std::unique_ptr<Node[]>> node_blocks_;
    size_t block_capacity_ = 0;
    size_t used_in_block_ = 0;
    size_t size_ = 0;
};

}  // namespace nasp
