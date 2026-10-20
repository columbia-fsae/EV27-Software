"""Vehicle data model: tires, aero, drivetrain, HV system, and the car itself.

Presets below (`EV24`, `EV25`, `EV26A`) match the values shared identically across all of
the original MATLAB design-study scripts. Each script's own "EV26B" variant differs
(mass/aero/ratio/HV numbers genuinely change between studies) and is built directly in
its owning experiment script instead of living here.
"""

from __future__ import annotations

from dataclasses import dataclass, replace
from typing import Optional

import numpy as np

from .battery import Battery
from .ecms import EcmsController
from .motors import EMRAX_208, EMRAX_268, Motor
from .tire import TIRE_LOOKUP, Tire


@dataclass(eq=False)
class Aero:
    cda: float
    cla: float = 0.0


@dataclass(eq=False)
class Drivetrain:
    motor: Motor
    ratio: float
    efficiency: float
    count: int = 1


@dataclass(eq=False)
class HighVoltageSystem:
    vmax: float
    vnom: float


@dataclass(eq=False)
class Car:
    name: str
    mass: float
    cg: np.ndarray  # [x, y, z] in mm, matching the original struct layout
    aero: Aero
    tire: Tire
    drivetrain: Drivetrain
    hv: HighVoltageSystem
    l_base: Optional[float] = None  # wheelbase (m); required only for weight-transfer physics
    battery: Optional["Battery"] = None
    ecms: Optional["EcmsController"] = (
        None  # energy-pacing controller; only used if battery is also set
    )
    # Combined moment of inertia (kg*m^2) of all four wheel assemblies (wheel, tire, hub,
    # brake disc), about their spin axes
    wheel_inertia: float = 0.0

    @property
    def cg_height_m(self) -> float:
        """CG height above ground, in meters (cg[2] is stored in mm)."""
        return self.cg[2] / 1000.0

    @property
    def rotating_mass(self) -> float:
        """Equivalent translational mass (kg) of the spinning drivetrain: the motor
        rotors (seen through the gear ratio) plus the wheels, J / r^2 referred to the
        tire contact patch."""
        dt = self.drivetrain
        r = self.tire.radius
        rotor = dt.count * dt.motor.rotor_inertia * dt.ratio**2
        return (rotor + self.wheel_inertia) / r**2

    def replace(self, **changes) -> "Car":
        return replace(self, **changes)


_TIRES_EV24_25 = Tire(mu_x=1.5, mu_y=1.5, radius=0.2032, rolling_resistance=0.015)
_TIRES_EV26_27 = Tire(type=TIRE_LOOKUP, radius=0.2032, rolling_resistance=0.015)
_HV_EV24_25 = HighVoltageSystem(vmax=302.4, vnom=260)
_CG_EV24_25 = np.array([738.0, 0.0, 255.41])
_BATTERY_EV26_27 = Battery(series=144, parallel=2, cell_type="ampace_jp50")

EV24 = Car(
    name="EV24",
    mass=264 + 68,
    cg=_CG_EV24_25,
    aero=Aero(cda=0.428, cla=0.0),
    tire=_TIRES_EV24_25,
    drivetrain=Drivetrain(motor=EMRAX_208, ratio=3.7, efficiency=0.96, count=1),
    hv=_HV_EV24_25,
    l_base=None,  # never exercised by any experiment; wheelbase was left unset in the source
)

EV25 = Car(
    name="EV25",
    mass=242.5 + 68,
    cg=_CG_EV24_25,
    aero=Aero(cda=0.428, cla=0.0),
    tire=_TIRES_EV24_25,
    drivetrain=Drivetrain(motor=EMRAX_208, ratio=4.9, efficiency=0.96, count=1),
    hv=_HV_EV24_25,
    l_base=1.530,
)

EV26A = Car(
    name="EV26A (2x Emrax 268)",
    mass=260 + 68,
    cg=_CG_EV24_25,
    aero=Aero(cda=0.2288, cla=0.51),
    tire=_TIRES_EV24_25,
    drivetrain=Drivetrain(motor=EMRAX_268, ratio=1, efficiency=0.96, count=2),
    hv=HighVoltageSystem(vmax=600, vnom=520),
    l_base=1.530,
)

EV27 = Car(
    name="EV27",
    mass=200 + 68,
    cg=_CG_EV24_25,
    aero=Aero(cda=0.2288, cla=0.51),
    tire=_TIRES_EV26_27,
    drivetrain=Drivetrain(motor=EMRAX_208, ratio=1, efficiency=0.96, count=2),
    hv=HighVoltageSystem(
        vmax=600, vnom=520
    ),  # TODO: placeholder (EV26A's window); confirm EV27 HV pack
    l_base=None,  # TODO: not yet exercised by any experiment; set when EV27 specs are finalized
    battery=_BATTERY_EV26_27,
)
