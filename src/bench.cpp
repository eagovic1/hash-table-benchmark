// Program za mjerenje: vrijeme umetanja i pretrage te zauzeće memorije, rezultati u CSV.
//
//   ./build/bench [--n 1000,10000,100000,1000000] [--dist uniform,dense] [--seeds 5]
//                 [--queries 1000000] [--algos chaining,fks,cuckoo,swiss,std]
//                 [--min-ops 1000000] [--out results/lv3.csv] [--quick]
//
// Za svaku kombinaciju (raspodjela, n, seed) sve tabele dobijaju iste ključeve i upite. Umetanje se
// ponavlja na novoj tabeli dok ukupno ne bude bar --min-ops umetanja, jer je za malo n jedno mjerenje
// prekratko za sat. Pretrage se mjere jednom, na tabeli iz zadnjeg ponavljanja.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <sys/utsname.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <pthread.h>
#include <sys/sysctl.h>
#endif

#include "chaining.hpp"
#include "cuckoo.hpp"
#include "fks.hpp"
#include "keys.hpp"
#include "std_reference.hpp"
#include "swiss_table.hpp"

#ifndef BUILD_FLAGS
#define BUILD_FLAGS "nepoznato"
#endif

using namespace nasp;
using Clock = std::chrono::steady_clock;

namespace {

struct Options {
    std::vector<size_t> key_counts = {1000, 10000, 100000, 1000000};
    std::vector<Distribution> distributions = {Distribution::Uniform, Distribution::Dense};
    int seed_count = 5;
    size_t query_count = 1000000;
    size_t min_inserts = 1000000;
    std::vector<std::string> algorithms = {"chaining", "fks", "cuckoo", "swiss", "std"};
    std::string csv_path = "results/lv3.csv";
};

// Iz izvještaja; za Swiss Table od 0,5 do njene gornje granice 7/8.
const std::vector<double> kChainingLoadFactors = {0.5, 1.0, 2.0, 4.0};
const std::vector<double> kCuckooLoadFactors = {0.1, 0.2, 0.3, 0.4, 0.45, 0.49};
const std::vector<double> kSwissLoadFactors = {0.5, 0.75, 0.875};

struct Row {
    std::string algorithm;
    Distribution distribution = Distribution::Uniform;
    size_t key_count = 0;
    std::string load_factor;  // prazno za FKS
    int seed = 0;
    size_t repetitions = 1;
    std::string status = "ok";  // ok, slow (sporo jezgro), error (pogrešan odgovor), failed (izuzetak)
    double insert_ns = 0;       // samo petlja umetanja, po ključu; < 0 kod FKS-a, koji nema umetanje
    double build_ns = 0;        // izgradnja od nule (konstrukcija + umetanja), po ključu
    double build_ms = 0;        // izgradnja od nule, ukupno
    double hit_ns = 0;
    double miss_ns = 0;
    size_t memory_bytes = 0;
    // Metrike pojedinih algoritama; prazne kod ostalih.
    std::string max_chain, fks_level1_attempts, fks_attempts_total, fks_attempts_max, fks_attempts_avg;
    std::string cuckoo_kicks, cuckoo_rehashes, swiss_probe_avg, swiss_probe_max;
};

const char* kCsvHeader =
    "algorithm,distribution,n,alpha,seed,reps,status,insert_ns,build_ns,build_ms,hit_ns,miss_ns,memory_bytes,"
    "bytes_per_key,max_chain,fks_level1_attempts,fks_attempts_total,fks_attempts_max,fks_attempts_avg,"
    "cuckoo_kicks,cuckoo_rehashes,swiss_probe_avg,swiss_probe_max";

std::string format_number(double value, int decimals = 3) {
    char text[64];
    std::snprintf(text, sizeof(text), "%.*f", decimals, value);
    return text;
}

std::string format_load_factor(double load_factor) {
    std::ostringstream text;
    text << load_factor;
    return text.str();
}

void write_csv_row(std::ofstream& csv, const Row& row) {
    const double bytes_per_key = row.key_count ? double(row.memory_bytes) / double(row.key_count) : 0.0;
    csv << row.algorithm << ',' << to_string(row.distribution) << ',' << row.key_count << ',' << row.load_factor
        << ',' << row.seed << ',' << row.repetitions << ',' << row.status << ','
        << (row.insert_ns >= 0 ? format_number(row.insert_ns) : "") << ',' << format_number(row.build_ns) << ','
        << format_number(row.build_ms, 4) << ',' << format_number(row.hit_ns) << ',' << format_number(row.miss_ns)
        << ',' << row.memory_bytes << ',' << format_number(bytes_per_key, 2) << ',' << row.max_chain << ','
        << row.fks_level1_attempts << ',' << row.fks_attempts_total << ',' << row.fks_attempts_max << ','
        << row.fks_attempts_avg << ',' << row.cuckoo_kicks << ',' << row.cuckoo_rehashes << ','
        << row.swiss_probe_avg << ',' << row.swiss_probe_max << '\n';
    csv.flush();
}

// Za izvođenje nezavisnih seed-ova (za ključeve i za heš funkcije) iz jednog broja.
uint64_t splitmix64(uint64_t value) {
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31);
}

double nanoseconds_between(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration<double, std::nano>(end - start).count();
}

template <class Table>
std::pair<double, size_t> time_lookups(const Table& table, const std::vector<uint64_t>& queries) {
    size_t found = 0;
    const auto start = Clock::now();
    for (uint64_t key : queries) found += table.contains(key);
    const auto end = Clock::now();
    const double ns_per_query = queries.empty() ? 0.0 : nanoseconds_between(start, end) / double(queries.size());
    return {ns_per_query, found};
}

template <class Table>
void measure_lookups_and_memory(Row& row, const Table& table, const Workload& workload) {
    const auto [hit_ns, hits_found] = time_lookups(table, workload.hit_queries);
    const auto [miss_ns, misses_found] = time_lookups(table, workload.miss_queries);
    row.hit_ns = hit_ns;
    row.miss_ns = miss_ns;
    row.memory_bytes = table.memory_bytes();
    // Usput i provjera ispravnosti: svi pogoci moraju biti nađeni, nijedan promašaj.
    if (table.size() != workload.keys.size() || hits_found != workload.hit_queries.size() || misses_found != 0)
        row.status = "error";
}

// Zadnje ponavljanje koristi osnovni seed (ta tabela se poslije mjeri u pretragama), a ranija druge
// funkcije iz familije. Kad bi svako ponavljanje umetalo iste ključeve istim redom s istom funkcijom,
// procesor bi naučio taj niz i vremena za malo n bila bi i do 5× kraća.
uint64_t repetition_seed(uint64_t table_seed, size_t repetition, size_t repetition_count) {
    return repetition + 1 == repetition_count
               ? table_seed
               : splitmix64(table_seed ^ (uint64_t(repetition + 1) * 0x2545F4914F6CDD1DULL));
}

// Umetanje je samo petlja umetanja u tabelu unaprijed zadane veličine. Izgradnja od nule uključuje i
// konstrukciju (alokaciju i inicijalizaciju), pa je direktno uporediva s izgradnjom FKS-a.
template <class MakeTable, class RecordStats>
void measure_dynamic_table(Row& row, const Workload& workload, uint64_t table_seed, MakeTable make_table,
                           RecordStats record_stats) {
    double insert_ns_total = 0;
    double build_ns_total = 0;
    decltype(make_table(table_seed)) table;
    for (size_t repetition = 0; repetition < row.repetitions; ++repetition) {
        table.reset();  // uništavanje prethodne tabele nije u mjerenju
        const auto start = Clock::now();
        table = make_table(repetition_seed(table_seed, repetition, row.repetitions));
        const auto constructed = Clock::now();
        for (uint64_t key : workload.keys) table->insert(key);
        const auto inserted = Clock::now();
        insert_ns_total += nanoseconds_between(constructed, inserted);
        build_ns_total += nanoseconds_between(start, inserted);
    }
    const double repetitions = double(row.repetitions);
    row.insert_ns = insert_ns_total / (repetitions * double(workload.keys.size()));
    row.build_ns = build_ns_total / (repetitions * double(workload.keys.size()));
    row.build_ms = build_ns_total / repetitions / 1e6;
    measure_lookups_and_memory(row, *table, workload);
    record_stats(*table, row);
}

void measure_fks(Row& row, const Workload& workload, uint64_t table_seed) {
    double build_ns_total = 0;
    std::unique_ptr<FKSPerfectHashing> table;
    for (size_t repetition = 0; repetition < row.repetitions; ++repetition) {
        table.reset();
        const auto start = Clock::now();
        table = std::make_unique<FKSPerfectHashing>(repetition_seed(table_seed, repetition, row.repetitions));
        table->build(workload.keys);
        const auto built = Clock::now();
        build_ns_total += nanoseconds_between(start, built);
    }
    row.insert_ns = -1;
    row.build_ns = build_ns_total / (double(row.repetitions) * double(workload.keys.size()));
    row.build_ms = build_ns_total / double(row.repetitions) / 1e6;
    measure_lookups_and_memory(row, *table, workload);
    row.fks_level1_attempts = std::to_string(table->first_level_attempts());
    row.fks_attempts_total = std::to_string(table->second_level_attempts_total());
    row.fks_attempts_max = std::to_string(table->second_level_attempts_max());
    if (table->nonempty_buckets() > 0)
        row.fks_attempts_avg =
            format_number(double(table->second_level_attempts_total()) / double(table->nonempty_buckets()), 4);
}

std::vector<Row> measure_algorithm(const std::string& algorithm, Distribution distribution, size_t key_count,
                                   int seed, size_t repetitions, const Workload& workload, uint64_t table_seed) {
    std::vector<Row> rows;
    auto new_row = [&](double load_factor, bool has_load_factor) {
        Row row;
        row.algorithm = algorithm;
        row.distribution = distribution;
        row.key_count = key_count;
        row.load_factor = has_load_factor ? format_load_factor(load_factor) : "";
        row.seed = seed;
        row.repetitions = repetitions;
        return row;
    };
    auto measure_safely = [&](Row row, auto measure) {
        try {
            measure(row);
        } catch (const std::exception& error) {
            row.status = "failed";
            std::fprintf(stderr, "  ! %s alpha=%s: %s\n", algorithm.c_str(), row.load_factor.c_str(), error.what());
        }
        rows.push_back(row);
    };

    if (algorithm == "chaining") {
        for (double load_factor : kChainingLoadFactors)
            measure_safely(new_row(load_factor, true), [&](Row& row) {
                measure_dynamic_table(
                    row, workload, table_seed,
                    [&](uint64_t hash_seed) { return std::make_unique<UniversalChaining>(key_count, load_factor, hash_seed); },
                    [](const UniversalChaining& table, Row& result) {
                        result.max_chain = std::to_string(table.longest_chain());
                    });
            });
    } else if (algorithm == "fks") {
        measure_safely(new_row(0, false), [&](Row& row) { measure_fks(row, workload, table_seed); });
    } else if (algorithm == "cuckoo") {
        for (double load_factor : kCuckooLoadFactors)
            measure_safely(new_row(load_factor, true), [&](Row& row) {
                measure_dynamic_table(
                    row, workload, table_seed,
                    [&](uint64_t hash_seed) { return std::make_unique<CuckooHashing>(key_count, load_factor, hash_seed); },
                    [](const CuckooHashing& table, Row& result) {
                        result.cuckoo_kicks = std::to_string(table.kicks());
                        result.cuckoo_rehashes = std::to_string(table.rehashes());
                    });
            });
    } else if (algorithm == "swiss") {
        for (double load_factor : kSwissLoadFactors)
            measure_safely(new_row(load_factor, true), [&](Row& row) {
                measure_dynamic_table(
                    row, workload, table_seed,
                    [&](uint64_t hash_seed) { return std::make_unique<SwissTable>(key_count, load_factor, hash_seed); },
                    [](const SwissTable& table, Row& result) {
                        const SwissTable::ProbeStats probe = table.probe_stats();
                        result.swiss_probe_avg = format_number(probe.average, 4);
                        result.swiss_probe_max = std::to_string(probe.max);
                    });
            });
    } else if (algorithm == "std") {
        measure_safely(new_row(1.0, true), [&](Row& row) {
            measure_dynamic_table(
                row, workload, table_seed,
                [&](uint64_t hash_seed) { return std::make_unique<StdUnorderedSet>(key_count, hash_seed); },
                [](const StdUnorderedSet&, Row&) {});
        });
    } else {
        throw std::invalid_argument("nepoznat algoritam: " + algorithm);
    }
    return rows;
}

// macOS: najviša QoS klasa, da raspoređivač drži nit na brzim jezgrima.
void request_fast_cores() {
#ifdef __APPLE__
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
}

volatile uint64_t g_calibration_sink = 0;

// Lanac zavisnih heširanja mjeri brzinu jezgra, a ne memorije. Na Apple M procesorima je štedljivo
// jezgro 2–4× sporije od brzog, pa se razlika jasno vidi.
double calibration_ns() {
    constexpr uint64_t multiplier = 0x2545F4914F6CDD1DULL % kPrime;
    constexpr uint64_t increment = 0x9E3779B97F4A7C15ULL % kPrime;
    uint64_t value = 12345;
    const auto start = Clock::now();
    for (int i = 0; i < 200000; ++i) value = affine_mod_prime(multiplier, increment, value);
    const auto end = Clock::now();
    g_calibration_sink = g_calibration_sink + value;
    return nanoseconds_between(start, end);
}

// Kad su brza jezgra zauzeta drugim procesima, operativni sistem može prebaciti mjerenje na sporo
// jezgro. Zato se prije svakog bloka čeka da kalibracija bude blizu najbolje viđene, a poslije bloka
// provjerava da je i dalje tako; ako nije, blok se mjeri ponovo. Prag 1,6× namjerno propušta toplotno
// usporavanje laptopa bez ventilatora (oko 1,3×): ono pogađa sve algoritme podjednako, a isprepleteni
// seed-ovi ga raspoređuju ravnomjerno.
struct FastCoreGuard {
    static constexpr double kSlowFactor = 1.6;
    double best_calibration_ns = 1e300;
    size_t wait_count = 0;  // čekanja od po 200 ms
    size_t remeasured_blocks = 0;

    bool on_fast_core() {
        // Najmanja od tri kalibracije, da jedan kratki prekid ne izgleda kao sporo jezgro.
        const double calibration = std::min({calibration_ns(), calibration_ns(), calibration_ns()});
        best_calibration_ns = std::min(best_calibration_ns, calibration);
        return calibration <= kSlowFactor * best_calibration_ns;
    }

    // Vraća false ako brzo jezgro nije dočekano za 5 s.
    bool wait_for_fast_core() {
        for (int attempt = 0; !on_fast_core(); ++attempt) {
            if (attempt == 25) return false;
            ++wait_count;
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        return true;
    }
};

// Oko jedne sekunde rada prije mjerenja, da procesor podigne frekvenciju i da operativni sistem
// prebaci proces na brzo jezgro. Rezultati se odbacuju.
void warm_up(const Options& options, FastCoreGuard& guard) {
    const Workload workload = make_workload(Distribution::Uniform, 100000, 100000, 12345);
    const auto end_time = Clock::now() + std::chrono::seconds(1);
    while (Clock::now() < end_time) {
        for (const std::string& algorithm : options.algorithms)
            measure_algorithm(algorithm, Distribution::Uniform, 100000, 0, 1, workload, 777);
        guard.on_fast_core();
    }
}

std::vector<std::string> split_by_comma(const std::string& text) {
    std::vector<std::string> parts;
    std::stringstream stream(text);
    std::string part;
    while (std::getline(stream, part, ','))
        if (!part.empty()) parts.push_back(part);
    return parts;
}

Options parse_options(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next_value = [&]() -> std::string {
            if (i + 1 >= argc) throw std::invalid_argument("nedostaje vrijednost za " + arg);
            return argv[++i];
        };
        if (arg == "--n") {
            options.key_counts.clear();
            for (const std::string& text : split_by_comma(next_value())) {
                const double key_count = std::stod(text);
                if (!(key_count >= 1)) throw std::invalid_argument("broj ključeva n mora biti bar 1: " + text);
                options.key_counts.push_back(size_t(key_count));
            }
        } else if (arg == "--dist") {
            options.distributions.clear();
            for (const std::string& name : split_by_comma(next_value()))
                options.distributions.push_back(parse_distribution(name));
        } else if (arg == "--seeds") {
            options.seed_count = std::stoi(next_value());
        } else if (arg == "--queries") {
            options.query_count = size_t(std::stod(next_value()));
        } else if (arg == "--min-ops") {
            options.min_inserts = size_t(std::stod(next_value()));
        } else if (arg == "--algos") {
            options.algorithms = split_by_comma(next_value());
        } else if (arg == "--out") {
            options.csv_path = next_value();
        } else if (arg == "--quick") {
            options.key_counts = {1000, 10000, 100000};
            options.seed_count = 2;
            options.query_count = 100000;
            options.min_inserts = 100000;
        } else if (arg == "--help" || arg == "-h") {
            std::printf("vidi komentar na vrhu src/bench.cpp\n");
            std::exit(0);
        } else {
            throw std::invalid_argument("nepoznata opcija: " + arg);
        }
    }
    return options;
}

std::string cpu_name() {
#ifdef __APPLE__
    char name[256];
    size_t length = sizeof(name);
    if (sysctlbyname("machdep.cpu.brand_string", name, &length, nullptr, 0) == 0) return name;
#elif defined(__linux__)
    std::ifstream cpuinfo("/proc/cpuinfo");
    std::string line;
    while (std::getline(cpuinfo, line))
        if (line.rfind("model name", 0) == 0) return line.substr(line.find(':') + 2);
#elif defined(_WIN32)
    if (const char* name = std::getenv("PROCESSOR_IDENTIFIER")) return name;
#endif
    return "nepoznato";
}

// 0 znači da veličina RAM-a nije poznata.
double ram_gib() {
#ifdef __APPLE__
    uint64_t bytes = 0;
    size_t length = sizeof(bytes);
    if (sysctlbyname("hw.memsize", &bytes, &length, nullptr, 0) == 0) return double(bytes) / (1ULL << 30);
    return 0;
#elif !defined(_WIN32)
    return double(sysconf(_SC_PHYS_PAGES)) * double(sysconf(_SC_PAGE_SIZE)) / (1ULL << 30);
#else
    return 0;
#endif
}

std::string os_name() {
#if defined(_WIN32)
    return "Windows";
#else
    utsname system{};
    if (uname(&system) != 0) return "nepoznato";
    return std::string(system.sysname) + ' ' + system.release + ' ' + system.machine;
#endif
}

std::string run_info_path(const Options& options) {
    const size_t extension = options.csv_path.rfind(".csv");
    return (extension == std::string::npos ? options.csv_path : options.csv_path.substr(0, extension)) +
           "_meta.txt";
}

void write_run_info(const Options& options) {
    std::ofstream file(run_info_path(options));
    char date[64];
    const std::time_t now = std::time(nullptr);
    std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
    const double ram = ram_gib();
    file << "datum: " << date << '\n'
         << "procesor: " << cpu_name() << '\n'
         << "RAM: " << (ram > 0 ? format_number(ram, 1) + " GiB" : std::string("nepoznato")) << '\n'
         << "OS: " << os_name() << '\n'
         << "kompajler: " << __VERSION__ << '\n'
         << "zastavice: " << BUILD_FLAGS << '\n'
         << "seed-ovi: " << options.seed_count << ", upita: " << options.query_count << " uspjesnih i "
         << options.query_count << " neuspjesnih, min. umetanja po mjerenju: " << options.min_inserts << '\n'
         << "postupak: 1 s zagrijavanja, seed-ovi isprepleteni kroz cijelo izvodjenje, "
            "provjera brzine jezgra prije i poslije svakog bloka"
#ifdef __APPLE__
         << ", QoS user-interactive"
#endif
         << '\n';
}

}  // namespace

int main(int argc, char** argv) {
    Options options;
    try {
        options = parse_options(argc, argv);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 2;
    }

    std::ofstream csv(options.csv_path);
    if (!csv) {
        std::fprintf(stderr, "ne mogu otvoriti %s\n", options.csv_path.c_str());
        return 2;
    }
    csv << kCsvHeader << '\n';
    write_run_info(options);

    request_fast_cores();
    FastCoreGuard guard;
    warm_up(options, guard);

    constexpr uint64_t kKeysSalt = 0x6b657973;  // "keys"
    constexpr uint64_t kHashSalt = 0x68617368;  // "hash"
    const auto run_start = Clock::now();
    size_t failed_rows = 0;
    size_t slow_rows = 0;
    // Seed-ovi su najvanjska petlja: pet mjerenja iste konfiguracije raspoređeno je kroz cijelo
    // izvođenje, pa kratkotrajno usporenje računara pogodi samo jedno od njih i medijana ga ukloni.
    for (int seed = 1; seed <= options.seed_count; ++seed) {
        for (Distribution distribution : options.distributions) {
            for (size_t key_count : options.key_counts) {
                const size_t repetitions = std::max<size_t>(1, (options.min_inserts + key_count - 1) / key_count);
                const uint64_t block_seed = splitmix64(uint64_t(seed) * 1000003ULL ^
                                                       uint64_t(key_count) * 0x9e3779b97f4a7c15ULL ^
                                                       uint64_t(distribution == Distribution::Dense));
                const Workload workload =
                    make_workload(distribution, key_count, options.query_count, splitmix64(block_seed ^ kKeysSalt));
                const uint64_t table_seed = splitmix64(block_seed ^ kHashSalt);

                std::vector<Row> block_rows;
                bool measured_on_fast_core = false;
                for (int attempt = 0; attempt < 3 && !measured_on_fast_core; ++attempt) {
                    if (attempt > 0) ++guard.remeasured_blocks;
                    const bool fast_before = guard.wait_for_fast_core();
                    block_rows.clear();
                    for (const std::string& algorithm : options.algorithms) {
                        const std::vector<Row> rows = measure_algorithm(algorithm, distribution, key_count, seed,
                                                                        repetitions, workload, table_seed);
                        block_rows.insert(block_rows.end(), rows.begin(), rows.end());
                    }
                    measured_on_fast_core = fast_before && guard.on_fast_core();
                }

                for (Row& row : block_rows) {
                    // Blok koji ni iz trećeg pokušaja nije izmjeren na brzom jezgru ostaje u CSV-u, ali
                    // označen, pa ga skripta za grafike izostavlja.
                    if (!measured_on_fast_core && row.status == "ok") row.status = "slow";
                    write_csv_row(csv, row);
                    if (row.status == "slow")
                        ++slow_rows;
                    else if (row.status != "ok")
                        ++failed_rows;
                    std::fprintf(stderr,
                                 "%-7s n=%-8zu seed=%d %-8s a=%-5s ins %7.2f  izgr %7.2f  hit %7.2f  miss %7.2f ns  "
                                 "%6.2f B/kljuc  %s\n",
                                 to_string(distribution), key_count, seed, row.algorithm.c_str(),
                                 row.load_factor.c_str(), row.insert_ns, row.build_ns, row.hit_ns, row.miss_ns,
                                 double(row.memory_bytes) / double(key_count), row.status.c_str());
                }
            }
        }
    }

    const double elapsed_s = std::chrono::duration<double>(Clock::now() - run_start).count();
    std::ofstream(run_info_path(options), std::ios::app)
        << "trajanje: " << format_number(elapsed_s, 1) << " s; cekanja na brzo jezgro (po 200 ms): "
        << guard.wait_count << ", ponovno izmjerenih blokova: " << guard.remeasured_blocks
        << ", redova oznacenih kao slow: " << slow_rows << '\n';
    std::fprintf(stderr,
                 "Gotovo za %.1f s, rezultati u %s, neuspjelih mjerenja: %zu, redova slow: %zu, "
                 "cekanja na brzo jezgro: %zu, ponovljenih blokova: %zu\n",
                 elapsed_s, options.csv_path.c_str(), failed_rows, slow_rows, guard.wait_count,
                 guard.remeasured_blocks);
    return failed_rows == 0 ? 0 : 1;
}
