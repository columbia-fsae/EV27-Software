"""Accel-event limit breakdown: for each motor option, which constraint (traction, the
regulatory power cap, the motor's torque curve, or the battery) caps acceleration at
each point of the run, plotted with `plot_accel_limits`.

Both cars share `run_events.build_ev27()`'s aero, tire (incl. GRIP_SCALE), battery, and
drivetrain inertia (ROTOR_INERTIA / WHEEL_INERTIA); only the motor, mass, and gear ratio
differ.
"""

import sys
from dataclasses import replace
from pathlib import Path
from typing import Optional

import matplotlib.pyplot as plt
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from lap_sim import ACCEL_EVENT, EMRAX_208, EMRAX_268, FSAE_EV, LapSimulator, plotting
from lap_sim.dynamics import force_balance
from lap_sim.lap_simulator import MAX_BATTERY_POWER
from lap_sim.results import LapResult
from lap_sim.vehicle import Drivetrain
from run_events import DX, TEMP_START, build_ev27

# (motor, mass in kg as chassis + driver, gear ratio)
CONFIGS = [
    (EMRAX_268, 211 + 60, 3.58),
    (EMRAX_208, 200 + 60, 4.3),
]


# Which constraint sets the acceleration at each point, in the order the categories are
# checked. Colors are the default categorical slots 1-5 in fixed order, plus a neutral
# gray for points where the car isn't at any acceleration limit.
LIMIT_CATEGORIES = [
    ("Traction limited", "#2a78d6"),
    ("Power limited (80 kW cap)", "#eb6834"),
    ("Motor torque limited", "#1baf7a"),
    ("Battery limited", "#eda100"),
    ("RPM limited (end of torque curve)", "#e87ba4"),
    ("Braking / coasting / below limit", "#9a9a94"),
]
_TRACTION, _POWER_CAP, _MOTOR_TORQUE, _BATTERY, _RPM, _NOT_LIMITED = range(len(LIMIT_CATEGORIES))


def classify_accel_limits(result: LapResult, at_limit_fraction: float = 0.95) -> np.ndarray:
    """Per-point index into `LIMIT_CATEGORIES`: which constraint caps acceleration there.

    Rather than re-deriving the physics, this calls `dynamics.force_balance` once per
    candidate constraint with the others removed, and takes whichever gives the lowest
    acceleration. The power-limit arguments mirror what `LapSimulator.run` passes:
      - traction: an effectively unlimited motor, no power caps, so only grip binds
      - power cap: the lowest of the three ways the sim applies the 80 kW limit -- the
        `Motor.electrically_limited` torque curve, the wheel-side `effective_power_limit`
        (regs cap vs. MAX_BATTERY_POWER * drivetrain efficiency), and the electrical
        `max_electrical_power` cap solved through the motor efficiency map
      - motor torque: the motor's raw torque-speed curve
      - battery: the cell-model ceiling (`stats.batt_p_limit` from the previous point),
        passed as an electrical cap the same way `battery_forward_pass` does
    Points at the end of the motor's torque curve are `_RPM`. Points that aren't drawing
    tractive power, or whose actual accel is below `at_limit_fraction` of the predicted
    limit (braking zones, corner/track speed caps), are `_NOT_LIMITED`.
    """
    car, drivetrain = result.car, result.car.drivetrain
    motor = drivetrain.motor
    limited = motor.electrically_limited(result.regulations.power_limit, drivetrain.count)
    effective_power_limit = min(
        result.regulations.power_limit, MAX_BATTERY_POWER * drivetrain.efficiency
    )
    car_args = (
        car.mass,
        car.cg_height_m,
        car.l_base,
        car.aero.cda,
        car.aero.cla,
        result.track.air_density,
        car.tire,
    )
    drive_args = (drivetrain.ratio, float(drivetrain.count), drivetrain.efficiency)
    inf = float("inf")
    unlimited_w = np.array([0.0, 1.0])
    unlimited_m = np.array([1e12, 1e12])
    batt_p = result.stats.batt_p_limit
    # End of the torque curve (max rpm); a gradual taper before it counts as torque limited
    w_max = motor.torque_speed_w[-1]

    def accel(v, k, power_limit, motor_w, motor_m, **kwargs):
        return force_balance(
            v,
            k,
            *car_args,
            power_limit,
            *drive_args,
            motor_w,
            motor_m,
            None,
            rotating_mass=car.rotating_mass,
            **kwargs,
        )[1]

    n = len(result.vv)
    categories = np.full(n, _NOT_LIMITED)
    for i, (v, k) in enumerate(zip(result.vv, result.stats.k)):
        if result.stats.ptraction[i] <= 0.0:
            continue
        if result.stats.wmotor[i] >= 0.995 * w_max:
            categories[i] = _RPM
            continue
        power_cap = min(
            accel(v, k, inf, limited.torque_speed_w, limited.torque_speed_m),
            accel(v, k, effective_power_limit, unlimited_w, unlimited_m),
            # The electrical caps bisect over [0, motor-side accel], so give them the real
            # torque curve rather than the unlimited one (ties with the raw torque curve
            # are resolved to torque below)
            accel(
                v,
                k,
                inf,
                motor.torque_speed_w,
                motor.torque_speed_m,
                motor_efficiency_fn=motor.efficiency,
                max_electrical_power=MAX_BATTERY_POWER,
            ),
        )
        candidates = [
            accel(v, k, inf, unlimited_w, unlimited_m),
            power_cap,
            accel(v, k, inf, motor.torque_speed_w, motor.torque_speed_m),
            inf,
        ]
        if batt_p is not None and car.battery is not None:
            candidates[_BATTERY] = accel(
                v,
                k,
                inf,
                motor.torque_speed_w,
                motor.torque_speed_m,
                battery_power_override=batt_p[i - 1],
                motor_efficiency_fn=motor.efficiency,
            )
        a_limit = min(candidates)
        if a_limit <= 0.0 or result.stats.ax[i] < at_limit_fraction * a_limit:
            continue
        # When the power cap and the raw torque curve give (nearly) the same accel, the
        # cap isn't really binding: `electrically_limited` is conservative by up to one
        # torque step, so it sits slightly under the raw curve even where inactive.
        if candidates[_POWER_CAP] >= 0.995 * candidates[_MOTOR_TORQUE]:
            candidates[_POWER_CAP] = inf
        categories[i] = int(np.argmin(candidates))
    return categories


def plot_accel_limits(result: LapResult, categories: Optional[np.ndarray] = None):
    """Speed and electric power vs. distance, each line colored by which constraint is
    limiting acceleration there (see `classify_accel_limits`). Two stacked panels on a
    shared distance axis rather than one dual-axis chart.
    """
    if categories is None:
        categories = classify_accel_limits(result)

    fig, (ax_v, ax_p) = plt.subplots(2, 1, figsize=(9, 7), sharex=True)
    panels = [
        (ax_v, result.vv * 3.6, "Speed (km/h)"),
        (ax_p, result.stats.pelectric * 1e-3, "Electric power (kW)"),
    ]
    # One line per contiguous run of a category (each extended one point so runs join),
    # rather than a per-point LineCollection whose antialiased slivers wash out the color.
    run_starts = np.flatnonzero(np.diff(categories)) + 1
    runs = zip(np.r_[0, run_starts], np.r_[run_starts, len(categories)])
    runs = [(start, min(end + 1, len(categories))) for start, end in runs]
    for ax, y, ylabel in panels:
        for start, end in runs:
            color = LIMIT_CATEGORIES[categories[start]][1]
            ax.plot(result.x[start:end], y[start:end], color=color, linewidth=2.0)
        ax.margins(x=0.01, y=0.08)
        ax.set_ylabel(ylabel)
        ax.grid(True, color="#e1e0d9", linewidth=0.6)
        ax.set_axisbelow(True)
        for spine in ("top", "right"):
            ax.spines[spine].set_visible(False)

    power_limit = result.regulations.power_limit
    if np.isfinite(power_limit):
        ax_p.axhline(power_limit * 1e-3, color="#6b6a63", linestyle="--", linewidth=1.0)
        ax_p.annotate(
            f"{power_limit * 1e-3:.0f} kW limit",
            xy=(0.0, power_limit * 1e-3),
            xycoords=("axes fraction", "data"),
            xytext=(4, 4),
            textcoords="offset points",
            color="#6b6a63",
            fontsize=9,
        )
    ax_p.set_xlabel("Distance (m)")

    present = np.unique(categories)
    handles = [
        plt.Line2D(
            [], [], color=LIMIT_CATEGORIES[c][1], linewidth=3.0, label=LIMIT_CATEGORIES[c][0]
        )
        for c in present
    ]
    ax_v.legend(handles=handles, loc="lower right", frameon=False)
    ax_v.set_title(f"{result.car.name}: what limits acceleration ({result.track.description})")
    fig.tight_layout()
    return fig


def build_car(motor, mass, ratio):
    base = build_ev27()  # fresh Battery per call, so the two runs don't share pack state
    # Grip scale (base.tire) and wheel inertia carry over from build_ev27(); the rotor
    # inertia set there is applied to whichever motor this config uses
    car = base.replace(
        name=f"EV27 {motor.name}",
        mass=mass,
        drivetrain=Drivetrain(
            motor=replace(motor, rotor_inertia=base.drivetrain.motor.rotor_inertia),
            ratio=ratio,
            efficiency=base.drivetrain.efficiency,
            count=base.drivetrain.count,
        ),
    )
    if car.battery is not None:
        car.battery._T = TEMP_START
    return car


def main():
    results = []
    for motor, mass, ratio in CONFIGS:
        car = build_car(motor, mass, ratio)
        accel = LapSimulator(FSAE_EV, ACCEL_EVENT, car, dx=DX).run()
        categories = classify_accel_limits(accel)

        print(
            f"[{car.name}]  mass = {car.mass:.0f} kg "
            f"(+{car.rotating_mass:.1f} kg rotating equiv.), ratio = {ratio}, "
            f"grip x{car.tire.grip_scale}, "
            f"time = {accel.split_time(1, 2):.3f} s, "
            f"peak electric power = {accel.stats.pelectric.max() / 1e3:.1f} kW"
        )
        for idx, (label, _) in enumerate(LIMIT_CATEGORIES):
            points = np.flatnonzero(categories == idx)
            if len(points) == 0 or label.startswith("Braking"):
                continue
            print(
                f"    {label:<32} {accel.x[points[0]]:6.1f}-{accel.x[points[-1]]:6.1f} m, "
                f"{accel.vv[points[0]] * 3.6:5.1f}-{accel.vv[points[-1]] * 3.6:5.1f} km/h"
            )

        plot_accel_limits(accel, categories)
        results.append(accel)

    # run_events.py's accel overview (velocity/power/g-force grid and track map), with
    # both cars overlaid on the same axes
    plotting.plot_lap_overview(results)

    plt.show()


if __name__ == "__main__":
    main()
