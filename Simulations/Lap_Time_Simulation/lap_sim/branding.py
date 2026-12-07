"""Columbia University Formula Racing (CUFR) matplotlib styling, per the 2026-27 CUFR
Brandbook: brand colors, Bebas Neue headers over a Baltic Blue rule, Montserrat body
text, on a white background.

Fonts: Bebas Neue and Montserrat (both free on Google Fonts) are used if installed, or
if their .ttf/.otf files are dropped into `Lap_Time_Simulation/fonts/`. Otherwise this
falls back to DejaVu Sans, with headers still upper-cased to keep the Bebas look.

Color use (checked for contrast against the white background and for
color-vision-deficiency separation):
  - INK_BLACK and BALTIC_BLUE are the two line/marker colors; they stay distinct under
    every CVD type.
  - POWDER_BLUE is too light to read as a line on white (1.4:1) -- use it only for
    fills/bands and as the light end of SEQUENTIAL_CMAP.
  - GRAY is for reference lines and secondary text, never as a series next to
    BALTIC_BLUE (the two are too close in lightness to tell apart).
"""

from __future__ import annotations

from pathlib import Path

import matplotlib as mpl
import matplotlib.pyplot as plt
from matplotlib import font_manager
from matplotlib.colors import LinearSegmentedColormap

INK_BLACK = "#0D1821"
BALTIC_BLUE = "#345E90"
GRAY = "#7D7D7D"
PORCELAIN = "#F0F4EF"
BACKGROUND = "#FFFFFF"  # figure/axes background; also the gap color between marks
POWDER_BLUE = "#AED7ED"
GRID = "#D9DED8"  # light gray, for recessive gridlines

# Single-hue (blue) light->dark ramp built only from brand colors; lightness falls
# monotonically near-white -> Powder Blue -> Baltic Blue -> Ink Black.
SEQUENTIAL_CMAP = LinearSegmentedColormap.from_list(
    "cufr_blues", ["#E4EEF1", POWDER_BLUE, BALTIC_BLUE, INK_BLACK]
)

_FONT_DIR = Path(__file__).resolve().parent.parent / "fonts"
_FALLBACK = "DejaVu Sans"


def _register_local_fonts() -> None:
    if _FONT_DIR.is_dir():
        for path in list(_FONT_DIR.glob("*.ttf")) + list(_FONT_DIR.glob("*.otf")):
            font_manager.fontManager.addfont(str(path))


def _available(family: str) -> bool:
    return any(f.name == family for f in font_manager.fontManager.ttflist)


_register_local_fonts()
HEADER_FONT = "Bebas Neue" if _available("Bebas Neue") else _FALLBACK
BODY_FONT = "Montserrat" if _available("Montserrat") else _FALLBACK
HAS_BRAND_FONTS = HEADER_FONT != _FALLBACK and BODY_FONT != _FALLBACK


def apply_style() -> None:
    """Set matplotlib rcParams to the CUFR look for every figure made afterwards."""
    mpl.rcParams.update(
        {
            "figure.facecolor": BACKGROUND,
            "axes.facecolor": BACKGROUND,
            "savefig.facecolor": BACKGROUND,
            "font.family": BODY_FONT,
            "font.size": 10,
            "text.color": INK_BLACK,
            "axes.labelcolor": INK_BLACK,
            "axes.edgecolor": GRAY,
            "axes.linewidth": 0.8,
            "axes.titlesize": 11,
            "axes.titleweight": "bold",
            "axes.titlecolor": BALTIC_BLUE,
            "axes.titlelocation": "left",
            "axes.spines.top": False,
            "axes.spines.right": False,
            "axes.grid": True,
            "axes.axisbelow": True,
            "grid.color": GRID,
            "grid.linewidth": 0.6,
            "xtick.color": GRAY,
            "ytick.color": GRAY,
            "xtick.labelcolor": INK_BLACK,
            "ytick.labelcolor": INK_BLACK,
            "lines.linewidth": 2.0,
            "lines.markersize": 6,
            "legend.frameon": False,
        }
    )


# Header layout in inches from the top of the figure, so it looks the same at any
# figure height
_TITLE_TOP_IN = 0.28
_RULE_IN = 0.8
_SUBTITLE_TOP_IN = 0.94
HEADER_HEIGHT_IN = 1.33  # leave this much at the top for header()


def header(fig: plt.Figure, title: str, subtitle: str = "") -> None:
    """Brandbook-style page header: big Baltic Blue Bebas title over a Baltic Blue rule,
    with an optional gray Montserrat subtitle beneath. Leave HEADER_HEIGHT_IN free at
    the top, e.g. `fig.tight_layout(rect=(0, 0, 1, 1 - HEADER_HEIGHT_IN / height))`."""
    height = fig.get_figheight()
    upper = title if HEADER_FONT == "Bebas Neue" else title.upper()
    fig.text(
        0.02,
        1 - _TITLE_TOP_IN / height,
        upper,
        family=HEADER_FONT,
        weight="bold",
        size=26 if HEADER_FONT == "Bebas Neue" else 18,
        color=BALTIC_BLUE,
        va="top",
        ha="left",
    )
    rule_y = 1 - _RULE_IN / height
    fig.add_artist(
        plt.Line2D(
            [0.02, 0.98], [rule_y, rule_y], transform=fig.transFigure, color=BALTIC_BLUE, lw=4
        )
    )
    if subtitle:
        fig.text(
            0.02, 1 - _SUBTITLE_TOP_IN / height, subtitle, color=GRAY, size=10, va="top", ha="left"
        )
