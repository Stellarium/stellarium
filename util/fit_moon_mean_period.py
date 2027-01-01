#!/usr/bin/env python3
"""
fit_moon_mean_period.py -- Fit a moon's mean sidereal orbital period from
JPL Horizons body-equator elements.

Inner planetary moons orbit close to an oblate planet (large J2), so their
osculating orbital period reported by JPL Horizons differs from their mean
sidereal period by up to ~1.5% (causing longitude drift of up to 18 deg/day
if used directly in Stellarium's fixed KeplerOrbit).

This script queries JPL Horizons (EPHEM_TYPE=ELEMENTS, REF_PLANE=BODY) over
a multi-decade date range, unwraps the mean longitude, fits a straight line
by ordinary least squares, and prints the resulting mean sidereal period in
days for use as ``orbit_Period`` in ``data/ssystem_major.ini``.

To prevent silent revolution-count aliasing on large sampling intervals, the
script checks that the sampling step stays within a safe unwrapping limit,
that the bootstrap rate uncertainty predicts a phase uncertainty well below
half a revolution per step, and that every step-to-step phase residual stays
below 90 degrees. Large linear-fit residuals (e.g. ~145 deg for Epimetheus)
reflect genuine non-Keplerian motion such as horseshoe orbit swaps or mutual
resonant libration rather than an unwrapping error.

Usage:
    python3 fit_moon_mean_period.py naiad
    python3 fit_moon_mean_period.py ophelia --start 2000-01-01 --stop 2035-01-01
    python3 fit_moon_mean_period.py pan --step "30 d"
"""

import argparse
import csv
from datetime import datetime, timedelta
import math
import sys

import requests

HORIZONS_URL = "https://ssd.jpl.nasa.gov/api/horizons.api"

# Safety limits to prevent silent revolution-count aliasing during unwrapping.
# Even the strongest co-orbital rate shifts (Epimetheus's ~0.38 deg/day
# horseshoe swap) stay well under 90 deg over a 60-day interval.
MAX_UNWRAP_STEP_DAYS = 60.0
MAX_STEP_DIFF_DEG = 90.0
LARGE_RESIDUAL_NOTE_DEG = 10.0

# Moon name (lowercase) -> (JPL Horizons target ID, parent planet name)
MOONS = {
    # Mars
    "phobos": ("401", "Mars"),
    "deimos": ("402", "Mars"),
    # Jupiter
    "io": ("501", "Jupiter"),
    "europa": ("502", "Jupiter"),
    "ganymede": ("503", "Jupiter"),
    "callisto": ("504", "Jupiter"),
    "amalthea": ("505", "Jupiter"),
    "himalia": ("506", "Jupiter"),
    "elara": ("507", "Jupiter"),
    "pasiphae": ("508", "Jupiter"),
    "sinope": ("509", "Jupiter"),
    "lysithea": ("510", "Jupiter"),
    "carme": ("511", "Jupiter"),
    "ananke": ("512", "Jupiter"),
    "leda": ("513", "Jupiter"),
    "thebe": ("514", "Jupiter"),
    "adrastea": ("515", "Jupiter"),
    "metis": ("516", "Jupiter"),
    # Saturn
    "mimas": ("601", "Saturn"),
    "enceladus": ("602", "Saturn"),
    "tethys": ("603", "Saturn"),
    "dione": ("604", "Saturn"),
    "rhea": ("605", "Saturn"),
    "titan": ("606", "Saturn"),
    "hyperion": ("607", "Saturn"),
    "iapetus": ("608", "Saturn"),
    "phoebe": ("609", "Saturn"),
    "janus": ("610", "Saturn"),
    "epimetheus": ("611", "Saturn"),
    "helene": ("612", "Saturn"),
    "telesto": ("613", "Saturn"),
    "calypso": ("614", "Saturn"),
    "atlas": ("615", "Saturn"),
    "prometheus": ("616", "Saturn"),
    "pandora": ("617", "Saturn"),
    "pan": ("618", "Saturn"),
    # Uranus
    "ariel": ("701", "Uranus"),
    "umbriel": ("702", "Uranus"),
    "titania": ("703", "Uranus"),
    "oberon": ("704", "Uranus"),
    "miranda": ("705", "Uranus"),
    "cordelia": ("706", "Uranus"),
    "ophelia": ("707", "Uranus"),
    "cressida": ("709", "Uranus"),
    "desdemona": ("710", "Uranus"),
    "juliet": ("711", "Uranus"),
    "puck": ("715", "Uranus"),
    # Neptune
    "triton": ("801", "Neptune"),
    "nereid": ("802", "Neptune"),
    "naiad": ("803", "Neptune"),
    "thalassa": ("804", "Neptune"),
    "despina": ("805", "Neptune"),
    "galatea": ("806", "Neptune"),
    "larissa": ("807", "Neptune"),
    "proteus": ("808", "Neptune"),
    "halimede": ("809", "Neptune"),
    "psamathe": ("810", "Neptune"),
    "sao": ("811", "Neptune"),
    "laomedeia": ("812", "Neptune"),
    "neso": ("813", "Neptune"),
    # Pluto
    "charon": ("901", "Pluto"),
    "nix": ("902", "Pluto"),
    "hydra": ("903", "Pluto"),
    "kerberos": ("904", "Pluto"),
    "styx": ("905", "Pluto"),
}

PARENT_IDS = {
    "mars": "499",
    "jupiter": "599",
    "saturn": "699",
    "uranus": "799",
    "neptune": "899",
    "pluto": "999",
}


def fetch_elements_series(cmd, parent_id, start_time, stop_time, step_size):
    """
    Query JPL Horizons for body-equator osculating elements over a date range.

    Returns a list of tuples ``(jd_tdb, inc_deg, om_deg, w_deg, ma_deg)``.
    """
    params = {
        "format": "json",
        "MAKE_EPHEM": "YES",
        "COMMAND": f"'{cmd}'",
        "EPHEM_TYPE": "ELEMENTS",
        "CENTER": f"'500@{parent_id}'",
        "START_TIME": f"'{start_time}'",
        "STOP_TIME": f"'{stop_time}'",
        "STEP_SIZE": f"'{step_size}'",
        "REF_PLANE": "BODY",
        "CSV_FORMAT": "YES",
    }

    resp = requests.get(HORIZONS_URL, params=params, timeout=60)
    resp.raise_for_status()
    data = resp.json()
    text = data.get("result", "")

    if "$$SOE" not in text:
        raise RuntimeError(
            f"No element data from Horizons for COMMAND={cmd}:\n{text[:800]}"
        )

    block = text.split("$$SOE", 1)[1].split("$$EOE", 1)[0].strip()
    rows = []
    for line in block.splitlines():
        line = line.strip()
        if not line:
            continue
        row = next(csv.reader([line], skipinitialspace=True))
        # CSV columns for ELEMENTS:
        # JDTDB, Calendar Date, EC, QR, IN, OM, W, Tp, N, MA, TA, A, AD, PR
        jd = float(row[0])
        inc = float(row[4])
        om = float(row[5])
        w = float(row[6])
        ma = float(row[9])
        rows.append((jd, inc, om, w, ma))

    if len(rows) < 2:
        raise RuntimeError(
            f"Too few Horizons rows ({len(rows)}) for COMMAND={cmd}"
        )
    return rows


def mean_longitude_deg(om, w, ma, retrograde):
    """
    Compute mean longitude in [0, 360) degrees.

    For prograde orbits (inclination <= 90 deg), L = OM + W + MA.
    For retrograde orbits in the body-equator frame (inclination > 90 deg,
    such as Uranus's inner moons), the longitude measured along the planet's
    equator is L = OM - W - MA.
    """
    if retrograde:
        return (om - w - ma) % 360.0
    return (om + w + ma) % 360.0


def ols_line(xs, ys):
    """
    Return ``(intercept, slope, max_abs_residual, slope_se)`` for an OLS line fit.
    """
    n = len(xs)
    mx = sum(xs) / n
    my = sum(ys) / n
    sxx = sum((x - mx) ** 2 for x in xs)
    sxy = sum((x - mx) * (y - my) for x, y in zip(xs, ys))
    slope = sxy / sxx
    intercept = my - slope * mx
    resids = [y - (intercept + slope * x) for x, y in zip(xs, ys)]
    max_resid = max(abs(r) for r in resids)
    if n > 2 and sxx > 0.0:
        rss = sum(r * r for r in resids)
        slope_se = math.sqrt((rss / (n - 2)) / sxx)
    else:
        slope_se = 0.0
    return intercept, slope, max_resid, slope_se


def _unwrap_with_rate(jds, lons, rate_deg_per_day):
    """
    Unwrap ``lons`` (in [0, 360) deg) using ``rate_deg_per_day``.

    Returns ``(unwrapped, max_abs_step_diff_deg)``.
    """
    unwrapped = [lons[0]]
    max_diff = 0.0
    for k in range(1, len(jds)):
        dt = jds[k] - jds[k - 1]
        pred = unwrapped[-1] + rate_deg_per_day * dt
        diff = (lons[k] - pred + 180.0) % 360.0 - 180.0
        if abs(diff) > max_diff:
            max_diff = abs(diff)
        unwrapped.append(pred + diff)
    return unwrapped, max_diff


def fit_mean_period(cmd, parent_id, start, stop, step, init_days=5):
    """
    Fit the mean sidereal orbital period of a moon from JPL Horizons elements.

    A short hourly series at the start of the window establishes an unaliased
    initial mean motion (necessary because osculating periods of inner moons
    differ from mean periods by up to ~1.5%, which would alias over monthly
    steps). The full date range is then unwrapped using that rate and fitted
    with a straight line.

    Raises ``ValueError`` if the sampling step is too large to guarantee an
    unaliased revolution count.
    """
    start_dt = datetime.strptime(start, "%Y-%m-%d")
    init_stop = (start_dt + timedelta(days=init_days)).strftime("%Y-%m-%d")

    short_rows = fetch_elements_series(cmd, parent_id, start, init_stop, "1 h")
    retrograde = short_rows[0][1] > 90.0

    short_jds = [r[0] for r in short_rows]
    short_lons = [
        mean_longitude_deg(r[2], r[3], r[4], retrograde) for r in short_rows
    ]
    short_unwrapped = [short_lons[0]]
    for k in range(1, len(short_lons)):
        delta = (short_lons[k] - short_lons[k - 1] + 180.0) % 360.0 - 180.0
        if abs(delta) >= 180.0 - 1e-9:
            raise ValueError(
                "Hourly bootstrap step approached 180 deg; cannot unwrap unambiguously."
            )
        short_unwrapped.append(short_unwrapped[-1] + delta)

    t0_short = short_jds[0]
    init_span = short_jds[-1] - t0_short
    _, slope_init, max_resid_init, slope_init_se = ols_line(
        [t - t0_short for t in short_jds], short_unwrapped
    )

    long_rows = fetch_elements_series(cmd, parent_id, start, stop, step)
    jds = [r[0] for r in long_rows]
    lons = [
        mean_longitude_deg(r[2], r[3], r[4], retrograde) for r in long_rows
    ]

    dt_max = max(jds[k] - jds[k - 1] for k in range(1, len(jds)))
    if dt_max > MAX_UNWRAP_STEP_DAYS:
        raise ValueError(
            f"Sampling step ({dt_max:.1f} d) exceeds the maximum safe "
            f"unwrapping interval ({MAX_UNWRAP_STEP_DAYS:.0f} d); revolution "
            f"counts can alias on perturbed or co-orbital moons. "
            f"Use a smaller --step (e.g. --step '30 d')."
        )

    # Check that the bootstrap rate uncertainty stays well below 0.5 rev per step.
    rate_unc = max(3.0 * slope_init_se, 2.0 * max_resid_init / init_span)
    pred_phase_unc = rate_unc * dt_max
    if pred_phase_unc >= MAX_STEP_DIFF_DEG:
        raise ValueError(
            f"Predicted phase uncertainty over a {dt_max:.1f} d step is "
            f"{pred_phase_unc:.1f} deg (>= {MAX_STEP_DIFF_DEG:.0f} deg) from "
            f"the {init_days} d bootstrap. Use a smaller --step or larger --init-days."
        )

    unwrapped, max_step_diff = _unwrap_with_rate(jds, lons, slope_init)
    if max_step_diff >= MAX_STEP_DIFF_DEG:
        raise ValueError(
            f"Step-to-step phase residual reached {max_step_diff:.1f} deg "
            f"(>= {MAX_STEP_DIFF_DEG:.0f} deg); revolution count may be "
            f"aliased. Use a smaller --step (e.g. --step '10 d')."
        )

    t0 = jds[0]
    _, slope, max_resid, _ = ols_line([t - t0 for t in jds], unwrapped)

    # Verify that re-unwrapping with the final fitted rate produces the exact
    # same revolution count and stays well inside the +/-180 deg window.
    unwrapped_check, max_step_diff_fit = _unwrap_with_rate(jds, lons, slope)
    total_rev_diff = abs(
        (unwrapped_check[-1] - unwrapped_check[0])
        - (unwrapped[-1] - unwrapped[0])
    )
    if total_rev_diff > 1.0 or max_step_diff_fit >= MAX_STEP_DIFF_DEG:
        raise ValueError(
            f"Revolution count changed on re-unwrapping with fitted rate "
            f"(delta={total_rev_diff:.1f} deg, max step diff="
            f"{max_step_diff_fit:.1f} deg). Use a smaller --step."
        )

    period_days = 360.0 / abs(slope)

    return {
        "period_days": period_days,
        "mean_motion_deg_per_day": abs(slope),
        "signed_rate_deg_per_day": slope,
        "retrograde": retrograde,
        "samples": len(jds),
        "max_residual_deg": max_resid,
        "max_step_diff_deg": max_step_diff,
    }


def resolve_target(moon_arg, parent_arg):
    """Resolve moon name or Horizons ID and parent planet ID."""
    key = moon_arg.lower()
    if key in MOONS:
        cmd, default_parent = MOONS[key]
        parent_name = parent_arg or default_parent
    else:
        cmd = moon_arg
        if not parent_arg:
            raise SystemExit(
                f"ERROR: Unknown moon '{moon_arg}'. Pass a known moon name "
                f"or specify --parent (e.g. --parent Saturn)."
            )
        parent_name = parent_arg

    parent_key = parent_name.lower()
    parent_id = PARENT_IDS.get(parent_key, parent_name)
    return cmd, parent_id, parent_name


def parse_args():
    """Parse command-line arguments."""
    ap = argparse.ArgumentParser(
        description=(
            "Fit a moon's mean sidereal orbital period from JPL Horizons "
            "body-equator elements over a multi-year span."
        ),
        epilog=(
            "Examples:\n"
            "  python3 %(prog)s naiad\n"
            "  python3 %(prog)s ophelia --start 2000-01-01 --stop 2035-01-01\n"
            "  python3 %(prog)s pan --step '30 d'"
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    ap.add_argument(
        "moon",
        help="Moon name (e.g. naiad, ophelia, pan) or JPL Horizons target ID",
    )
    ap.add_argument(
        "--parent",
        default=None,
        help="Parent planet name or Horizons ID (inferred for known moons)",
    )
    ap.add_argument(
        "--start",
        default="2000-01-01",
        help="Start date YYYY-MM-DD (default: 2000-01-01)",
    )
    ap.add_argument(
        "--stop",
        default="2035-01-01",
        help="Stop date YYYY-MM-DD (default: 2035-01-01)",
    )
    ap.add_argument(
        "--step",
        default="30 d",
        help="Horizons step size for the full span (default: '30 d')",
    )
    ap.add_argument(
        "--init-days",
        type=int,
        default=5,
        help=(
            "Length in days of the hourly bootstrap query used to avoid "
            "revolution aliasing (default: 5)"
        ),
    )
    ap.add_argument(
        "-q",
        "--quiet",
        action="store_true",
        help="Print only the fitted orbit_Period value in days",
    )
    return ap.parse_args()


def main():
    args = parse_args()
    cmd, parent_id, parent_name = resolve_target(args.moon, args.parent)

    try:
        result = fit_mean_period(
            cmd=cmd,
            parent_id=parent_id,
            start=args.start,
            stop=args.stop,
            step=args.step,
            init_days=args.init_days,
        )
    except ValueError as exc:
        raise SystemExit(f"ERROR: {exc}")

    if args.quiet:
        print(f"{result['period_days']:.10f}")
        return

    print(f"Moon              : {args.moon} (Horizons {cmd}, parent {parent_name} 500@{parent_id})")
    print(f"Date range        : {args.start} to {args.stop} (step {args.step}, {result['samples']} samples)")
    print(f"Retrograde (BODY) : {result['retrograde']}")
    print(f"Mean motion       : {result['mean_motion_deg_per_day']:.8f} deg/day")
    print(f"Max fit residual  : {result['max_residual_deg']:.3f} deg")
    if result["max_residual_deg"] > LARGE_RESIDUAL_NOTE_DEG:
        print(
            "Note              : Large residual indicates strong non-Keplerian "
            "motion (e.g. horseshoe swaps or resonant libration)."
        )
    print(f"orbit_Period      = {result['period_days']:.10f}")


if __name__ == "__main__":
    main()
