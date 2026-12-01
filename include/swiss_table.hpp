#pragma once
// Swiss Table (Google Abseil, 2017; ugrađeni map u Go-u od verzije 1.24, 2025).
//
// Otvoreno adresiranje s jednim kontrolnim bajtom po mjestu: 0x80 je prazno mjesto, a vrijednost
// 0x00–0x7F je zauzeto mjesto i ujedno 7-bitni otisak ključa (u literaturi H2). Mjesta su grupisana
// po 8, a grupa drži 8 kontrolnih bajtova i 8 ključeva jedan do drugog u memoriji (72 bajta), kao u
// Go-u. Kontrolni bajtovi se čitaju kao jedna 64-bitna riječ i porede s otiskom bitovskim
// operacijama, bez SIMD instrukcija, pa je kod isti na ARM-u i na x86.
//
// Iz iste univerzalne funkcije h = (a·k + b) mod p uzimamo otisak h & 0x7F i početnu grupu
// (h >> 7) mod G (u literaturi H1), gdje je G broj grupa.
//
// Pretraga obilazi grupe trouglastim nizom g, g+1, g+3, g+6, ... (mod G), kao Abseil i Go, i staje na
// prvoj grupi koja ima prazno mjesto. Abseil i Go drže G kao stepen dvojke, pa taj niz obiđe sve
// grupe. Ovdje se G bira tačno prema zadanom α, pa niz nakon G koraka prelazi u linearni, da bi se
// prazno mjesto uvijek našlo. Brisanje nije potrebno za eksperiment, pa nema ni "deleted" stanja.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <random>
#include <stdexcept>
#include <vector>

#include "universal_hash.hpp"

static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "SwissTable pretpostavlja little-endian procesor");

namespace nasp {

class SwissTable {
public:
    static constexpr size_t kGroupSize = 8;
    static constexpr double kMaxLoadFactor = 0.875;  // 7/8, kao u Abseil-u i Go-u

    SwissTable(size_t expected_keys, double load_factor, uint64_t seed) {
        if (!(load_factor > 0 && load_factor < 1))
            throw std::invalid_argument("SwissTable: faktor popunjenosti mora biti u (0, 1)");
        std::mt19937_64 rng(seed);
        hash_ = UniversalHash(1, rng);  // veličina nije bitna, koristi se samo full_hash()
        const size_t group_count =
            std::max<size_t>(1, size_t(std::ceil(double(expected_keys) / (load_factor * double(kGroupSize)))));
        groups_.assign(group_count, Group{});
        max_keys_ = std::max(expected_keys,
                             size_t(std::floor(double(capacity()) * std::max(load_factor, kMaxLoadFactor))));
    }

    bool contains(uint64_t key) const {
        const uint64_t hash = hash_.full_hash(key);
        const uint64_t fingerprint_pattern = kOnesInEveryByte * (hash & 0x7F);
        for (ProbeSequence probe(hash, groups_.size());; probe.next()) {
            const Group& group = groups_[probe.group];
            const uint64_t control_word = load_control_word(group);
            for (uint64_t matches = match_fingerprint(control_word, fingerprint_pattern); matches != 0;
                 matches &= matches - 1)
                if (group.keys[lowest_set_byte(matches)] == key) return true;
            if (control_word & kHighBitInEveryByte) return false;  // grupa ima prazno mjesto, pa ključa nema
        }
    }

    // Jedan prolaz: traži se duplikat i usput nalazi prva grupa s praznim mjestom. Bez brisanja je ključ
    // uvijek najkasnije u toj grupi. Tabela raste tek kad se umeće novi ključ, pa odbijeni duplikat
    // ništa ne mijenja.
    bool insert(uint64_t key) {
        const uint64_t hash = hash_.full_hash(key);
        const uint8_t fingerprint = uint8_t(hash & 0x7F);
        const uint64_t fingerprint_pattern = kOnesInEveryByte * fingerprint;
        for (ProbeSequence probe(hash, groups_.size());; probe.next()) {
            Group& group = groups_[probe.group];
            const uint64_t control_word = load_control_word(group);
            for (uint64_t matches = match_fingerprint(control_word, fingerprint_pattern); matches != 0;
                 matches &= matches - 1)
                if (group.keys[lowest_set_byte(matches)] == key) return false;
            if (const uint64_t empty_slots = control_word & kHighBitInEveryByte) {
                if (size_ + 1 > max_keys_) {
                    grow();  // `group` više ne važi, ključ se smješta u novu tabelu
                    place_new_key(key, hash);
                } else {
                    const unsigned slot = lowest_set_byte(empty_slots);
                    group.control[slot] = fingerprint;
                    group.keys[slot] = key;
                }
                ++size_;
                return true;
            }
        }
    }

    size_t size() const { return size_; }
    size_t capacity() const { return groups_.size() * kGroupSize; }
    size_t group_count() const { return groups_.size(); }
    size_t memory_bytes() const { return groups_.size() * sizeof(Group); }
    uint64_t grows() const { return grows_; }

    // Dužina ispitivanja ključa: broj grupa koje pretraga obiđe dok ga ne nađe (1 = početna grupa).
    struct ProbeStats {
        double average = 0;
        size_t max = 0;
    };
    ProbeStats probe_stats() const {
        ProbeStats stats;
        uint64_t total_length = 0;
        for (size_t group = 0; group < groups_.size(); ++group) {
            for (size_t slot = 0; slot < kGroupSize; ++slot) {
                if (groups_[group].control[slot] & kEmptyControl) continue;
                size_t length = 1;
                for (ProbeSequence probe(hash_.full_hash(groups_[group].keys[slot]), groups_.size());
                     probe.group != group; probe.next())
                    ++length;
                total_length += length;
                stats.max = std::max(stats.max, length);
            }
        }
        if (size_ > 0) stats.average = double(total_length) / double(size_);
        return stats;
    }

private:
    static constexpr uint8_t kEmptyControl = 0x80;
    static constexpr uint64_t kOnesInEveryByte = 0x0101010101010101ULL;
    static constexpr uint64_t kHighBitInEveryByte = 0x8080808080808080ULL;

    struct Group {
        uint8_t control[kGroupSize];
        uint64_t keys[kGroupSize];
        Group() {
            std::memset(control, kEmptyControl, sizeof(control));
            std::fill(keys, keys + kGroupSize, kEmptyKey);
        }
    };
    static_assert(sizeof(Group) == 72, "grupa treba biti 8 kontrolnih bajtova + 8 ključeva");

    struct ProbeSequence {
        ProbeSequence(uint64_t hash, size_t total_groups)
            : group(size_t((hash >> 7) % total_groups)), total_groups(total_groups) {}
        void next() {
            ++step;
            group += step <= total_groups ? step : 1;  // group + step < 2·total_groups
            if (group >= total_groups) group -= total_groups;
        }
        size_t group;
        size_t total_groups;
        size_t step = 0;
    };

    static uint64_t load_control_word(const Group& group) {
        uint64_t word;
        std::memcpy(&word, group.control, sizeof(word));
        return word;
    }

    // Najviši bit je postavljen za svaki bajt jednak otisku. Moguće su rijetke lažne podudarnosti
    // (posuđivanje iz nižeg bajta), ali ne i promašene; ključ se ionako poredi. Prazna mjesta (0x80)
    // se nikad ne podudaraju, jer ~diff briše njihov najviši bit.
    static uint64_t match_fingerprint(uint64_t control_word, uint64_t fingerprint_pattern) {
        const uint64_t diff = control_word ^ fingerprint_pattern;
        return (diff - kOnesInEveryByte) & ~diff & kHighBitInEveryByte;
    }

    static unsigned lowest_set_byte(uint64_t mask) { return unsigned(__builtin_ctzll(mask)) >> 3; }

    // Za ključ za koji se zna da nije u tabeli: prvo prazno mjesto na nizu ispitivanja.
    void place_new_key(uint64_t key, uint64_t hash) {
        for (ProbeSequence probe(hash, groups_.size());; probe.next()) {
            Group& group = groups_[probe.group];
            if (const uint64_t empty_slots = load_control_word(group) & kHighBitInEveryByte) {
                const unsigned slot = lowest_set_byte(empty_slots);
                group.control[slot] = uint8_t(hash & 0x7F);
                group.keys[slot] = key;
                return;
            }
        }
    }

    void grow() {
        std::vector<Group> old_groups;
        old_groups.swap(groups_);
        groups_.assign(old_groups.size() * 2, Group{});
        max_keys_ *= 2;
        ++grows_;
        for (const Group& old_group : old_groups)
            for (size_t slot = 0; slot < kGroupSize; ++slot)
                if (!(old_group.control[slot] & kEmptyControl))
                    place_new_key(old_group.keys[slot], hash_.full_hash(old_group.keys[slot]));
    }

    UniversalHash hash_;
    std::vector<Group> groups_;
    size_t max_keys_ = 0;
    size_t size_ = 0;
    uint64_t grows_ = 0;
};

}  // namespace nasp
