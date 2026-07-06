"""
visualize.py

Reads telemetry.csv (and telemetry_healing.csv) produced by the C++
ProcessMonitor daemon and plots CPU% / memory trends per process, with
anomaly points and self-healing events marked.

Usage:
    python scripts/visualize.py --telemetry telemetry.csv --healing telemetry_healing.csv
"""

import argparse
from pathlib import Path

import pandas as pd
import matplotlib.pyplot as plt


def plot_process(df: pd.DataFrame, healing_df: pd.DataFrame, process_name: str, out_dir: Path):
    sub = df[df["process_name"] == process_name].copy()
    sub["timestamp"] = pd.to_datetime(sub["timestamp"])
    sub = sub.sort_values("timestamp")

    fig, (ax1, ax2) = plt.subplots(2, 1, figsize=(10, 7), sharex=True)

    ax1.plot(sub["timestamp"], sub["cpu_percent"], color="#4C72B0", label="CPU %")
    anomalies = sub[sub["anomaly_flag"] == 1]
    ax1.scatter(anomalies["timestamp"], anomalies["cpu_percent"], color="#C44E52",
                zorder=5, label="Anomaly flagged")
    ax1.set_ylabel("CPU %")
    ax1.set_title(f"{process_name} — CPU usage over time")
    ax1.legend()

    ax2.plot(sub["timestamp"], sub["memory_mb"], color="#55A868", label="Memory (MB)")
    ax2.scatter(anomalies["timestamp"], anomalies["memory_mb"], color="#C44E52",
                zorder=5, label="Anomaly flagged")
    ax2.set_ylabel("Memory (MB)")
    ax2.set_xlabel("Time")
    ax2.set_title(f"{process_name} — Memory usage over time")
    ax2.legend()

    if healing_df is not None and not healing_df.empty:
        proc_heals = healing_df[healing_df["process_name"] == process_name]
        for _, row in proc_heals.iterrows():
            ts = pd.to_datetime(row["timestamp"])
            ax1.axvline(ts, color="black", linestyle="--", alpha=0.6)
            ax1.annotate(row["action"], (ts, ax1.get_ylim()[1] * 0.95),
                         rotation=90, fontsize=8, va="top")

    fig.tight_layout()
    out_path = out_dir / f"{process_name.replace('.', '_')}_telemetry.png"
    fig.savefig(out_path, dpi=150)
    print(f"Saved {out_path}")
    plt.close(fig)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--telemetry", default="telemetry.csv")
    parser.add_argument("--healing", default="telemetry_healing.csv")
    parser.add_argument("--out-dir", default="plots")
    args = parser.parse_args()

    telemetry_path = Path(args.telemetry)
    if not telemetry_path.exists():
        print(f"No telemetry file found at {telemetry_path}. "
              f"Run the daemon on Windows first to produce one.")
        return

    out_dir = Path(args.out_dir)
    out_dir.mkdir(exist_ok=True)

    df = pd.read_csv(telemetry_path)
    healing_path = Path(args.healing)
    healing_df = pd.read_csv(healing_path) if healing_path.exists() else None

    for process_name in df["process_name"].unique():
        plot_process(df, healing_df, process_name, out_dir)


if __name__ == "__main__":
    main()
