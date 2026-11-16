#!/usr/bin/env python3
"""Fuse blow-time analysis.

Reads run CSVs written by pc/fuse_logger.py. The "overview" mode writes one summary CSV with a row per run:

    path          run's folder relative to the deepest folder all runs share (blank if they share one)
    file          run CSV name (includes the run timestamp)
    blow_time_s   time from the first sample with |I| above the threshold to the next sample at or below it
    rms_A         RMS current over that same interval
    error         why the run has no result (blank when it has one)

Only the first above-threshold interval of each run is used. Runs that start above the threshold,
never exceed it, or never fall back below it get empty result cells and the reason in "error".

The "detailed" mode writes, for each run, only the samples of that first interval (every original
column) to <output folder>/<path>/<name>_truncated.csv. Runs with an error get no file.

The "overlay" mode plots that first interval of every run on one current-vs-time plot, each shifted so
it starts at t=0, coloured by the part of the file name before the first underscore (3mm_<timestamp>
-> 3mm, whatever folder it is in). The plot is opened and, if a file is chosen, saved as an image.

The "fuse curve" mode plots blow time vs current on log-log axes, one point per run, grouped by the same
name as overlay, and fits each group with a lumped thermal model of the fuse: I^2*R heating against
cooling proportional to temperature rise, melting at a fixed temperature. The fuse's heat is split
between up to MAX_TIME_CONSTANTS parts (e.g. the element, the body, the holder and cables), each with
its own time constant tau_k and share a_k (the shares add to 1). In units of A^2 each part follows
du_k/dt = (I(t)^2 - u_k) / tau_k, and the fuse blows when u = sum(a_k * u_k) reaches I_min^2. For a
constant current I that gives the curve

    I = I_min / sqrt(sum(a_k * (1 - exp(-t / tau_k))))

which goes vertical at the minimum fusing current I_min and tends to I^2*t = constant at high current.
With one time constant it is t = tau * ln(I^2 / (I^2 - I_min^2)).

The fit simulates u over each run's whole current trace, so a ramp or a spike at the end of a run adds
heat exactly as the model says it would, and every run counts equally. The model blows the fuse at the
measured blow time when u reached I_min^2 at that moment, so the fit chooses the tau_k, a_k and I_min that
make sqrt(u at the blow time) as close to I_min as possible for every run (least squares on its log).
The misfit is therefore measured in current, not time: near I_min the curve is almost vertical, so a
current error of a few percent can be a time error of several times, which would otherwise dominate.
A model with k time constants has 2k parameters, so a group can only use k of them if it has at least
2k + 1 runs. By default (--time-constants auto) each group gets the number, up to MAX_TIME_CONSTANTS,
with the lowest BIC (Bayesian information criterion): an extra time constant is only kept when it
improves the misfit by more than its two extra parameters would by chance. --time-constants N forces N
wherever the group has enough runs.

Each run is plotted at its equivalent current: the constant current that would leave the fuse in the same
thermal state at the measured blow time. That is the RMS for runs much shorter than every tau_k and weights
the end of the run (including any final spike) more for longer ones. A point's horizontal distance from
its curve is exactly that run's misfit. The curve is solid over the measured currents and dashed where it
is extrapolated. Groups with fewer than MIN_FIT_POINTS runs, or currents spanning less than MIN_FIT_SPAN,
get no fit and are plotted at their RMS.

An optional blow-time limit discards longer runs in every mode: overview lists them with the reason in
"error", detailed writes no file for them and overlay and fuse curve leave them out.

    python analyze_runs.py                                        # choose mode, runs and output in dialogs
    python analyze_runs.py ..\\logs\\test2 -o out.csv                 # overview, no dialogs
    python analyze_runs.py ..\\logs --mode detailed -o truncated_runs  # detailed, no dialogs
    python analyze_runs.py ..\\logs --mode overlay -o overlay.png      # overlay, no dialogs
    python analyze_runs.py ..\\logs --mode curve -o curves.png         # fuse curve, no dialogs
    python analyze_runs.py --threshold 1.0 --max-blow-time 10      # options also work with the dialogs
"""

import argparse
import csv
import importlib.util
import os
import re
import sys
from pathlib import Path

if importlib.util.find_spec("numpy") is None:
    sys.exit(f'numpy is missing for this Python ({sys.executable}). Install it with:  "{sys.executable}" -m pip install numpy')

import numpy as np  # noqa: E402

SCRIPT_DIR = Path(__file__).resolve().parent
DEFAULT_LOG_DIR = SCRIPT_DIR.parent / "logs"
DEFAULT_THRESHOLD_A = 0.5
OUT_COLUMNS = ["path", "file", "blow_time_s", "rms_A", "error"]
TRUNCATED_SUFFIX = "_truncated"
MIN_FIT_SPAN = 1.2  # fuse curve mode: max/min RMS current a group needs before it gets a fit
MIN_FIT_POINTS = 3  # fuse curve mode: runs a group needs before it gets a fit (the model has 2 parameters)
MAX_TIME_CONSTANTS = 3  # fuse curve mode: most thermal time constants in a group's model
TAU_RANGE_S = (0.002, 1000.0)  # fuse curve mode: range searched for each time constant


def first_event(t, i, threshold):
    """Returns (start, end, problem) sample indices of the first interval with |i| > threshold.

    start is the first sample above the threshold, end the next sample at or below it. The interval is
    [t[start], t[end]). problem is None, or a reason the run has no usable interval.
    """
    above = np.abs(i) > threshold
    if above[0]:
        return None, None, f"starts above the threshold ({i[0]:.3f} A at t={t[0]:.4f} s)"
    rises = np.flatnonzero(above)
    if rises.size == 0:
        return None, None, f"never goes above the threshold (max |I| {np.abs(i).max():.3f} A)"
    start = rises[0]
    falls = np.flatnonzero(~above[start:])
    if falls.size == 0:
        return None, None, f"goes above the threshold at t={t[start]:.4f} s and never falls back below it"
    return start, start + falls[0], None


def count_events(i, threshold):
    above = (np.abs(i) > threshold).astype(np.int8)
    return int(np.count_nonzero(np.diff(above) == 1) + above[0])


class NotARun(Exception):
    pass


def read_run(csv_path, channel):
    """Returns (header, rows, t, i, gap). rows are the CSV's own text fields, minus rows that don't parse."""
    with open(csv_path, newline="") as f:
        reader = csv.reader(f)
        header = next(reader, [])
        if "t_s" not in header or channel not in header:
            raise NotARun(f"not a fuse_logger run CSV (needs columns t_s and {channel})")
        cols = [header.index("t_s"), header.index(channel), header.index("gap") if "gap" in header else None]
        rows, values = [], []
        for row in reader:  # a run cut off mid-write can end in a partial row
            try:
                values.append([float(row[c]) if c is not None else 1.0 for c in cols])
            except (ValueError, IndexError):
                continue
            rows.append(row)
    values = np.array(values, dtype=float).reshape(-1, 3)
    keep = np.isfinite(values).all(axis=1)
    rows = [row for row, k in zip(rows, keep) if k]
    t, i, gap = values[keep].T
    return header, rows, t, i, gap


def analyze(csv_path, threshold, channel):
    """Returns (blow_time_s, rms_A, warnings, event); the first two are None when the run has no usable
    interval. event is (header, rows) with only the interval's samples, or None.
    """
    header, rows, t, i, gap = read_run(csv_path, channel)
    if t.size < 2:
        return None, None, ["fewer than 2 samples"], None

    start, end, problem = first_event(t, i, threshold)
    if problem:
        return None, None, [problem], None

    # Each sample holds until the next one, so the weights sum to exactly the blow time and a missed
    # conversion doesn't skew the RMS
    dt = np.diff(t[start : end + 1])
    blow_time = t[end] - t[start]
    rms = float(np.sqrt(np.sum(i[start:end] ** 2 * dt) / blow_time))

    warnings = []
    n_events = count_events(i, threshold)
    if n_events > 1:
        later_peak = np.max(np.abs(i[end:]))
        warnings.append(
            f"{n_events} intervals above the threshold; only the first ({t[start]:.4f}-{t[end]:.4f} s) is used, "
            f"later peak |I| {later_peak:.1f} A"
        )
    if np.any(gap[start : end + 1] > 1):
        warnings.append("ADC conversions were missed during the interval")
    return blow_time, rms, warnings, (header, rows[start:end])


def relative_folders(runs):
    """Maps each run to its folder relative to the deepest folder all runs share ('' when they share one)."""
    folders = [os.path.abspath(r.parent) for r in runs]
    try:
        common = os.path.commonpath(folders)
    except ValueError:  # runs on different drives: nothing in common
        return {r: Path(f).as_posix() for r, f in zip(runs, folders)}
    return {r: "" if f == common else Path(os.path.relpath(f, common)).as_posix() for r, f in zip(runs, folders)}


def runs_in(path):
    path = Path(path)
    if path.is_dir():
        # Skip detailed-mode output so it isn't re-analyzed if it was saved under the logs folder
        return sorted(p for p in path.rglob("*.csv") if p.is_file() and not p.stem.endswith(TRUNCATED_SUFFIX))
    return [path]


def pick_inputs_dialog(mode, max_blow_time):
    """Window for choosing the mode, the blow-time limit and the run files/folders. Returns
    (inputs, mode, max_blow_time); inputs is [] if the window is closed.
    """
    import tkinter as tk
    from tkinter import filedialog

    initial = DEFAULT_LOG_DIR if DEFAULT_LOG_DIR.is_dir() else Path.cwd()
    chosen = []
    result = []

    root = tk.Tk()
    root.title("Fuse analysis: choose runs")
    root.attributes("-topmost", True)
    root.after(200, lambda: root.attributes("-topmost", False))

    mode_var = tk.StringVar(value=mode)
    modes = tk.Frame(root)
    modes.pack(fill=tk.X, padx=8, pady=(8, 0))
    tk.Label(modes, text="Mode:").pack(anchor="w")
    for text, value in (
        ("Overview (one summary CSV)", "overview"),
        ("Detailed (each run's blow interval in its own CSV)", "detailed"),
        ("Overlay (plot all runs from t=0)", "overlay"),
        ("Fuse curve (blow time vs RMS current, log-log)", "curve"),
    ):
        tk.Radiobutton(modes, text=text, variable=mode_var, value=value).pack(anchor="w", padx=(12, 0))

    limit = tk.Frame(root)
    limit.pack(fill=tk.X, padx=8, pady=(6, 0))
    tk.Label(limit, text="Discard runs with a blow time over").pack(side=tk.LEFT)
    limit_var = tk.StringVar(value="" if max_blow_time is None else f"{max_blow_time:g}")
    tk.Entry(limit, textvariable=limit_var, width=8).pack(side=tk.LEFT, padx=4)
    tk.Label(limit, text="s  (blank keeps all runs)").pack(side=tk.LEFT)
    limit_error = tk.Label(limit, fg="red")
    limit_error.pack(side=tk.LEFT, padx=8)
    limit_value = [max_blow_time]

    tk.Label(root, text="Run CSVs and folders to analyze (folders are searched recursively):").pack(
        anchor="w", padx=8, pady=(8, 2)
    )
    listbox = tk.Listbox(root, width=90, height=14, selectmode=tk.EXTENDED)
    listbox.pack(fill=tk.BOTH, expand=True, padx=8)
    buttons = tk.Frame(root)
    buttons.pack(fill=tk.X, padx=8, pady=8)

    def add(paths):
        for path in paths:
            if path not in chosen:
                chosen.append(path)
                listbox.insert(tk.END, str(path) + (os.sep if path.is_dir() else ""))
        analyze_button.config(state=tk.NORMAL if chosen else tk.DISABLED)

    def add_files():
        files = filedialog.askopenfilenames(
            parent=root, title="Select run CSV files", initialdir=initial, filetypes=[("CSV", "*.csv")]
        )
        add([Path(f) for f in files])

    def add_folder():
        folder = filedialog.askdirectory(parent=root, title="Select a folder of runs", initialdir=initial)
        if folder:
            add([Path(folder)])

    def remove():
        for index in reversed(listbox.curselection()):
            listbox.delete(index)
            del chosen[index]
        analyze_button.config(state=tk.NORMAL if chosen else tk.DISABLED)

    def finish():
        text = limit_var.get().strip()
        try:
            limit_value[0] = float(text) if text else None
            if limit_value[0] is not None and not limit_value[0] > 0:
                raise ValueError
        except ValueError:
            limit_error.config(text="Enter a positive number of seconds, or leave it blank")
            return
        result.extend(chosen)
        root.destroy()

    tk.Button(buttons, text="Add files...", command=add_files).pack(side=tk.LEFT)
    tk.Button(buttons, text="Add folder...", command=add_folder).pack(side=tk.LEFT, padx=4)
    tk.Button(buttons, text="Remove selected", command=remove).pack(side=tk.LEFT)
    analyze_button = tk.Button(buttons, text="Analyze...", command=finish, state=tk.DISABLED)
    analyze_button.pack(side=tk.RIGHT)
    root.mainloop()
    return result, mode_var.get(), limit_value[0]


def pick_output_dialog(title="Save fuse analysis as", initialfile="fuse_analysis.csv", filetypes=(("CSV", "*.csv"),)):
    import tkinter as tk
    from tkinter import filedialog

    root = tk.Tk()
    root.withdraw()
    root.attributes("-topmost", True)
    out = filedialog.asksaveasfilename(
        parent=root,
        title=title,
        initialdir=SCRIPT_DIR,
        initialfile=initialfile,
        defaultextension=Path(initialfile).suffix,
        filetypes=list(filetypes),
    )
    root.destroy()
    return Path(out) if out else None


def pick_output_folder_dialog():
    import tkinter as tk
    from tkinter import filedialog

    root = tk.Tk()
    root.withdraw()
    root.attributes("-topmost", True)
    out = filedialog.askdirectory(parent=root, title="Folder to save the truncated runs in", initialdir=SCRIPT_DIR)
    root.destroy()
    return Path(out) if out else None


def write_truncated(output_dir, folder, run, event):
    header, rows = event
    path = output_dir.joinpath(folder, run.stem + TRUNCATED_SUFFIX + ".csv")
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(header)
        writer.writerows(rows)
    return path


def group_name(run):
    return run.stem.split("_", 1)[0]


def natural_key(text):
    """Sorts '3mm' before '10mm'."""
    return [int(part) if part.isdigit() else part.lower() for part in re.split(r"(\d+)", text)]


def plot_overlay(results, channel, output, show):
    import matplotlib

    if not show:
        matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    groups = {}
    for run, _, _, _, event in results:
        if event is not None:
            groups.setdefault(group_name(run), []).append(event)
    if not groups:
        sys.exit("No run has a usable interval; nothing to plot.")

    names = sorted(groups, key=natural_key)
    cmap = plt.get_cmap("tab10" if len(names) <= 10 else "tab20")
    fig, ax = plt.subplots(figsize=(11, 6))
    for k, name in enumerate(names):
        color = cmap(k % cmap.N)
        for n, (header, rows) in enumerate(groups[name]):
            t = np.array([float(row[header.index("t_s")]) for row in rows])
            i = np.array([float(row[header.index(channel)]) for row in rows])
            label = f"{name} ({len(groups[name])})" if n == 0 else None
            ax.plot(t - t[0], i, lw=1, alpha=0.8, color=color, label=label)
    n_runs = sum(len(g) for g in groups.values())
    ax.set_title(f"Current vs Fuse Blow Time of {n_runs} run(s)")
    ax.set_xlabel("Time (s)")
    ax.set_ylabel(f"Current {channel[:2].upper()} (A)")
    ax.grid(True, alpha=0.3)
    ax.legend(title="Group (runs)", loc="upper right")
    fig.tight_layout()
    if output is not None:
        output.parent.mkdir(parents=True, exist_ok=True)
        fig.savefig(output, dpi=150)
        print(f"Saved {output}")
    if show:
        plt.show()


def thermal_state(t, i, blow_time, tau):
    """The model's u (A^2) at blow_time for the trace (t, i), starting from u = 0, for one time constant.

    Each sample holds until the next one (the last until blow_time), and du/dt = (I^2 - u) / tau is solved
    exactly over each step.
    """
    t = t - t[0]
    ends = np.append(t[1:], blow_time)
    weights = -np.expm1(-np.diff(np.append(t, blow_time)) / tau) * np.exp(-(blow_time - ends) / tau)
    return np.sum(i**2 * weights)


def heating_fraction(time, taus, shares):
    """sum(a_k * (1 - exp(-t / tau_k))): the fraction of its final heat u a constant current reaches by t."""
    time = np.asarray(time, dtype=float)[..., None]
    return np.sum(shares * -np.expm1(-time / taus), axis=-1)


def nelder_mead(f, x0, step, iterations=400):
    """Minimises f from x0 with the Nelder-Mead simplex method (numpy only, so no scipy needed)."""
    simplex = [np.asarray(x0, dtype=float)]
    for k in range(len(x0)):
        x = simplex[0].copy()
        x[k] += step
        simplex.append(x)
    values = [f(x) for x in simplex]
    for _ in range(iterations):
        order = np.argsort(values)
        simplex = [simplex[k] for k in order]
        values = [values[k] for k in order]
        centre = np.mean(simplex[:-1], axis=0)
        reflected = centre + (centre - simplex[-1])
        fr = f(reflected)
        if fr < values[0]:
            expanded = centre + 2 * (centre - simplex[-1])
            fe = f(expanded)
            simplex[-1], values[-1] = (expanded, fe) if fe < fr else (reflected, fr)
        elif fr < values[-2]:
            simplex[-1], values[-1] = reflected, fr
        else:
            contracted = centre + 0.5 * (simplex[-1] - centre)
            fc = f(contracted)
            if fc < values[-1]:
                simplex[-1], values[-1] = contracted, fc
            else:
                simplex = [simplex[0] + 0.5 * (x - simplex[0]) for x in simplex]
                values = [f(x) for x in simplex]
    k = int(np.argmin(values))
    return simplex[k], values[k]


def thermal_table(traces, blow_times):
    """log(u) of each run (rows) for single time constants on fit_thermal's log grid (columns)."""
    taus = np.geomspace(TAU_RANGE_S[0], TAU_RANGE_S[1], 400)
    return np.log([[thermal_state(t, i, bt, tau) for tau in taus] for (t, i), bt in zip(traces, blow_times)])


def fit_thermal_best(traces, blow_times, requested):
    """Fits 1..MAX_TIME_CONSTANTS time constants (or exactly `requested`, as far as the run count allows)
    and keeps the fit with the lowest BIC. Returns fit_thermal's result plus a note on the choice.
    """
    table = thermal_table(traces, blow_times)
    n = len(blow_times)
    allowed = max(1, min(MAX_TIME_CONSTANTS, (n - 1) // 2))
    options = range(1, allowed + 1) if requested is None else [min(requested, allowed)]
    best = None
    for k in options:
        fit = fit_thermal(traces, blow_times, k, table)
        bic = n * np.log(max(np.mean(fit[4] ** 2), 1e-12)) + 2 * k * np.log(n)
        if best is None or bic < best[0]:
            best = (bic, k, fit)
    _, k, fit = best
    if requested is not None and k < requested:
        note = f"{k} of {requested} requested: {n} runs"
    elif requested is None and k < allowed:
        note = f"BIC chose {k} of up to {allowed}"
    elif requested is None and allowed < MAX_TIME_CONSTANTS:
        note = f"at most {allowed}: {n} runs"
    else:
        note = ""
    return fit, note


def fit_thermal(traces, blow_times, n_taus, log_u_table=None):
    """Fits n_taus time constants, their shares and I_min to a group of runs.

    Least squares on each run's log(sqrt(u at blow time) / I_min). For given tau_k and a_k the best
    log(I_min) is the mean of log(sqrt(u)), so only the tau_k and a_k are searched. Each run's single-tau
    state u(tau) is tabulated on a fine log grid once and interpolated, which keeps the search fast.
    Returns (taus, shares, i_min, equivalent currents, residuals, pinned); residuals are each run's
    log(sqrt(u) / I_min), and pinned means a tau_k sits at the edge of TAU_RANGE_S.
    """
    grid = np.linspace(np.log(TAU_RANGE_S[0]), np.log(TAU_RANGE_S[1]), 400)
    if log_u_table is None:
        log_u_table = thermal_table(traces, blow_times)

    def unpack(x):
        log_taus = np.clip(x[:n_taus], grid[0], grid[-1])
        logits = np.append(x[n_taus:], 0.0)
        shares = np.exp(logits - logits.max())
        return log_taus, shares / shares.sum()

    def residuals(x):
        log_taus, shares = unpack(x)
        u = np.array([np.interp(log_taus, grid, row) for row in log_u_table])
        log_i = 0.5 * np.log(np.exp(u) @ shares)
        return log_i - log_i.mean()

    def cost(x):
        return np.sum(residuals(x) ** 2)

    # Single tau: exact search over the grid. More: Nelder-Mead from many spread-out starts
    if n_taus == 1:
        x = np.array([grid[int(np.argmin([cost(np.array([g])) for g in grid]))]])
    else:
        rng = np.random.default_rng(0)
        best = None
        for _ in range(40):
            start = np.append(np.sort(rng.uniform(grid[0], grid[-1], n_taus)), rng.normal(0, 1, n_taus - 1))
            x, value = nelder_mead(cost, start, step=1.0)
            if best is None or value < best[1]:
                best = (x, value)
        x = best[0]

    log_taus, shares = unpack(x)
    order = np.argsort(log_taus)
    taus, shares = np.exp(log_taus[order]), shares[order]
    u = np.array([np.exp(np.interp(log_taus, grid, row)) @ unpack(x)[1] for row in log_u_table])
    i_min = np.exp(np.mean(0.5 * np.log(u)))
    current = np.sqrt(u / heating_fraction(blow_times, taus, shares))
    edge = np.any(np.abs(np.log(taus) - grid[0]) < 0.05) or np.any(np.abs(np.log(taus) - grid[-1]) < 0.05)
    return taus, shares, i_min, current, 0.5 * np.log(u) - np.log(i_min), edge


def plot_fuse_curves(results, channel, output, show, time_constants=None):
    import matplotlib

    if not show:
        matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib.ticker import FuncFormatter

    groups = {}
    for run, blow_time, rms, _, event in results:
        if blow_time is not None:
            header, rows = event
            t = np.array([float(row[header.index("t_s")]) for row in rows])
            i = np.abs(np.array([float(row[header.index(channel)]) for row in rows]))
            groups.setdefault(group_name(run), []).append((rms, blow_time, (t, i), run.stem))
    if not groups:
        sys.exit("No run has a usable interval; nothing to plot.")

    names = sorted(groups, key=natural_key)
    cmap = plt.get_cmap("tab10" if len(names) <= 10 else "tab20")
    fig, ax = plt.subplots(figsize=(10, 7))
    print("Thermal model fits, I = I_min / sqrt(sum(a_k * (1 - exp(-t / tau_k)))) at constant current;")
    print("misfit = how far each run's equivalent current is from the curve at its blow time:")
    for k_color, name in enumerate(names):
        # tab20 comes in light/dark pairs of one hue; take every other entry first so neighbours differ
        color = cmap(k_color % cmap.N) if cmap.N == 10 else cmap((2 * k_color + (2 * k_color) // 20) % 20)
        time = np.array([g[1] for g in groups[name]])
        current = np.array([g[0] for g in groups[name]])
        label = f"{name or '(no name)'}: {current.size} run(s)"
        if current.size >= MIN_FIT_POINTS and current.max() / current.min() >= MIN_FIT_SPAN:
            fit, choice = fit_thermal_best([g[2] for g in groups[name]], time, time_constants)
            taus, shares, i_min, current, residual, pinned = fit
            # Solid over the measured times and currents, dashed beyond them and on towards I_min
            curve_t = np.geomspace(time.min() / 2, min(max(2 * time.max(), 4 * taus.max()), 1e4), 500)
            curve_i = i_min / np.sqrt(heating_fraction(curve_t, taus, shares))
            ax.plot(curve_i, curve_t, color=color, lw=1, ls="--")
            measured = (curve_t >= time.min()) & (curve_t <= time.max())
            measured &= (curve_i >= current.min()) & (curve_i <= current.max())
            ax.plot(np.where(measured, curve_i, np.nan), curve_t, color=color, lw=1.5)
            label += f", I_min≈{i_min:.0f} A"
            note = "  (a tau is at the edge of its search: not located by the data)" if pinned else ""
            fewer = f" ({choice})" if choice else ""
            worst = int(np.argmax(np.abs(residual)))
            print(
                f"  {name:12s} n={current.size:2d}  I_min={i_min:6.1f} A  time constants{fewer}: "
                + ", ".join(f"{tau:.3g} s ({100 * a:.0f}%)" for tau, a in zip(taus, shares))
            )
            print(
                f"  {'':12s}       misfit typical {100 * np.sqrt(np.mean(residual**2)):.1f}%, largest "
                f"{100 * np.expm1(residual[worst]):+.1f}% ({groups[name][worst][3]}){note}"
            )
        else:
            label += ", no fit (RMS shown)"
            print(
                f"  {name:12s} n={current.size:2d}  no fit: needs {MIN_FIT_POINTS}+ runs spanning x{MIN_FIT_SPAN:g} "
                f"in current (has {current.min():.0f}-{current.max():.0f} A)"
            )
        ax.scatter(current, time, color=color, s=28, zorder=3, label=label)

    ax.set_xscale("log")
    ax.set_yscale("log")
    plain = FuncFormatter(lambda value, _: f"{value:g}")
    # Label only the 2s, 3s and 5s between decades so the ticks don't run into each other
    sparse = FuncFormatter(lambda value, _: f"{value:g}" if f"{value:.0e}"[0] in "235" else "")
    for axis in (ax.xaxis, ax.yaxis):
        axis.set_major_formatter(plain)
        axis.set_minor_formatter(sparse)
    ax.set_title("Estimated fuse curves (first blow interval of each run)")
    ax.set_xlabel("Equivalent constant current (A)")
    ax.set_ylabel("Blow time (s)")
    ax.grid(True, which="both", alpha=0.3)
    ax.legend(title="Group", loc="upper right", fontsize=9)
    fig.tight_layout()
    if output is not None:
        output.parent.mkdir(parents=True, exist_ok=True)
        fig.savefig(output, dpi=150)
        print(f"Saved {output}")
    if show:
        plt.show()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("inputs", nargs="*", help="run CSVs and/or folders of runs (default: choose in dialogs)")
    parser.add_argument("--mode", choices=["overview", "detailed", "overlay", "curve"], default="overview", help="default: overview")
    parser.add_argument(
        "-o",
        "--output",
        help="overview: summary CSV; detailed: output folder; overlay/curve: image file (default: choose in a dialog)",
    )
    parser.add_argument("--no-show", action="store_true", help="overlay/curve: save the plot without opening it")
    parser.add_argument("--threshold", type=float, default=DEFAULT_THRESHOLD_A, help="current threshold in A (default 0.5)")
    parser.add_argument(
        "--max-blow-time", type=float, metavar="S", help="discard runs whose blow time is over S seconds (default: keep all)"
    )
    parser.add_argument(
        "--time-constants",
        choices=["auto"] + [str(k) for k in range(1, MAX_TIME_CONSTANTS + 1)],
        default="auto",
        help="fuse curve: thermal time constants per group (default auto: chosen by BIC)",
    )
    parser.add_argument("--channel", choices=["i1_A", "i2_A"], default="i1_A", help="current column to analyze (default i1_A)")
    args = parser.parse_args()

    if args.inputs:
        inputs, mode, max_blow_time = [Path(p) for p in args.inputs], args.mode, args.max_blow_time
    else:
        inputs, mode, max_blow_time = pick_inputs_dialog(args.mode, args.max_blow_time)
    if not inputs:
        sys.exit("No runs chosen; nothing written.")
    runs, seen = [], set()
    for path in inputs:
        if not path.exists():
            print(f"WARNING: {path} does not exist; skipped")
            continue
        for run in runs_in(path):
            key = run.resolve()
            if key not in seen:
                seen.add(key)
                runs.append(run)
    if not runs:
        sys.exit("No run CSVs found.")

    if args.output:
        output = Path(args.output)
    elif mode == "overview":
        output = pick_output_dialog()
    elif mode == "detailed":
        output = pick_output_folder_dialog()
    else:
        title, initialfile = ("overlay plot", "fuse_overlay.png") if mode == "overlay" else ("fuse curves", "fuse_curves.png")
        output = pick_output_dialog(
            f"Save {title} as (Cancel to only view it)", initialfile, (("PNG", "*.png"), ("PDF", "*.pdf"), ("SVG", "*.svg"))
        )
    if output is None and mode not in ("overlay", "curve"):
        sys.exit("No output chosen; nothing written.")
    if output is None and args.no_show:
        sys.exit("--no-show needs -o; nothing to do.")
    output_key = output.resolve() if output is not None else None

    limit_text = "" if max_blow_time is None else f", discarding blow times over {max_blow_time:g} s"
    print(f"{mode.capitalize()} mode, threshold {args.threshold} A on |{args.channel}|{limit_text}, {len(runs)} run(s)")
    results = []
    for run in runs:
        if run.resolve() == output_key:
            continue
        try:
            blow_time, rms, warnings, event = analyze(run, args.threshold, args.channel)
        except NotARun as exc:
            print(f"  skipped {run.name}: {exc}")
            continue
        except Exception as exc:  # one unreadable file shouldn't stop the batch
            blow_time, rms, warnings, event = None, None, [f"could not read: {exc}"], None
        if blow_time is not None and max_blow_time is not None and blow_time > max_blow_time:
            warnings = [f"discarded: blow time {blow_time:.3f} s is over the {max_blow_time:g} s limit"]
            blow_time, rms, event = None, None, None
        results.append((run, blow_time, rms, warnings, event))
        result = f"ERROR: {warnings[0]}" if blow_time is None else f"{blow_time * 1e3:9.1f} ms  {rms:8.2f} A rms"
        print(f"  {run.name:40s} {result}")
        for w in warnings if blow_time is not None else []:
            print(f"      WARNING: {w}")

    if mode in ("overlay", "curve"):
        for run, _, _, warnings, event in results:
            if event is None:
                print(f"  not plotted {run.name}: {warnings[0]}")
        if mode == "overlay":
            plot_overlay(results, args.channel, output, show=not args.no_show)
        else:
            time_constants = None if args.time_constants == "auto" else int(args.time_constants)
            plot_fuse_curves(results, args.channel, output, show=not args.no_show, time_constants=time_constants)
        return

    folders = relative_folders([r[0] for r in results])
    if mode == "detailed":
        written = 0
        for run, blow_time, _, warnings, event in results:
            if event is None:
                print(f"  no file for {run.name}: {warnings[0]}")
                continue
            write_truncated(output, folders[run], run, event)
            written += 1
        print(f"Saved {written} truncated run(s) under {output}")
        return

    rows = [
        [
            folders[run],
            run.name,
            "" if blow_time is None else f"{blow_time:.6f}",
            "" if rms is None else f"{rms:.3f}",
            warnings[0] if blow_time is None else "",
        ]
        for run, blow_time, rms, warnings, _ in results
    ]

    output.parent.mkdir(parents=True, exist_ok=True)
    with open(output, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(OUT_COLUMNS)
        writer.writerows(rows)
    print(f"Saved {len(rows)} row(s) to {output}")


if __name__ == "__main__":
    main()
