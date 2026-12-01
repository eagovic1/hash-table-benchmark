// Provjera ispravnosti: svaka tabela mora davati iste odgovore kao std::unordered_set sa
// standardnom heš funkcijom, dakle potpuno nezavisno od naše implementacije univerzalnog heširanja.

#include <cinttypes>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "chaining.hpp"
#include "cuckoo.hpp"
#include "fks.hpp"
#include "keys.hpp"
#include "std_reference.hpp"
#include "swiss_table.hpp"
#include "universal_hash.hpp"

using namespace nasp;
using Oracle = std::unordered_set<uint64_t>;

static size_t g_check_count = 0;
static size_t g_failure_count = 0;
static size_t g_query_count = 0;

#define CHECK(condition, ...)                                                                  \
    do {                                                                                       \
        ++g_check_count;                                                                       \
        if (!(condition)) {                                                                    \
            if (++g_failure_count <= 30) {                                                     \
                std::fprintf(stderr, "GREŠKA %s:%d (%s): ", __FILE__, __LINE__, #condition); \
                std::fprintf(stderr, __VA_ARGS__);                                             \
                std::fprintf(stderr, "\n");                                                    \
            }                                                                                  \
        }                                                                                      \
    } while (0)

static const std::vector<double> kChainingLoadFactors = {0.5, 1.0, 2.0, 4.0};
static const std::vector<double> kCuckooLoadFactors = {0.1, 0.2, 0.3, 0.4, 0.45, 0.49};
static const std::vector<double> kSwissLoadFactors = {0.5, 0.75, 0.875};

template <class Table>
static void verify(const std::string& name, const Table& table, const Workload& workload, const Oracle& oracle) {
    CHECK(table.size() == oracle.size(), "%s: size %zu, očekivano %zu", name.c_str(), table.size(), oracle.size());
    size_t wrong_answers = 0;
    for (uint64_t key : workload.keys) wrong_answers += !table.contains(key);
    for (uint64_t key : workload.hit_queries) wrong_answers += !table.contains(key);
    for (uint64_t key : workload.miss_queries) wrong_answers += table.contains(key) != (oracle.count(key) != 0);
    g_query_count += workload.keys.size() + workload.hit_queries.size() + workload.miss_queries.size();
    CHECK(wrong_answers == 0, "%s: %zu pogrešnih odgovora", name.c_str(), wrong_answers);
}

template <class Table, class... ConstructorArgs>
static void test_dynamic(const std::string& name, const Workload& workload, const Oracle& oracle,
                         ConstructorArgs&&... constructor_args) {
    Table table(std::forward<ConstructorArgs>(constructor_args)...);
    size_t rejected_new_keys = 0;
    for (uint64_t key : workload.keys) rejected_new_keys += !table.insert(key);
    CHECK(rejected_new_keys == 0, "%s: %zu novih ključeva nije umetnuto", name.c_str(), rejected_new_keys);
    if (!workload.keys.empty()) {
        CHECK(!table.insert(workload.keys.front()), "%s: duplikat je umetnut", name.c_str());
        CHECK(!table.insert(workload.keys.back()), "%s: duplikat je umetnut", name.c_str());
    }
    verify(name, table, workload, oracle);
}

static void test_fks(const std::string& name, const Workload& workload, const Oracle& oracle, uint64_t seed) {
    FKSPerfectHashing table(seed);
    table.build(workload.keys);
    verify(name, table, workload, oracle);
    CHECK(table.second_level_slots() <= 4 * workload.keys.size(), "%s: Σ n_j² = %zu > 4n", name.c_str(),
          table.second_level_slots());
}

static void test_all_tables(const std::string& label, const Workload& workload, uint64_t seed) {
    const Oracle oracle(workload.keys.begin(), workload.keys.end());
    CHECK(oracle.size() == workload.keys.size(), "%s: generisani ključevi nisu različiti", label.c_str());
    const size_t key_count = workload.keys.size();
    for (double load_factor : kChainingLoadFactors)
        test_dynamic<UniversalChaining>(label + " chaining a=" + std::to_string(load_factor), workload, oracle,
                                        key_count, load_factor, seed);
    for (double load_factor : kCuckooLoadFactors)
        test_dynamic<CuckooHashing>(label + " cuckoo a=" + std::to_string(load_factor), workload, oracle, key_count,
                                    load_factor, seed);
    for (double load_factor : kSwissLoadFactors)
        test_dynamic<SwissTable>(label + " swiss a=" + std::to_string(load_factor), workload, oracle, key_count,
                                 load_factor, seed);
    test_dynamic<StdUnorderedSet>(label + " std", workload, oracle, key_count, seed);
    test_fks(label + " fks", workload, oracle, seed);
}

static void test_mod_prime() {
    std::mt19937_64 rng(42);
    size_t mismatches = 0;
    for (int i = 0; i < 2000000; ++i) {
        const uint128 value = (uint128(rng() >> 5) << 64) | rng();  // value < 2^123
        mismatches += mod_prime(value) != uint64_t(value % kPrime);
    }
    const uint128 edge_values[] = {0,
                                   1,
                                   kPrime - 1,
                                   kPrime,
                                   kPrime + 1,
                                   uint128(2) * kPrime,
                                   uint128(kPrime - 1) * (kPrime - 1) + (kPrime - 1),
                                   (uint128(1) << 123) - 1};
    for (uint128 value : edge_values) mismatches += mod_prime(value) != uint64_t(value % kPrime);
    CHECK(mismatches == 0, "mod_prime: %zu pogrešnih rezultata", mismatches);

    UniversalHash hash(1000, rng);
    size_t out_of_range = 0;
    for (int i = 0; i < 100000; ++i) out_of_range += hash.index(random_key(rng)) >= 1000;
    CHECK(out_of_range == 0, "UniversalHash: %zu indeksa van [0, m)", out_of_range);
}

static void test_workload() {
    const Workload first = make_workload(Distribution::Uniform, 50000, 20000, 7);
    const Workload second = make_workload(Distribution::Uniform, 50000, 20000, 7);
    CHECK(first.keys == second.keys && first.miss_queries == second.miss_queries &&
              first.hit_queries == second.hit_queries,
          "isti seed mora dati iste ključeve");
    const Oracle key_set(first.keys.begin(), first.keys.end());
    size_t misses_in_key_set = 0, keys_out_of_range = 0;
    for (uint64_t key : first.miss_queries) misses_in_key_set += key_set.count(key);
    for (uint64_t key : first.keys) keys_out_of_range += key > kMaxKey;
    CHECK(misses_in_key_set == 0, "%zu promašaja je u skupu ključeva", misses_in_key_set);
    CHECK(keys_out_of_range == 0, "%zu ključeva je van [0, p − 1]", keys_out_of_range);
}

static void test_extreme_keys() {
    Workload workload;
    workload.keys = {0, 1, kMaxKey, kMaxKey - 1, uint64_t(1) << 60, (uint64_t(1) << 32) + 5};
    workload.hit_queries = workload.keys;
    workload.miss_queries = {2, 3, kMaxKey - 2, uint64_t(1) << 59};
    test_all_tables("ekstremni ključevi", workload, 11);
}

static void test_growth() {
    const Workload workload = make_workload(Distribution::Uniform, 50000, 10000, 99);
    const Oracle oracle(workload.keys.begin(), workload.keys.end());

    SwissTable swiss(1, 0.875, 5);
    for (uint64_t key : workload.keys) swiss.insert(key);
    CHECK(swiss.grows() > 0, "swiss: tabela nije rasla");
    verify("swiss rast", swiss, workload, oracle);

    CuckooHashing cuckoo(1, 0.45, 5);
    for (uint64_t key : workload.keys) cuckoo.insert(key);
    CHECK(cuckoo.grows() > 0, "cuckoo: tabela nije rasla");
    verify("cuckoo rast", cuckoo, workload, oracle);

    // Chaining ne raste: s jednim mjestom sve ide u jednu listu, ali odgovori moraju ostati tačni.
    const Workload small_workload = make_workload(Distribution::Uniform, 3000, 3000, 98);
    const Oracle small_oracle(small_workload.keys.begin(), small_workload.keys.end());
    UniversalChaining chaining(1, 1.0, 5);
    for (uint64_t key : small_workload.keys) chaining.insert(key);
    CHECK(chaining.longest_chain() == small_workload.keys.size(), "chaining: očekivana jedna lista");
    verify("chaining jedna lista", chaining, small_workload, small_oracle);
}

static void test_fks_rejects_duplicates() {
    // Ključ dvaput pada na 2. nivou, a ključ 100 puta već na 1. nivou.
    std::vector<uint64_t> key_repeated_100_times(100, 5);
    for (uint64_t key = 10; key < 20; ++key) key_repeated_100_times.push_back(key);
    for (const std::vector<uint64_t>& keys : {std::vector<uint64_t>{5, 7, 5}, key_repeated_100_times}) {
        bool rejected = false;
        try {
            FKSPerfectHashing fks(1);
            fks.build(keys);
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        CHECK(rejected, "FKS mora odbiti ključeve koji se ponavljaju (%zu ključeva)", keys.size());
    }
}

static void test_tables_built_for_zero_keys() {
    const Workload workload = make_workload(Distribution::Uniform, 2000, 2000, 77);
    const Oracle oracle(workload.keys.begin(), workload.keys.end());
    test_dynamic<UniversalChaining>("chaining za 0 ključeva", workload, oracle, size_t(0), 1.0, 9);
    test_dynamic<CuckooHashing>("cuckoo za 0 ključeva", workload, oracle, size_t(0), 0.45, 9);
    test_dynamic<SwissTable>("swiss za 0 ključeva", workload, oracle, size_t(0), 0.875, 9);
    test_dynamic<StdUnorderedSet>("std za 0 ključeva", workload, oracle, size_t(0), 9);
    CuckooHashing cuckoo(0, 0.45, 9);
    for (uint64_t key : workload.keys) cuckoo.insert(key);
    CHECK(cuckoo.memory_bytes() <= 64 * workload.keys.size(), "cuckoo za 0 ključeva: %zu B za %zu ključeva",
          cuckoo.memory_bytes(), workload.keys.size());
}

static void test_swiss_grows_only_for_new_keys() {
    SwissTable table(7, 0.875, 3);  // jedna grupa, rast nakon 7 ključeva
    for (uint64_t key = 1; key <= 7; ++key) table.insert(key);
    const size_t groups_before = table.group_count();
    CHECK(!table.insert(3), "swiss: duplikat je umetnut");
    CHECK(table.group_count() == groups_before, "swiss: odbijeni duplikat je povećao tabelu");
    CHECK(table.insert(8) && table.group_count() > groups_before, "swiss: tabela nije rasla za novi ključ");
    size_t found = 0;
    for (uint64_t key = 1; key <= 8; ++key) found += table.contains(key);
    CHECK(found == 8 && !table.contains(9), "swiss: pogrešni odgovori nakon rasta");
}

int main() {
    test_mod_prime();
    test_workload();
    test_extreme_keys();
    test_growth();
    test_fks_rejects_duplicates();
    test_tables_built_for_zero_keys();
    test_swiss_grows_only_for_new_keys();

    const size_t key_counts[] = {0, 1, 2, 3, 7, 8, 9, 100, 1000, 100000};
    for (Distribution distribution : {Distribution::Uniform, Distribution::Dense}) {
        const std::string name = to_string(distribution);
        for (size_t key_count : key_counts) {
            for (uint64_t seed = 1; seed <= 3; ++seed) {
                const Workload workload = make_workload(distribution, key_count, 20000, seed * 7919 + key_count);
                test_all_tables(name + " n=" + std::to_string(key_count), workload, seed);
            }
        }
        const Workload large_workload = make_workload(distribution, 1000000, 200000, 2026);
        test_all_tables(name + " n=1000000", large_workload, 2026);
        std::printf("  %s: gotovo\n", name.c_str());
    }

    std::printf("Provjera ispravnosti: %zu provjera, %zu upita uporedeno sa std::unordered_set, %zu grešaka\n",
                g_check_count, g_query_count, g_failure_count);
    if (g_failure_count != 0) {
        std::printf("NEUSPJEH\n");
        return 1;
    }
    std::printf("SVE OK\n");
    return 0;
}
