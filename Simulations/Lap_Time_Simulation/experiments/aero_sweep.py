"""Aero sweep: vary downforce (ClA) and drag (CdA) on `run_events.build_ev27()` and
compare accel, skidpad, endurance, energy, and FSAE points, plotted in CUFR brand style.

Every other car parameter (motor, mass, ratio, tire grip scale, battery, inertia) comes
from build_ev27(), so this sweeps around whatever run_events.py is currently set to.

Endurance here is one lap x LAPS with a fresh, full pack and no ECMS (the same shortcut
`sweeps.CompetitionEvaluator` takes), not run_events.py's 22-lap ECMS run -- absolute
endurance/efficiency numbers will differ from run_events.py, but the aero trends are
what this is for. Aero mass is not modelled: more ClA costs nothing in weight here.

Outputs: figures to the screen and to experiments/output_data/aero_sweep_*.png, and
the raw grid to experiments/output_data/aero_sweep_results.csv.
"""

import os
import sys
from pathlib import Path

import matplotlib.pyplot as plt
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from lap_sim import (
    ACCEL_EVENT,
    ENDURANCE_EVENT,
    FSAE_EV,
    SKIDPAD_EVENT,
    CompetitionScorer,
    LapSimulator,
    branding,
)
from lap_sim.sweeps import grid_sweep
from lap_sim.vehicle import Aero
from run_events import DX, LAPS, TEMP_START, build_ev27

ENDURANCE_DX = 0.5  # matches run_events.py's endurance resolution
BASELINE = build_ev27().aero


def _grid_with_baseline(values: np.ndarray, baseline: float, step: float) -> np.ndarray:
    """`values` with the baseline added so the current car is an actual grid cell; grid
    points closer than half a step to it are dropped so no sliver cells appear."""
    keep = values[np.abs(values - baseline) >= step / 2]
    return np.unique(np.round(np.r_[keep, baseline], 3))


CLA_VALUES = _grid_with_baseline(np.arange(0.0, 4.51, 0.5), BASELINE.cla, 0.5)
CDA_VALUES = _grid_with_baseline(np.arange(1.1, 2.31, 0.2), BASELINE.cda, 0.2)
OUTPUT_DIR = Path(__file__).resolve().parent / "output_data"


def _car(cla: float, cda: float):
    # Fresh car (and so fresh Battery) per event, so pack state never carries between runs
    car = build_ev27()
    car = car.replace(aero=Aero(cda=cda, cla=cla))
    if car.battery is not None:
        car.battery._T = TEMP_START
    return car


def evaluate(cla: float, cda: float) -> dict:
    """Run accel, skidpad, and endurance for one aero config and score it. Module-level
    so `grid_sweep` can send it to worker processes."""
    accel_time = LapSimulator(FSAE_EV, ACCEL_EVENT, _car(cla, cda), dx=DX).run().split_time(1, 2)
    skidpad_time = (
        LapSimulator(FSAE_EV, SKIDPAD_EVENT, _car(cla, cda), dx=DX).run().split_time(2, 3)
    )
    endur = LapSimulator(FSAE_EV, ENDURANCE_EVENT, _car(cla, cda), dx=ENDURANCE_DX).run()
    endurance_time = endur.lap_time * LAPS
    energy_wh = endur.stats.avg_electric * endurance_time / 3600.0
    score = CompetitionScorer().score(
        accel_time, skidpad_time, endurance_time * 0.8 / LAPS, endurance_time, energy_wh
    )
    return {
        "accel_time": accel_time,
        "skidpad_time": skidpad_time,
        "endurance_time": endurance_time,
        "energy_kwh": energy_wh / 1e3,
        "top_speed_kmh": float(endur.vv.max() * 3.6),
        "pts_accel": score.accel,
        "pts_skidpad": score.skidpad,
        "pts_autocross": score.autocross,
        "pts_endurance": score.endurance,
        "pts_efficiency": score.efficiency,
        "pts_total": score.total,
    }


def _grid(df, column: str) -> np.ndarray:
    """(n_cda, n_cla) array of `column`, for pcolormesh(CLA_VALUES, CDA_VALUES, ...)."""
    return df.pivot(index="cda", columns="cla", values=column).loc[CDA_VALUES, CLA_VALUES].values


# (column, panel title, colorbar label, format, higher_is_better)
HEATMAP_PANELS = [
    ("pts_total", "Total points", "points", "{:.1f}", True),
    ("accel_time", "Acceleration", "time (s)", "{:.3f}", False),
    ("skidpad_time", "Skidpad", "time (s)", "{:.3f}", False),
    ("endurance_time", f"Endurance ({LAPS} laps)", "time (s)", "{:.0f}", False),
    ("energy_kwh", "Endurance energy", "energy (kWh)", "{:.2f}", False),
    ("pts_efficiency", "Efficiency", "points", "{:.1f}", True),
]


# The headline subset: overall result plus the two events aero moves most
KEY_HEATMAP_COLUMNS = ("pts_total", "accel_time", "endurance_time")


def plot_heatmaps(
    df, car_name: str, panels=HEATMAP_PANELS, title="Aero sweep: event performance", n_cols=3
):
    """Small multiples, one per metric, over the ClA x CdA grid, `n_cols` per row (1 for
    a vertical stack). Darker is always the better end, so the panels read the same
    way; the baseline car is ringed and the best cell of each panel is starred and
    labelled."""
    n_rows = int(np.ceil(len(panels) / n_cols))
    fig, axes = plt.subplots(
        n_rows, n_cols, figsize=(max(8.0, 5.0 * n_cols), 1.5 + 4.0 * n_rows), squeeze=False
    )
    for ax in axes.flat[len(panels) :]:
        ax.set_visible(False)
    best_total = df.loc[df["pts_total"].idxmax()]
    for ax, (col, title_, unit, fmt, higher_better) in zip(axes.flat, panels):
        z = _grid(df, col)
        cmap = branding.SEQUENTIAL_CMAP if higher_better else branding.SEQUENTIAL_CMAP.reversed()
        mesh = ax.pcolormesh(
            CLA_VALUES,
            CDA_VALUES,
            z,
            cmap=cmap,
            shading="nearest",
            edgecolors=branding.BACKGROUND,
            linewidth=1.0,
        )
        cbar = fig.colorbar(mesh, ax=ax, pad=0.02)
        cbar.set_label(f"{unit}  (darker = better)", color=branding.INK_BLACK)
        cbar.outline.set_visible(False)

        best = df.loc[df[col].idxmax() if higher_better else df[col].idxmin()]
        ax.plot(
            best["cla"],
            best["cda"],
            marker="*",
            markersize=15,
            color=branding.BACKGROUND,
            markeredgecolor=branding.INK_BLACK,
            markeredgewidth=1.0,
            linestyle="none",
        )
        ax.annotate(
            fmt.format(best[col]),
            (best["cla"], best["cda"]),
            xytext=(0, 10),
            textcoords="offset points",
            ha="center",
            va="bottom",
            size=9,
            weight="bold",
            color=branding.BACKGROUND,
            bbox=dict(boxstyle="round,pad=0.2", fc=branding.INK_BLACK, ec="none"),
        )
        ax.plot(
            BASELINE.cla,
            BASELINE.cda,
            marker="o",
            markersize=13,
            markerfacecolor="none",
            markeredgecolor=branding.BACKGROUND,
            markeredgewidth=2.5,
            linestyle="none",
        )
        ax.plot(
            BASELINE.cla,
            BASELINE.cda,
            marker="o",
            markersize=13,
            markerfacecolor="none",
            markeredgecolor=branding.INK_BLACK,
            markeredgewidth=1.0,
            linestyle="none",
        )
        ax.set_title(title_)
        ax.set_xlabel("ClA (downforce)")
        ax.set_ylabel("CdA (drag)")
        ax.grid(False)

    legend_handles = [
        plt.Line2D(
            [],
            [],
            marker="o",
            markersize=11,
            markerfacecolor="none",
            markeredgecolor=branding.INK_BLACK,
            linestyle="none",
            label=f"Current car (ClA {BASELINE.cla:g}, CdA {BASELINE.cda:g})",
        ),
        plt.Line2D(
            [],
            [],
            marker="*",
            markersize=13,
            markerfacecolor=branding.BACKGROUND,
            markeredgecolor=branding.INK_BLACK,
            linestyle="none",
            label="Best in each panel",
        ),
    ]
    fig.legend(handles=legend_handles, loc="lower center", ncol=2, bbox_to_anchor=(0.5, 0.0))
    branding.header(
        fig,
        title,
        f"{car_name}  |  best total: {best_total['pts_total']:.1f} pts at "
        f"ClA {best_total['cla']:g}, CdA {best_total['cda']:g}",
    )
    # Header and legend are a fixed height, so their share of the figure grows as it shrinks
    height = fig.get_figheight()
    fig.tight_layout(rect=(0, 0.4 / height, 1, 1 - branding.HEADER_HEIGHT_IN / height))
    return fig


# (column, panel title)
POINTS_PANELS = [
    ("pts_total", "Total points"),
    ("pts_accel", "Acceleration points"),
    ("pts_skidpad", "Skidpad points"),
    ("pts_autocross", "Autocross points"),
    ("pts_endurance", "Endurance points"),
    ("pts_efficiency", "Efficiency points"),
]


def plot_points_vs_downforce(df, car_name: str):
    """Small multiples of points vs. ClA, one per event. The line is the current CdA;
    the band behind it spans every CdA in the sweep, so its height shows how much drag
    matters next to downforce."""
    fig, axes = plt.subplots(2, 3, figsize=(15, 8.5), sharex=True)
    baseline_rows = df[np.isclose(df["cda"], BASELINE.cda)].sort_values("cla")
    by_cla = df.groupby("cla")
    for ax, (col, title) in zip(axes.flat, POINTS_PANELS):
        lo, hi = by_cla[col].min(), by_cla[col].max()
        band = ax.fill_between(
            lo.index,
            lo.values,
            hi.values,
            color=branding.POWDER_BLUE,
            linewidth=0,
            label=f"CdA {CDA_VALUES.min():g}-{CDA_VALUES.max():g}",
        )
        (line,) = ax.plot(
            baseline_rows["cla"],
            baseline_rows[col],
            color=branding.BALTIC_BLUE,
            marker="o",
            markersize=5,
            label=f"CdA {BASELINE.cda:g} (current)",
        )
        ax.axvline(BASELINE.cla, color=branding.GRAY, linestyle="--", linewidth=1.0)
        current = baseline_rows[np.isclose(baseline_rows["cla"], BASELINE.cla)][col].iloc[0]
        ax.annotate(
            f"{current:.1f}",
            (BASELINE.cla, current),
            xytext=(6, -12),
            textcoords="offset points",
            size=9,
            weight="bold",
            color=branding.INK_BLACK,
        )
        ax.set_title(title)
        ax.set_ylabel("points")
        ax.margins(x=0.02)
    for ax in axes[-1]:
        ax.set_xlabel("ClA (downforce)")
    axes.flat[0].text(
        BASELINE.cla,
        1.0,
        " current ClA",
        transform=axes.flat[0].get_xaxis_transform(),
        color=branding.GRAY,
        size=8,
        va="top",
    )
    fig.legend(handles=[line, band], loc="lower center", ncol=2, bbox_to_anchor=(0.5, 0.0))
    branding.header(fig, "Aero sweep: points by event", car_name)
    fig.tight_layout(rect=(0, 0.04, 1, 0.86))
    return fig


# ClA values compared in the endurance speed-trace figure (at the current CdA): no aero,
# the current car, and the top of the sweep. Kept to three so adjacent lines stay
# distinguishable on the single-hue ramp.
TRACE_CLA_VALUES = sorted({0.0, BASELINE.cla, 4.5})


def plot_endurance_speed_traces(car_name: str, cla_values=TRACE_CLA_VALUES):
    """One endurance lap's speed vs. distance for a few ClA values at the current CdA,
    with a lower panel of each run's speed minus the current car's, so small
    differences (corner minimums, top speeds on the straights) are readable.

    ClA is ordered, so lines step light->dark along the brand sequential ramp (its
    light end skipped so every line keeps >= 3:1 contrast on white)."""
    results = {
        cla: LapSimulator(FSAE_EV, ENDURANCE_EVENT, _car(cla, BASELINE.cda), dx=ENDURANCE_DX).run()
        for cla in cla_values
    }
    base = results[BASELINE.cla]
    colors = branding.SEQUENTIAL_CMAP(np.linspace(0.55, 1.0, len(cla_values)))

    fig, (ax_v, ax_d) = plt.subplots(
        2, 1, figsize=(15, 8.5), sharex=True, gridspec_kw={"height_ratios": [2, 1]}
    )
    for (cla, result), color in zip(results.items(), colors):
        is_base = cla == BASELINE.cla
        label = (
            f"ClA {cla:g}{' (current)' if is_base else ''}: lap {result.lap_time:.2f} s, "
            f"top {result.vv.max() * 3.6:.0f} km/h"
        )
        width = 2.0 if is_base else 1.4
        ax_v.plot(result.x, result.vv * 3.6, color=color, linewidth=width, label=label)
        # Every run shares the track and dx, so the points line up one-to-one
        ax_d.plot(result.x, (result.vv - base.vv) * 3.6, color=color, linewidth=width)

    ax_v.set_ylabel("Speed (km/h)")
    ax_v.set_title(f"Endurance lap speed, CdA {BASELINE.cda:g}")
    # Above the plot, beside the title, so it never covers a trace
    ax_v.legend(loc="lower right", bbox_to_anchor=(1.0, 1.0), ncol=len(cla_values), fontsize=9)
    ax_d.axhline(0.0, color=branding.GRAY, linewidth=1.0)
    ax_d.set_ylabel("Speed vs. current (km/h)")
    ax_d.set_xlabel("Distance around lap (m)")
    ax_d.set_title("Difference from the current car")
    for ax in (ax_v, ax_d):
        ax.margins(x=0.005)
    branding.header(fig, "Aero sweep: endurance speed trace", car_name)
    fig.tight_layout(rect=(0, 0, 1, 0.86))
    return fig


def main():
    branding.apply_style()
    if not branding.HAS_BRAND_FONTS:
        print(
            "Note: Bebas Neue / Montserrat not found; using fallback fonts. Install them or "
            "put the .ttf files in Lap_Time_Simulation/fonts/ for the full brand look."
        )

    car_name = build_ev27().name
    motor = build_ev27().drivetrain.motor.name
    param_grid = {"cla": CLA_VALUES, "cda": CDA_VALUES}
    n_runs = len(CLA_VALUES) * len(CDA_VALUES)
    n_workers = max(1, min(n_runs, (os.cpu_count() or 2) - 2))
    print(f"Sweeping {n_runs} aero configs on {n_workers} workers...")
    df = grid_sweep(param_grid, evaluate, n_workers=n_workers)

    OUTPUT_DIR.mkdir(exist_ok=True)
    df.to_csv(OUTPUT_DIR / "aero_sweep_results.csv", index=False)

    base = df[np.isclose(df["cla"], BASELINE.cla) & np.isclose(df["cda"], BASELINE.cda)].iloc[0]
    best = df.loc[df["pts_total"].idxmax()]
    for label, row in (("Current", base), ("Best", best)):
        print(
            f"[{label:<7}] ClA {row['cla']:.2f}, CdA {row['cda']:.2f}: "
            f"accel {row['accel_time']:.3f} s, skidpad {row['skidpad_time']:.3f} s, "
            f"endurance {row['endurance_time']:.1f} s, energy {row['energy_kwh']:.2f} kWh, "
            f"total {row['pts_total']:.1f} pts"
        )

    subtitle = f"{car_name} ({motor})"
    figs = {
        "heatmaps": plot_heatmaps(df, subtitle),
        "heatmaps_key": plot_heatmaps(
            df,
            subtitle,
            panels=[p for p in HEATMAP_PANELS if p[0] in KEY_HEATMAP_COLUMNS],
            title="Aero sweep: points, accel, endurance",
        ),
        "points": plot_points_vs_downforce(df, subtitle),
        "endurance_speed": plot_endurance_speed_traces(subtitle),
    }
    for name, fig in figs.items():
        fig.savefig(OUTPUT_DIR / f"aero_sweep_{name}.png", dpi=200)
    print(f"Saved figures and CSV to {OUTPUT_DIR}")

    plt.show()


if __name__ == "__main__":
    main()
