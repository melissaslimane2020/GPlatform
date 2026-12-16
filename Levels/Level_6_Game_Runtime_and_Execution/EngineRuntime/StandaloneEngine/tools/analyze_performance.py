#!/usr/bin/env python3
"""Summarize GPlatform Engine benchmark JSON and flag scaling regressions."""
from __future__ import annotations

import argparse
import json
import statistics
import sys
from collections import defaultdict
from pathlib import Path


def median_range(rows, key):
    values = [float(row[key]) for row in rows if key in row]
    if not values:
        return None
    return {
        "median": statistics.median(values),
        "min": min(values),
        "max": max(values),
        "spread": max(values) - min(values),
    }


def analyze(report):
    samples = report.get("samples")
    if not isinstance(samples, list) or not samples:
        raise ValueError("report has no samples")
    grouped = defaultdict(list)
    for sample in samples:
        grouped[int(sample["workers"])].append(sample)

    baseline_workers = min(grouped)
    baseline = statistics.median(
        float(row["task_throughput_per_second"])
        for row in grouped[baseline_workers]
    )
    results = []
    for workers in sorted(grouped):
        rows = grouped[workers]
        task = median_range(rows, "task_throughput_per_second")
        event = median_range(rows, "event_throughput_per_second")
        alloc = median_range(rows, "allocation_operations_per_second")
        task_p95_values = [float(row["task_latency_ns"]["p95"]) for row in rows]
        event_p95_values = [float(row["event_latency_ns"]["p95"]) for row in rows]
        cpu = median_range(rows, "cpu_percent_one_core_equivalent")
        rss = median_range(rows, "peak_rss_bytes")
        scaling = task["median"] / baseline if baseline else 0.0
        efficiency = scaling / (workers / baseline_workers)
        phase_medians = {
            "tasks": statistics.median(float(row["task_wall_ms"]) for row in rows),
            "events": statistics.median(float(row["event_wall_ms"]) for row in rows),
            "allocations": statistics.median(float(row["allocation_wall_ms"]) for row in rows),
        }
        dominant = max(phase_medians, key=phase_medians.get)
        results.append({
            "workers": workers,
            "samples": len(rows),
            "task_throughput_per_second": task,
            "event_throughput_per_second": event,
            "allocation_operations_per_second": alloc,
            "task_latency_p95_ns_median": statistics.median(task_p95_values),
            "event_latency_p95_ns_median": statistics.median(event_p95_values),
            "cpu_percent_one_core_equivalent": cpu,
            "peak_rss_bytes": rss,
            "task_scaling_factor_vs_baseline": scaling,
            "parallel_efficiency": efficiency,
            "phase_median_ms": phase_medians,
            "dominant_measured_phase": dominant,
            "warnings": (
                ["task throughput regressed versus the one-worker baseline"]
                if workers > baseline_workers and scaling < 0.9 else []
            ) + (
                ["parallel efficiency below 50%; investigate contention, scheduling, or memory bandwidth"]
                if workers > baseline_workers and efficiency < 0.5 else []
            ),
        })
    return {
        "schema": "gplatform.engine.performance.analysis.v1",
        "source_schema": report.get("schema"),
        "host": report.get("host", {}),
        "workload": report.get("workload", {}),
        "repeat_count": report.get("repeat_count"),
        "warmup_count": report.get("warmup_count"),
        "method": "median and min/max over raw samples; bottleneck labels are phase-level heuristics, not a sampling profiler",
        "results": results,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path, help="benchmark report JSON")
    parser.add_argument("--json", action="store_true", help="emit machine-readable analysis JSON")
    args = parser.parse_args()
    try:
        report = json.loads(args.report.read_text(encoding="utf-8"))
        result = analyze(report)
    except (OSError, json.JSONDecodeError, KeyError, TypeError, ValueError) as exc:
        print(f"performance analysis error: {exc}", file=sys.stderr)
        return 2
    if args.json:
        print(json.dumps(result, indent=2, sort_keys=True))
        return 0
    print("GPlatform Engine performance analysis")
    print(f"Host: {result['host']}")
    print(f"Workload: {result['workload']}; repeats={result['repeat_count']}; warmups={result['warmup_count']}")
    for row in result["results"]:
        print(
            f"\nworkers={row['workers']} samples={row['samples']} "
            f"tasks/s median={row['task_throughput_per_second']['median']:.0f} "
            f"range=[{row['task_throughput_per_second']['min']:.0f},"
            f"{row['task_throughput_per_second']['max']:.0f}] "
            f"scaling={row['task_scaling_factor_vs_baseline']:.2f}x "
            f"efficiency={row['parallel_efficiency']:.1%}"
        )
        print(
            f"  events/s={row['event_throughput_per_second']['median']:.0f}; "
            f"allocations/s={row['allocation_operations_per_second']['median']:.0f}; "
            f"task p95={row['task_latency_p95_ns_median']:.0f} ns; "
            f"event p95={row['event_latency_p95_ns_median']:.0f} ns"
        )
        print(
            f"  CPU={row['cpu_percent_one_core_equivalent']['median']:.1f}% one-core-equivalent; "
            f"process peak RSS={row['peak_rss_bytes']['median'] / (1024 * 1024):.1f} MiB"
        )
        print(f"  dominant measured phase: {row['dominant_measured_phase']} ({row['phase_median_ms']})")
        for warning in row["warnings"]:
            print(f"  WARNING: {warning}")
    print("\nNote: phase-level diagnosis only; use a native sampling profiler to identify function-level hotspots.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
