#!/usr/bin/env python3
"""
Графики эффективности параллелизма в CoworkDesk.

Сравнивает три места, где используется pthread:
  1. Параллельный поиск свободных мест (parallel_search) — запросы к БД по зонам
  2. Параллельный отчёт о загрузке (parallel_report) — агрегация по зонам
  3. Многопоточный сервер (ThreadPool) — много клиентов → throughput

Использование:
  ./build/coworkdesk_server          # нужен для режима load
  python3 scripts/plot_parallelism.py
  python3 scripts/plot_parallelism.py --reps 400 --threads 1,2,4,8

Результат: scripts/output/parallel_*.png + parallel_summary.txt
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from dataclasses import dataclass, asdict
from pathlib import Path
from typing import Dict, List, Optional

try:
    import matplotlib.pyplot as plt
    import matplotlib.patches as mpatches
    import numpy as np
except ImportError:
    print("pip install matplotlib numpy  (или scripts/requirements.txt)", file=sys.stderr)
    sys.exit(1)

SCRIPT_DIR = Path(__file__).resolve().parent
OUTPUT_DIR = SCRIPT_DIR / "output"

BENCH_LINE = re.compile(
    r"^(sequential|parallel x(\d+))\s+\|\s+([\d.]+) ms.*speedup\s+([\d.]+)x",
    re.MULTILINE,
)
LOAD_LINE = re.compile(
    r"^(успешных запросов|общее время|throughput|средняя задержка)\s*:\s*(.+)$",
    re.MULTILINE,
)

# Описания для пояснительной записки
SCENARIOS = {
    "search": {
        "title": "Параллельный поиск свободных мест",
        "where": "src/parallel/parallel_search.cpp",
        "mechanism": "pthread_create — поток на зону, своё PGconn",
        "color": "#4a90d9",
    },
    "report": {
        "title": "Параллельный отчёт о загрузке",
        "where": "src/parallel/parallel_report.cpp",
        "mechanism": "pthread_create — поток на зону, своё PGconn",
        "color": "#3dd68c",
    },
    "load": {
        "title": "Многопоточный сервер (ThreadPool)",
        "where": "src/parallel/thread_pool.cpp + tcp_server",
        "mechanism": "pthread — пул обработки клиентов, ConnectionPool",
        "color": "#f5a623",
    },
}


@dataclass
class BenchRow:
    label: str
    threads: int
    time_ms: float
    speedup: float


@dataclass
class LoadResult:
    clients: int
    per_client: int
    throughput: float
    latency_ms: float
    wall_ms: float
    ok_requests: int


def find_bench(explicit: Optional[str]) -> Path:
    if explicit:
        p = Path(explicit)
        if p.is_file():
            return p
        raise FileNotFoundError(p)
    for c in [SCRIPT_DIR.parent / "build" / "coworkdesk_bench"]:
        if c.is_file():
            return c
    raise FileNotFoundError("Соберите: cmake --build build")


def run_bench(bench: Path, mode: str, *args: str) -> str:
    cmd = [str(bench), mode, *args]
    print(f"  $ {' '.join(cmd)}")
    r = subprocess.run(cmd, capture_output=True, text=True)
    out = r.stdout + r.stderr
    if r.returncode != 0:
        raise RuntimeError(f"bench {mode} failed:\n{out}")
    return out


def parse_rows(text: str) -> List[BenchRow]:
    rows = []
    for m in BENCH_LINE.finditer(text):
        label, th, ms, sp = m.groups()
        rows.append(BenchRow(label, 1 if label == "sequential" else int(th), float(ms), float(sp)))
    return rows


def parse_load(text: str, clients: int, per_client: int) -> LoadResult:
    d = dict(LOAD_LINE.findall(text))
    return LoadResult(
        clients=clients,
        per_client=per_client,
        throughput=float(d["throughput"].split()[0]),
        latency_ms=float(d["средняя задержка"].split()[0]),
        wall_ms=float(d["общее время"].split()[0]),
        ok_requests=int(d["успешных запросов"].split()[0]),
    )


def best_parallel(rows: List[BenchRow]) -> BenchRow:
    par = [r for r in rows if r.label != "sequential"]
    return max(par, key=lambda r: r.speedup)


def plot_speedup_comparison(
    search_rows: List[BenchRow],
    report_rows: List[BenchRow],
    out: Path,
) -> None:
    """Одна диаграмма: speedup vs потоки для search и report."""
    fig, ax = plt.subplots(figsize=(10, 5.5))

    for key, rows, info in [("search", search_rows, SCENARIOS["search"]),
                            ("report", report_rows, SCENARIOS["report"])]:
        par = sorted([r for r in rows if r.threads >= 1], key=lambda r: r.threads)
        ax.plot(
            [r.threads for r in par],
            [r.speedup for r in par],
            "o-",
            linewidth=2.2,
            markersize=9,
            color=info["color"],
            label=info["title"],
        )

    ax.axhline(1.0, color="#888", linestyle="--", linewidth=1, label="без ускорения (1×)")
    ax.set_xlabel("Число потоков (pthread)", fontsize=11)
    ax.set_ylabel("Ускорение (speedup) относительно sequential", fontsize=11)
    ax.set_title(
        "Сравнение параллелизма: поиск мест vs отчёт по зонам",
        fontsize=13,
        fontweight="bold",
    )
    ax.set_xticks([1, 2, 4, 8])
    ax.grid(alpha=0.35)
    ax.legend(loc="upper left", fontsize=9)
    ax.set_ylim(bottom=0)

    note = (
        "Каждый поток выполняет SQL к своей зоне через отдельное соединение libpq.\n"
        "Sequential — один поток, зоны обрабатываются по очереди."
    )
    fig.text(0.5, 0.01, note, ha="center", fontsize=8, color="#555")

    plt.tight_layout(rect=[0, 0.04, 1, 1])
    fig.savefig(out, dpi=160, bbox_inches="tight")
    plt.close(fig)
    print(f"  → {out}")


def plot_time_comparison(
    search_rows: List[BenchRow],
    report_rows: List[BenchRow],
    threads_show: List[int],
    out: Path,
) -> None:
    """Grouped bar: время sequential vs parallel для search и report."""
    fig, ax = plt.subplots(figsize=(11, 5.5))

    def times_for(rows: List[BenchRow]) -> Dict[int, float]:
        seq = next(r for r in rows if r.label == "sequential")
        m = {1: seq.time_ms}
        for r in rows:
            if r.label != "sequential":
                m[r.threads] = r.time_ms
        return m

    ts = times_for(search_rows)
    tr = times_for(report_rows)

    labels = ["Последовательно\n(1 поток)"] + [f"Параллельно\n{n} поток." for n in threads_show if n > 1]
    x = np.arange(len(labels))
    w = 0.35

    search_vals = [ts[1]] + [ts.get(n, 0) for n in threads_show if n > 1]
    report_vals = [tr[1]] + [tr.get(n, 0) for n in threads_show if n > 1]

    ax.bar(x - w / 2, search_vals, w, label=SCENARIOS["search"]["title"], color=SCENARIOS["search"]["color"])
    ax.bar(x + w / 2, report_vals, w, label=SCENARIOS["report"]["title"], color=SCENARIOS["report"]["color"])

    ax.set_ylabel("Время (мс)")
    ax.set_title("Время выполнения: sequential vs parallel", fontsize=13, fontweight="bold")
    ax.set_xticks(x)
    ax.set_xticklabels(labels)
    ax.legend()
    ax.grid(axis="y", alpha=0.35)

    plt.tight_layout()
    fig.savefig(out, dpi=160, bbox_inches="tight")
    plt.close(fig)
    print(f"  → {out}")


def plot_speedup_bars(
    search_rows: List[BenchRow],
    report_rows: List[BenchRow],
    out: Path,
) -> None:
    """Столбцы: максимальный speedup по каждому сценарию БД."""
    fig, ax = plt.subplots(figsize=(8, 5))

    bs = best_parallel(search_rows)
    br = best_parallel(report_rows)

    names = ["Поиск мест\n(parallel_search)", "Отчёт загрузки\n(parallel_report)"]
    speedups = [bs.speedup, br.speedup]
    colors = [SCENARIOS["search"]["color"], SCENARIOS["report"]["color"]]
    threads_used = [bs.threads, br.threads]

    bars = ax.bar(names, speedups, color=colors, edgecolor="#333", linewidth=0.8)
    ax.axhline(1.0, color="#888", linestyle="--")
    ax.set_ylabel("Макс. ускорение (×)")
    ax.set_title("Где больше выигрыш от параллелизма в БД", fontsize=13, fontweight="bold")
    ax.grid(axis="y", alpha=0.35)

    for bar, sp, th in zip(bars, speedups, threads_used):
        ax.text(
            bar.get_x() + bar.get_width() / 2,
            bar.get_height() + 0.05,
            f"{sp:.2f}×\n({th} поток.)",
            ha="center",
            va="bottom",
            fontsize=10,
            fontweight="bold",
        )

    plt.tight_layout()
    fig.savefig(out, dpi=160, bbox_inches="tight")
    plt.close(fig)
    print(f"  → {out}")


def plot_load_scaling(loads: List[LoadResult], out: Path) -> None:
    """Throughput и задержка vs число одновременных клиентов (серверный пул)."""
    if not loads:
        return

    loads = sorted(loads, key=lambda x: x.clients)
    clients = [l.clients for l in loads]
    tput = [l.throughput for l in loads]
    lat = [l.latency_ms for l in loads]

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11, 5))
    fig.suptitle(
        "Многопоточный сервер: масштабирование под нагрузкой (режим load)",
        fontsize=13,
        fontweight="bold",
    )

    ax1.plot(clients, tput, "o-", color=SCENARIOS["load"]["color"], linewidth=2, markersize=8)
    ax1.set_xlabel("Одновременных клиентов (pthread на стороне бенчмарка)")
    ax1.set_ylabel("Пропускная способность (запросов/сек)")
    ax1.set_title("Throughput растёт с числом клиентов")
    ax1.grid(alpha=0.35)

    ax2.plot(clients, lat, "s-", color="#e85d5d", linewidth=2, markersize=8)
    ax2.set_xlabel("Одновременных клиентов")
    ax2.set_ylabel("Средняя задержка (мс)")
    ax2.set_title("Задержка одного запроса")
    ax2.grid(alpha=0.35)

    fig.text(
        0.5, 0.01,
        "Клиенты шлют SEARCH; сервер обрабатывает их в ThreadPool (COWORKDESK_THREADS потоков).",
        ha="center", fontsize=8, color="#555",
    )
    plt.tight_layout(rect=[0, 0.04, 1, 0.96])
    fig.savefig(out, dpi=160, bbox_inches="tight")
    plt.close(fig)
    print(f"  → {out}")


def plot_summary_infographic(
    search_rows: List[BenchRow],
    report_rows: List[BenchRow],
    loads: List[LoadResult],
    out: Path,
) -> None:
    """Сводная «карта» параллелизма в проекте."""
    fig, ax = plt.subplots(figsize=(12, 7))
    ax.axis("off")

    seq_s = next(r for r in search_rows if r.label == "sequential")
    seq_r = next(r for r in report_rows if r.label == "sequential")
    bp_s = best_parallel(search_rows)
    bp_r = best_parallel(report_rows)

    load_1 = next((l for l in loads if l.clients == 1), loads[0] if loads else None)
    load_max = max(loads, key=lambda l: l.throughput) if loads else None

    rows_data = [
        ["Параллельный поиск", "parallel_search.cpp", f"{seq_s.time_ms:.0f} мс", f"{bp_s.time_ms:.0f} мс ({bp_s.threads} thr)", f"{bp_s.speedup:.2f}×"],
        ["Параллельный отчёт", "parallel_report.cpp", f"{seq_r.time_ms:.0f} мс", f"{bp_r.time_ms:.0f} мс ({bp_r.threads} thr)", f"{bp_r.speedup:.2f}×"],
    ]
    if load_1 and load_max:
        tput_gain = load_max.throughput / load_1.throughput if load_1.throughput > 0 else 0
        rows_data.append([
            "Сервер ThreadPool",
            "thread_pool + tcp_server",
            f"{load_1.throughput:.0f} req/s (1 клиент)",
            f"{load_max.throughput:.0f} req/s ({load_max.clients} клиент.)",
            f"{tput_gain:.2f}×",
        ])

    col_labels = ["Сценарий", "Модуль", "Последовательно / 1 клиент", "Параллельно / пик", "Выигрыш"]
    table = ax.table(
        cellText=rows_data,
        colLabels=col_labels,
        loc="center",
        cellLoc="center",
    )
    table.auto_set_font_size(False)
    table.set_fontsize(10)
    table.scale(1.2, 2.2)

    for (row, col), cell in table.get_celld().items():
        if row == 0:
            cell.set_facecolor("#2d3a4f")
            cell.set_text_props(color="white", fontweight="bold")
        elif col == 4:
            cell.set_facecolor("#e8f5e9")

    ax.set_title(
        "CoworkDesk: где и насколько выигрывает параллелизм (pthread)",
        fontsize=14,
        fontweight="bold",
        pad=20,
    )

    # Легенда механизмов
    patches = [
        mpatches.Patch(color=SCENARIOS["search"]["color"], label="БД: поток на зону"),
        mpatches.Patch(color=SCENARIOS["report"]["color"], label="БД: поток на зону"),
        mpatches.Patch(color=SCENARIOS["load"]["color"], label="Сервер: ThreadPool"),
    ]
    ax.legend(handles=patches, loc="lower center", ncol=3, fontsize=9)

    plt.tight_layout()
    fig.savefig(out, dpi=160, bbox_inches="tight")
    plt.close(fig)
    print(f"  → {out}")


def write_summary_txt(
    path: Path,
    search_rows: List[BenchRow],
    report_rows: List[BenchRow],
    loads: List[LoadResult],
    reps: int,
) -> None:
    bs = best_parallel(search_rows)
    br = best_parallel(report_rows)
    lines = [
        "CoworkDesk — сводка эффективности параллелизма",
        "=" * 50,
        f"Параметры: reps={reps} (повторений списка зон на запрос)",
        "",
        "1. ПАРАЛЛЕЛЬНЫЙ ПОИСК (parallel_search)",
        f"   Sequential:     {next(r for r in search_rows if r.label == 'sequential').time_ms:.1f} ms",
        f"   Лучший parallel: {bs.time_ms:.1f} ms @ {bs.threads} потоков",
        f"   Speedup:        {bs.speedup:.2f}x",
        "",
        "2. ПАРАЛЛЕЛЬНЫЙ ОТЧЁТ (parallel_report)",
        f"   Sequential:     {next(r for r in report_rows if r.label == 'sequential').time_ms:.1f} ms",
        f"   Лучший parallel: {br.time_ms:.1f} ms @ {br.threads} потоков",
        f"   Speedup:        {br.speedup:.2f}x",
        "",
        "3. МНОГОПОТОЧНЫЙ СЕРВЕР (ThreadPool + load)",
    ]
    for l in sorted(loads, key=lambda x: x.clients):
        lines.append(f"   {l.clients:3} клиентов: {l.throughput:.1f} req/s, задержка {l.latency_ms:.1f} ms")
    if loads:
        l1 = min(loads, key=lambda x: x.clients)
        lm = max(loads, key=lambda x: x.throughput)
        if l1.throughput > 0:
            lines.append(f"   Выигрыш throughput: {lm.throughput / l1.throughput:.2f}x ({l1.clients} → {lm.clients} клиентов)")
    lines += [
        "",
        "ВЫВОД:",
        "  • Параллельный поиск и отчёт: I/O-bound запросы к PostgreSQL хорошо масштабируются.",
        f"  • При {reps} повторениях списка зон speedup достигает ~{max(bs.speedup, br.speedup):.1f}× (8 потоков).",
        "  • Отчёт тяжелее поиска (агрегация) — выигрыш от параллелизма там больше в абсолютных мс.",
        "  • ThreadPool сервера: throughput растёт с числом одновременных клиентов (до насыщения пула).",
    ]
    path.write_text("\n".join(lines), encoding="utf-8")
    print(f"  → {path}")


def main() -> None:
    parser = argparse.ArgumentParser(description="Графики параллелизма CoworkDesk")
    parser.add_argument("--bench", default=None)
    parser.add_argument("--threads", default="1,2,4,8")
    parser.add_argument("--reps", type=int, default=300)
    parser.add_argument("--load-clients", default="1,5,10,25,50")
    parser.add_argument("--load-per-client", type=int, default=20)
    parser.add_argument("--output", default=str(OUTPUT_DIR))
    args = parser.parse_args()

    out_dir = Path(args.output)
    out_dir.mkdir(parents=True, exist_ok=True)
    bench = find_bench(args.bench)
    threads_list = [int(x) for x in args.threads.split(",") if x.strip()]
    threads_csv = args.threads

    print("=== Замеры: parallel_search ===")
    search_out = run_bench(bench, "search", str(args.reps), threads_csv)
    search_rows = parse_rows(search_out)

    print("\n=== Замеры: parallel_report ===")
    report_out = run_bench(bench, "report", str(args.reps), threads_csv)
    report_rows = parse_rows(report_out)

    print("\n=== Замеры: сервер (load) ===")
    loads: List[LoadResult] = []
    for c in args.load_clients.split(","):
        c = c.strip()
        if not c:
            continue
        try:
            txt = run_bench(bench, "load", c, str(args.load_per_client))
            loads.append(parse_load(txt, int(c), args.load_per_client))
        except RuntimeError as e:
            print(f"  [пропуск load {c}] {e}")

    print("\n=== Графики ===")
    plot_speedup_comparison(search_rows, report_rows, out_dir / "parallel_speedup_curves.png")
    plot_time_comparison(search_rows, report_rows, threads_list, out_dir / "parallel_time_bars.png")
    plot_speedup_bars(search_rows, report_rows, out_dir / "parallel_best_speedup.png")
    plot_load_scaling(loads, out_dir / "parallel_server_scaling.png")
    plot_summary_infographic(search_rows, report_rows, loads, out_dir / "parallel_summary_table.png")
    write_summary_txt(out_dir / "parallel_summary.txt", search_rows, report_rows, loads, args.reps)

    # JSON для отчёта
    data = {
        "search": [asdict(r) for r in search_rows],
        "report": [asdict(r) for r in report_rows],
        "load": [asdict(l) for l in loads],
    }
    json_path = out_dir / "parallel_results.json"
    json_path.write_text(json.dumps(data, indent=2, ensure_ascii=False), encoding="utf-8")
    print(f"  → {json_path}")
    print("\nГотово. Смотрите scripts/output/parallel_*.png")


if __name__ == "__main__":
    main()
