#!/usr/bin/env python3
"""Grafici i tabela iz CSV-a koji pravi build/bench.

Upotreba:  .venv/bin/python scripts/plot.py results/lv3.csv results/plots

Pravi:
  overview_<raspodjela>.png  umetanje, izgradnja od nule, pretrage i memorija u zavisnosti od n
  alpha_<raspodjela>.png     uticaj faktora popunjenosti α, za najveće izmjereno n
  tradeoff_uniform.png       vrijeme pretrage u odnosu na memoriju, za najveće izmjereno n
  stability.png              rasipanje po seed-ovima (svaki seed je druga funkcija iz familije)
  results/summary.md         medijane u tabeli (isti brojevi kao na graficima)

Mjerenja čiji status nije "ok" (npr. "slow", izmjereno na sporom jezgru) se izostavljaju, a njihov
broj piše u summary.md.
"""

import csv
import math
import statistics
import sys
from collections import Counter, defaultdict
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.ticker import FuncFormatter, LogFormatterMathtext, NullLocator  # noqa: E402

# Referentna paleta iz dataviz smjernica (svijetli režim); kategorijske boje idu fiksnim redom.
BACKGROUND = "#fcfcfb"
TEXT_PRIMARY = "#0b0b0b"
TEXT_SECONDARY = "#52514e"
TEXT_MUTED = "#898781"
GRID_COLOR = "#e1e0d9"
AXIS_COLOR = "#c3c2b7"
CONTEXT_GRAY = "#a8a7a0"
CATEGORICAL_COLORS = ["#2a78d6", "#eb6834", "#1baf7a", "#eda100", "#e87ba4", "#008300"]

# (algoritam, alfa kako piše u CSV-u, oznaka, boja, marker). Oblik markera prati algoritam, boja
# konfiguraciju.
MAIN_SERIES = [
    ("swiss", "0.875", "Swiss Table, α = 0,875", CATEGORICAL_COLORS[0], "o"),
    ("cuckoo", "0.45", "Cuckoo, α = 0,45", CATEGORICAL_COLORS[1], "s"),
    ("chaining", "1", "Chaining, α = 1", CATEGORICAL_COLORS[2], "^"),
    ("fks", "", "FKS", CATEGORICAL_COLORS[3], "D"),
    ("std", "1", "std::unordered_set", CATEGORICAL_COLORS[4], "v"),
    ("swiss", "0.5", "Swiss Table, α = 0,5", CATEGORICAL_COLORS[5], "o"),
]

DISTRIBUTION_TITLE = {"uniform": "Uniformno nasumični ključevi", "dense": "Uzastopni (gusti) ključevi"}
DISTRIBUTION_SHORT = {"uniform": "uniformni ključevi", "dense": "uzastopni ključevi"}
ALGORITHM_NAME = {"chaining": "Universal Chaining", "fks": "FKS", "cuckoo": "Cuckoo", "swiss": "Swiss Table",
                  "std": "std::unordered_set"}
SUPERSCRIPT_DIGITS = str.maketrans("0123456789", "⁰¹²³⁴⁵⁶⁷⁸⁹")

plt.rcParams.update({
    "font.family": ["Helvetica Neue", "Helvetica", "Arial", "DejaVu Sans"],
    "font.size": 9,
    "figure.facecolor": BACKGROUND,
    "axes.facecolor": BACKGROUND,
    "savefig.facecolor": BACKGROUND,
    "axes.edgecolor": AXIS_COLOR,
    "axes.linewidth": 0.8,
    "axes.labelcolor": TEXT_SECONDARY,
    "axes.titlecolor": TEXT_PRIMARY,
    "axes.titlesize": 10,
    "axes.titlelocation": "left",
    "axes.spines.top": False,
    "axes.spines.right": False,
    "xtick.color": AXIS_COLOR,
    "ytick.color": AXIS_COLOR,
    "xtick.labelcolor": TEXT_MUTED,
    "ytick.labelcolor": TEXT_MUTED,
    "grid.color": GRID_COLOR,
    "grid.linewidth": 0.6,
    "grid.linestyle": "-",
    "legend.frameon": False,
    "legend.labelcolor": TEXT_SECONDARY,
    "mathtext.default": "regular",
})


def with_decimal_comma(number, decimals=None):
    text = f"{number:g}" if decimals is None else f"{number:.{decimals}f}"
    return text.replace(".", ",")


def with_thousands_dots(number):
    return f"{number:,}".replace(",", ".")


def count_label(count):
    """10⁶ za stepen desetke, inače broj s tačkama."""
    exponent = round(math.log10(count)) if count > 0 else 0
    if count > 0 and 10 ** exponent == count:
        return "10" + str(exponent).translate(SUPERSCRIPT_DIGITS)
    return with_thousands_dots(count)


class RunInfo:
    """Procesor i broj upita iz *_meta.txt, a broj seed-ova iz samih rezultata."""

    def __init__(self, csv_path, results, dropped_statuses):
        self.machine = "nepoznat procesor"
        self.query_count = None
        self.dropped_statuses = dropped_statuses
        meta_path = Path(str(csv_path).replace(".csv", "_meta.txt"))
        if meta_path.exists():
            for line in meta_path.read_text(encoding="utf-8").splitlines():
                if line.startswith("procesor:"):
                    self.machine = line.split(":", 1)[1].strip()
                elif line.startswith("seed-ovi:") and "upita:" in line:
                    self.query_count = int(line.split("upita:", 1)[1].split()[0])
        rows_per_configuration = [len(rows) for rows in results.values()]
        self.seed_range = (min(rows_per_configuration), max(rows_per_configuration)) if results else (0, 0)

    def median_text(self):
        fewest, most = self.seed_range
        return f"medijana {most} seed-ova" if fewest == most else f"medijana {fewest}–{most} seed-ova"

    def queries_text(self):
        if not self.query_count:
            return ""
        count = count_label(self.query_count)
        return f" · {count} uspješnih i {count} neuspješnih pretraga po mjerenju"


def load_results(path):
    """Grupiše redove sa statusom ok po (raspodjela, algoritam, alfa, n)."""
    rows = list(csv.DictReader(open(path, newline="", encoding="utf-8")))
    dropped_statuses = Counter(row["status"] for row in rows if row["status"] != "ok")
    if dropped_statuses:
        print(f"Upozorenje: izostavljam {sum(dropped_statuses.values())} mjerenja čiji status nije ok: "
              f"{dict(dropped_statuses)}", file=sys.stderr)
    results = defaultdict(list)
    for row in rows:
        if row["status"] == "ok":
            results[(row["distribution"], row["algorithm"], row["alpha"], int(row["n"]))].append(row)
    return results, dropped_statuses


def column_values(rows, column):
    return [float(row[column]) for row in rows if row[column] != ""]


def median_min_max(rows, column):
    values = column_values(rows, column)
    return statistics.median(values), min(values), max(values)


def style_axes(ax, y_label=None):
    ax.grid(axis="y")
    ax.set_axisbelow(True)
    ax.set_ylim(bottom=0)
    ax.yaxis.set_major_formatter(FuncFormatter(lambda value, _: with_decimal_comma(value)))
    ax.tick_params(length=3, width=0.8)
    if y_label:
        ax.set_ylabel(y_label)


def draw_series(ax, xs, ys, color, marker, label=None, highlighted=True):
    ax.plot(xs, ys, color=color, linewidth=1.6 if highlighted else 1.2, solid_capstyle="round",
            solid_joinstyle="round", marker=marker, markersize=5.5 if highlighted else 4.5, markerfacecolor=color,
            markeredgecolor=BACKGROUND, markeredgewidth=1.2, label=label, zorder=3 if highlighted else 2)


def figure_title(fig, title, subtitle):
    height = fig.get_figheight()
    fig.text(0.012, 1 - 0.14 / height, title, ha="left", va="top", fontsize=13, color=TEXT_PRIMARY)
    fig.text(0.012, 1 - 0.43 / height, subtitle, ha="left", va="top", fontsize=9, color=TEXT_SECONDARY)


def fraction_below_header(fig, header_inches):
    """Gornja granica panela, kao udio visine slike, kad naslov i legenda zauzimaju header_inches."""
    return 1 - header_inches / fig.get_figheight()


def overview(results, distribution, key_counts, out_dir, run):
    panels = [
        ("insert_ns", "Umetanje (ns po ključu)"),
        ("build_ns", "Izgradnja od nule (ns po ključu)"),
        ("bytes_per_key", "Memorija (bajtova po ključu)"),
        ("hit_ns", "Uspješna pretraga (ns po upitu)"),
        ("miss_ns", "Neuspješna pretraga (ns po upitu)"),
    ]
    fig, axes = plt.subplots(2, 3, figsize=(12, 7.4))
    for ax, (column, title) in zip(axes.flat, panels):
        last_values = []
        for algorithm, alpha, label, color, marker in MAIN_SERIES:
            points = [(n, median_min_max(results[(distribution, algorithm, alpha, n)], column)[0]) for n in key_counts
                      if (distribution, algorithm, alpha, n) in results
                      and column_values(results[(distribution, algorithm, alpha, n)], column)]
            if points:
                draw_series(ax, [n for n, _ in points], [value for _, value in points], color, marker, label)
                last_values.append((points[-1][1], label))
        if column == "bytes_per_key":
            # Linije koje se gotovo poklapaju ne smiju izgledati kao da jedna nedostaje.
            last_values.sort()
            for (lower_value, lower_label), (upper_value, upper_label) in zip(last_values, last_values[1:]):
                if upper_value - lower_value < 0.03 * upper_value:
                    ax.annotate(f"{lower_label} i\n{upper_label} se poklapaju (≈ {with_decimal_comma(upper_value, 1)} B)",
                                (key_counts[-1], lower_value), xytext=(0, -8), textcoords="offset points",
                                ha="right", va="top", fontsize=7.5, color=TEXT_MUTED)
        ax.set_title(title, pad=8)
        ax.set_xscale("log")
        ax.set_xticks(key_counts)
        ax.xaxis.set_major_formatter(LogFormatterMathtext())
        ax.xaxis.set_minor_locator(NullLocator())
        ax.set_xlabel("Broj ključeva n")
        style_axes(ax)

    legend_ax = axes.flat[5]
    legend_ax.axis("off")
    handles, labels = axes.flat[1].get_legend_handles_labels()
    legend_ax.legend(handles, labels, loc="upper left", bbox_to_anchor=(0.0, 1.0), fontsize=9, handlelength=2.4,
                     labelspacing=0.9)
    legend_ax.text(0.0, 0.30,
                   "Umetanje: samo petlja umetanja u tabelu\nunaprijed zadane veličine. FKS je statičan\n"
                   "i nema umetanje.\n\nIzgradnja od nule: alokacija i inicijalizacija\ntabele i sva umetanja; "
                   "za FKS cijela izgradnja.",
                   transform=legend_ax.transAxes, ha="left", va="top", fontsize=8, color=TEXT_SECONDARY,
                   linespacing=1.4)
    figure_title(fig, DISTRIBUTION_TITLE[distribution],
                 f"{run.machine} · {run.median_text()}{run.queries_text()} · rasipanje po seed-ovima: stability.png")
    fig.tight_layout(rect=(0, 0, 1, fraction_below_header(fig, 0.62)), h_pad=2.2, w_pad=2.5)
    path = out_dir / f"overview_{distribution}.png"
    fig.savefig(path, dpi=200)
    plt.close(fig)
    return path


def label_load_factor_ticks(ax, load_factors):
    """Zadnja vrijednost uvijek dobija oznaku; preskače se oznaka koja bi joj bila preblizu (0,45 pored 0,49)."""
    ax.set_xticks(load_factors)
    span = max(load_factors) - min(load_factors) or 1.0
    labels, last_labeled = [""] * len(load_factors), None
    for i in range(len(load_factors) - 1, -1, -1):
        if last_labeled is None or (last_labeled - load_factors[i]) >= 0.12 * span:
            labels[i] = with_decimal_comma(load_factors[i])
            last_labeled = load_factors[i]
    ax.set_xticklabels(labels)


def load_factor_sweep(results, distribution, key_count, out_dir, run):
    algorithms = [("chaining", "Universal Chaining"), ("cuckoo", "Cuckoo"), ("swiss", "Swiss Table")]
    timings = [("insert_ns", "Umetanje", CATEGORICAL_COLORS[0], "o"),
               ("hit_ns", "Uspješna pretraga", CATEGORICAL_COLORS[1], "s"),
               ("miss_ns", "Neuspješna pretraga", CATEGORICAL_COLORS[2], "^")]
    fig, axes = plt.subplots(2, 3, figsize=(10, 6.2), gridspec_kw={"height_ratios": [1.6, 1]})
    for column_index, (algorithm, name) in enumerate(algorithms):
        alphas = sorted({alpha for (d, a, alpha, n) in results
                         if d == distribution and a == algorithm and n == key_count}, key=float)
        load_factors = [float(alpha) for alpha in alphas]
        time_ax, memory_ax = axes[0][column_index], axes[1][column_index]
        for column, label, color, marker in timings:
            medians = [median_min_max(results[(distribution, algorithm, alpha, key_count)], column)[0] for alpha in alphas]
            draw_series(time_ax, load_factors, medians, color, marker, label if column_index == 0 else None)
        memory = [median_min_max(results[(distribution, algorithm, alpha, key_count)], "bytes_per_key")[0]
                  for alpha in alphas]
        draw_series(memory_ax, load_factors, memory, TEXT_SECONDARY, "o")
        time_ax.set_title(name, pad=8)
        style_axes(time_ax, "ns po operaciji" if column_index == 0 else None)
        style_axes(memory_ax, "bajtova po ključu" if column_index == 0 else None)
        memory_ax.set_xlabel("Faktor popunjenosti α")
        label_load_factor_ticks(time_ax, load_factors)
        label_load_factor_ticks(memory_ax, load_factors)
    handles, labels = axes[0][0].get_legend_handles_labels()
    fig.legend(handles, labels, loc="upper left", bbox_to_anchor=(0.006, fraction_below_header(fig, 0.66)), ncol=3,
               fontsize=8.5, handlelength=2.2, columnspacing=1.6)
    figure_title(fig, f"Uticaj faktora popunjenosti · {DISTRIBUTION_SHORT[distribution]}, "
                      f"n = {with_thousands_dots(key_count)}",
                 f"{run.machine} · gornji red: vrijeme, donji red: memorija · {run.median_text()}")
    fig.tight_layout(rect=(0, 0, 1, fraction_below_header(fig, 0.95)), h_pad=1.8, w_pad=2.0)
    path = out_dir / f"alpha_{distribution}.png"
    fig.savefig(path, dpi=200)
    plt.close(fig)
    return path


# Položaj oznaka na grafiku brzina–memorija, postavljen ručno prema izmjerenim vrijednostima da se
# oznake ne sudaraju: (alfa tačke uz koju stoji ime, pomak u tačkama, horizontalno i vertikalno poravnanje).
TRADEOFF_NAME_LABELS = {
    "hit_ns": {"swiss": ("0.875", (0, 20), "center", "bottom"), "cuckoo": ("0.1", (0, 8), "right", "bottom"),
               "chaining": ("4", (8, 0), "left", "center"), "fks": ("", (8, 0), "left", "center"),
               "std": ("1", (8, 0), "left", "center")},
    "miss_ns": {"swiss": ("0.875", (0, 20), "center", "bottom"), "cuckoo": ("0.1", (0, 8), "right", "bottom"),
                "chaining": ("0.5", (8, 0), "left", "center"), "fks": ("", (8, 0), "left", "center"),
                "std": ("1", (8, 0), "left", "center")},
}
TRADEOFF_SWISS_ALPHA_LABELS = {
    "hit_ns": {"0.875": ((0, 8), "center", "bottom"), "0.75": ((-4, -10), "right", "top"),
               "0.5": ((4, -10), "left", "top")},
    "miss_ns": {"0.875": ((0, 8), "center", "bottom"), "0.75": ((7, 3), "left", "bottom"),
                "0.5": ((-7, 0), "right", "center")},
}


def tradeoff(results, distribution, key_count, out_dir, run):
    """Swiss Table je istaknut, ostali algoritmi su sivi kontekst."""
    fig, axes = plt.subplots(1, 2, figsize=(10, 4.6))
    for ax, (column, title) in zip(axes, [("hit_ns", "Uspješna pretraga"), ("miss_ns", "Neuspješna pretraga")]):
        for algorithm in ["chaining", "cuckoo", "fks", "std", "swiss"]:
            alphas = [alpha for (d, a, alpha, n) in results if d == distribution and a == algorithm and n == key_count]
            point_by_alpha = {alpha: (median_min_max(results[(distribution, algorithm, alpha, key_count)], "bytes_per_key")[0],
                                      median_min_max(results[(distribution, algorithm, alpha, key_count)], column)[0])
                              for alpha in alphas}
            if not point_by_alpha:
                continue
            points = sorted(point_by_alpha.values())
            highlighted = algorithm == "swiss"
            draw_series(ax, [memory for memory, _ in points], [time for _, time in points],
                        CATEGORICAL_COLORS[0] if highlighted else CONTEXT_GRAY, "o", highlighted=highlighted)
            anchor_alpha, offset, horizontal, vertical = TRADEOFF_NAME_LABELS[column][algorithm]
            if anchor_alpha in point_by_alpha:
                ax.annotate(ALGORITHM_NAME[algorithm], point_by_alpha[anchor_alpha], xytext=offset,
                            textcoords="offset points", ha=horizontal, va=vertical, fontsize=8.5,
                            color=TEXT_PRIMARY if highlighted else TEXT_SECONDARY)
            if highlighted:
                for alpha, (offset, horizontal, vertical) in TRADEOFF_SWISS_ALPHA_LABELS[column].items():
                    if alpha in point_by_alpha:
                        ax.annotate(f"α = {with_decimal_comma(float(alpha))}", point_by_alpha[alpha], xytext=offset,
                                    textcoords="offset points", ha=horizontal, va=vertical, fontsize=7.5,
                                    color=TEXT_MUTED)
        ax.set_title(f"{title} (ns po upitu)", pad=8)
        ax.set_xlabel("Memorija (bajtova po ključu)")
        ax.set_xlim(0, 85)
        ax.grid(axis="x")
        style_axes(ax)
    figure_title(fig, f"Brzina pretrage i memorija · {DISTRIBUTION_SHORT[distribution]}, "
                      f"n = {with_thousands_dots(key_count)}",
                 f"{run.machine} · svaka tačka je jedna vrijednost α, {run.median_text()} · "
                 "bolje je bliže donjem lijevom uglu")
    fig.tight_layout(rect=(0, 0, 1, fraction_below_header(fig, 0.75)), w_pad=3.0)
    path = out_dir / f"tradeoff_{distribution}.png"
    fig.savefig(path, dpi=200)
    plt.close(fig)
    return path


def stability(results, key_count, out_dir, run):
    """Svaki seed je jedna tačka: koliko rezultat zavisi od toga koja je funkcija izabrana iz familije."""
    fig, axes = plt.subplots(2, 2, figsize=(10, 6.0), sharey=True)
    labels = [series[2] for series in MAIN_SERIES]
    row_position = {label: len(MAIN_SERIES) - 1 - i for i, label in enumerate(labels)}
    for row_index, (column, title) in enumerate([("hit_ns", "Uspješna pretraga"), ("miss_ns", "Neuspješna pretraga")]):
        x_max = max(max(column_values(results[(d, algorithm, alpha, key_count)], column))
                    for d in ("uniform", "dense") for algorithm, alpha, *_ in MAIN_SERIES
                    if (d, algorithm, alpha, key_count) in results)
        for column_index, distribution in enumerate(["uniform", "dense"]):
            ax = axes[row_index][column_index]
            for algorithm, alpha, label, color, marker in MAIN_SERIES:
                rows = results.get((distribution, algorithm, alpha, key_count))
                if not rows:
                    continue
                per_seed = column_values(rows, column)
                y = row_position[label]
                ax.scatter(per_seed, [y] * len(per_seed), s=34, marker=marker, color=color, edgecolors=BACKGROUND,
                           linewidths=1.2, zorder=3)
                median = statistics.median(per_seed)
                ax.plot([median, median], [y - 0.3, y + 0.3], color=TEXT_PRIMARY, linewidth=1.2, zorder=4)
            ax.set_title(f"{title} · {DISTRIBUTION_SHORT[distribution]}", pad=8)
            ax.set_xlim(0, x_max * 1.05)
            ax.set_ylim(-0.6, len(MAIN_SERIES) - 0.4)
            ax.set_yticks(list(row_position.values()))
            ax.set_yticklabels(list(row_position.keys()), color=TEXT_SECONDARY)
            ax.grid(axis="x")
            ax.set_axisbelow(True)
            ax.xaxis.set_major_formatter(FuncFormatter(lambda value, _: with_decimal_comma(value)))
            ax.tick_params(axis="y", length=0)
            if row_index == 1:
                ax.set_xlabel("ns po upitu")
    figure_title(fig, f"Zavisnost od izabrane heš funkcije · n = {with_thousands_dots(key_count)}",
                 f"{run.machine} · tačka = jedan seed (nova funkcija iz univerzalne familije), crtica = medijana · "
                 "kod uzastopnih ključeva skup je isti, mijenja se samo funkcija")
    fig.tight_layout(rect=(0, 0, 1, fraction_below_header(fig, 0.72)), h_pad=2.0, w_pad=2.0)
    path = out_dir / "stability.png"
    fig.savefig(path, dpi=200)
    plt.close(fig)
    return path


def summary(results, key_counts, path, run):
    key_count = max(key_counts)
    algorithm_order = {"swiss": 0, "cuckoo": 1, "chaining": 2, "fks": 3, "std": 4}
    lines = [f"# Rezultati mjerenja (n = {with_thousands_dots(key_count)})", "",
             f"{run.machine}; {run.median_text()}. Vremena su u nanosekundama po ključu ili po upitu.",
             "",
             "- **Umetanje:** samo petlja umetanja, u tabelu unaprijed zadane veličine. FKS je statičan i nema umetanje.",
             "- **Izgradnja od nule:** alokacija i inicijalizacija tabele i sva umetanja, podijeljeno s n; "
             "za FKS cijela izgradnja.",
             ""]
    if run.dropped_statuses:
        detail = ", ".join(f"{status}: {count}" for status, count in sorted(run.dropped_statuses.items()))
        lines += [f"Izostavljeno je {sum(run.dropped_statuses.values())} mjerenja čiji status nije ok ({detail}); "
                  "vidi kolonu status u CSV-u.", ""]
    for distribution in ["uniform", "dense"]:
        configurations = sorted({(a, alpha) for (d, a, alpha, n) in results if d == distribution and n == key_count},
                                key=lambda config: (algorithm_order.get(config[0], 9),
                                                    float(config[1]) if config[1] else 0.0))
        if not configurations:
            continue
        lines += [f"## {DISTRIBUTION_TITLE[distribution]}", "",
                  "| Algoritam | α | Umetanje | Izgradnja od nule | Uspješna pretraga | Neuspješna pretraga |"
                  " Memorija (B/ključ) | Neuspješna, min–max |",
                  "|---|---:|---:|---:|---:|---:|---:|---:|"]
        for algorithm, alpha in configurations:
            rows = results[(distribution, algorithm, alpha, key_count)]
            insert_text = (with_decimal_comma(median_min_max(rows, "insert_ns")[0], 1)
                           if column_values(rows, "insert_ns") else "–")
            build, hit, miss, memory = (median_min_max(rows, column)
                                        for column in ("build_ns", "hit_ns", "miss_ns", "bytes_per_key"))
            lines.append(f"| {ALGORITHM_NAME[algorithm]} | {with_decimal_comma(float(alpha)) if alpha else '–'} | "
                         f"{insert_text} | {with_decimal_comma(build[0], 1)} | {with_decimal_comma(hit[0], 1)} | "
                         f"{with_decimal_comma(miss[0], 1)} | {with_decimal_comma(memory[0], 1)} | "
                         f"{with_decimal_comma(miss[1], 1)}–{with_decimal_comma(miss[2], 1)} |")
        lines += ["", "Posebne metrike (medijana, osim gdje piše drugačije):", "",
                  "| Algoritam | α | Metrika |", "|---|---:|---|"]
        for algorithm, alpha in configurations:
            rows = results[(distribution, algorithm, alpha, key_count)]
            alpha_text = with_decimal_comma(float(alpha)) if alpha else "–"
            if algorithm == "chaining":
                text = (f"najduža lista {with_decimal_comma(median_min_max(rows, 'max_chain')[0])} "
                        f"(najviše {with_decimal_comma(median_min_max(rows, 'max_chain')[2])})")
            elif algorithm == "fks":
                text = (f"prosječno {with_decimal_comma(median_min_max(rows, 'fks_attempts_avg')[0], 3)} pokušaja po "
                        f"nepraznoj kanti, najviše {with_decimal_comma(median_min_max(rows, 'fks_attempts_max')[2])}; "
                        f"pokušaja na 1. nivou najviše "
                        f"{with_decimal_comma(median_min_max(rows, 'fks_level1_attempts')[2])}")
            elif algorithm == "cuckoo":
                rehashes = sum(int(row["cuckoo_rehashes"]) for row in rows)
                kicks_per_key = median_min_max(rows, "cuckoo_kicks")[0] / key_count
                text = (f"{with_decimal_comma(kicks_per_key, 2)} izbacivanja po ključu; rehashova ukupno u "
                        f"{len(rows)} seed-ova: {rehashes}")
            elif algorithm == "swiss":
                text = (f"prosječna dužina ispitivanja {with_decimal_comma(median_min_max(rows, 'swiss_probe_avg')[0], 3)} "
                        f"grupa, najduža {with_decimal_comma(median_min_max(rows, 'swiss_probe_max')[2])}")
            else:
                continue
            lines.append(f"| {ALGORITHM_NAME[algorithm]} | {alpha_text} | {text} |")
        lines.append("")
    path.write_text("\n".join(lines), encoding="utf-8")
    return path


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(2)
    csv_path, out_dir = Path(sys.argv[1]), Path(sys.argv[2])
    out_dir.mkdir(parents=True, exist_ok=True)
    results, dropped_statuses = load_results(csv_path)
    run = RunInfo(csv_path, results, dropped_statuses)
    key_counts = sorted({n for (_, _, _, n) in results})
    created = []
    for distribution in ["uniform", "dense"]:
        if any(d == distribution for (d, _, _, _) in results):
            created.append(overview(results, distribution, key_counts, out_dir, run))
            created.append(load_factor_sweep(results, distribution, max(key_counts), out_dir, run))
    if any(d == "uniform" for (d, _, _, _) in results):
        created.append(tradeoff(results, "uniform", max(key_counts), out_dir, run))
    if {d for (d, _, _, _) in results} >= {"uniform", "dense"}:
        created.append(stability(results, max(key_counts), out_dir, run))
    created.append(summary(results, key_counts, csv_path.parent / "summary.md", run))
    for path in created:
        print(path)


if __name__ == "__main__":
    main()
