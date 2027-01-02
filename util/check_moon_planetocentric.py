#!/usr/bin/env python3
"""
check_moon_planetocentric.py -- Verify planetocentric angular accuracy of
Keplerian moons in data/ssystem_major.ini against JPL Horizons.

This script reproduces Stellarium's KeplerOrbit and parent body-equator frame
math (src/core/modules/Orbit.cpp, src/core/modules/SolarSystem.cpp, and
src/core/StelCore.cpp) directly from data/ssystem_major.ini, compares the
resulting planetocentric J2000/ICRF direction vectors with JPL Horizons
planetocentric vectors over a configurable date range, and reports the maximum
angular error in degrees.

Usage:
    python3 util/check_moon_planetocentric.py pan naiad thalassa cressida
    python3 util/check_moon_planetocentric.py ophelia --start 2000-01-01 --stop 2035-01-01
    python3 util/check_moon_planetocentric.py naiad --step "1 y" -v
"""

import argparse
import configparser
import csv
import math
import os
import sys

import requests

HORIZONS_URL = "https://ssd.jpl.nasa.gov/api/horizons.api"

# Constants from src/core/StelUtils.hpp and src/core/StelCore.cpp
AU_KM = 149597870.691
J2000_JD = 2451545.0
OBLIQUITY_J2000_RAD = math.radians(-23.4392803055555555556)
FRAME_BIAS_Z_RAD = math.radians(0.0000275)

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


def _mat_mul_vec(m, v):
    return (
        m[0] * v[0] + m[1] * v[1] + m[2] * v[2],
        m[3] * v[0] + m[4] * v[1] + m[5] * v[2],
        m[6] * v[0] + m[7] * v[1] + m[8] * v[2],
    )


def _mat_transpose(m):
    return (m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8])


def _cross(a, b):
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _norm(a):
    return math.sqrt(_dot(a, a))


def _j2000_to_vsop87_matrix():
    """Return StelCore::matJ2000ToVsop87 (upper 3x3, row-major)."""
    ce, se = math.cos(OBLIQUITY_J2000_RAD), math.sin(OBLIQUITY_J2000_RAD)
    cz, sz = math.cos(FRAME_BIAS_Z_RAD), math.sin(FRAME_BIAS_Z_RAD)
    # Mat4d::xrotation(OBLIQUITY_J2000_RAD) * Mat4d::zrotation(FRAME_BIAS_Z_RAD)
    return (
        cz, -sz, 0.0,
        ce * sz, ce * cz, -se,
        se * sz, se * cz, ce,
    )


MAT_J2000_TO_VSOP87 = _j2000_to_vsop87_matrix()
MAT_VSOP87_TO_J2000 = _mat_transpose(MAT_J2000_TO_VSOP87)


def load_ini(ini_path):
    """Load ssystem_major.ini with case-insensitive section and key lookup."""
    # Match src/core/StelIniParser.cpp: only '#' starts inline comments
    # (not ';'), while full-line ';' comments in ssystem_major.ini are ignored
    # by ConfigParser's default comment_prefixes; files are UTF-8 encoded.
    cp = configparser.ConfigParser(
        strict=False,
        interpolation=None,
        inline_comment_prefixes=("#",),
    )
    if not cp.read(ini_path, encoding="utf-8"):
        raise SystemExit(f"ERROR: Could not read ini file: {ini_path}")
    return cp


def build_kepler_orbit(cp, moon_key):
    """
    Build a callable ``pos_j2000(jde)`` reproducing Stellarium's KeplerOrbit
    and parent body-equator frame orientation for ``moon_key``.
    """
    if moon_key not in cp:
        raise SystemExit(f"ERROR: Section [{moon_key}] not found in ini file.")
    sec = cp[moon_key]

    parent_name = sec.get("parent", "").strip()
    parent_key = parent_name.lower()
    if parent_key not in cp:
        raise SystemExit(
            f"ERROR: Parent section [{parent_key}] for [{moon_key}] not found in ini file."
        )
    psec = cp[parent_key]

    # Parent axis orientation in VSOP87 (SolarSystem.cpp:1454-1484)
    pole_ra = math.radians(float(psec.get("rot_pole_ra", "0.0")))
    pole_de = math.radians(float(psec.get("rot_pole_de", "0.0")))
    if pole_ra != 0.0 or pole_de != 0.0:
        pole_j2000 = (
            math.cos(pole_de) * math.cos(pole_ra),
            math.cos(pole_de) * math.sin(pole_ra),
            math.sin(pole_de),
        )
        pole_vsop = _mat_mul_vec(MAT_J2000_TO_VSOP87, pole_j2000)
        lon = math.atan2(pole_vsop[1], pole_vsop[0])
        lat = math.asin(max(-1.0, min(1.0, pole_vsop[2])))
        parent_obl = math.pi / 2.0 - lat
        parent_nod = lon + math.pi / 2.0
    else:
        parent_obl = math.radians(float(psec.get("rot_obliquity", "0.0")))
        parent_nod = math.radians(
            float(psec.get("rot_equator_ascending_node", "0.0"))
        )

    # Parent J2000 node longitude (SolarSystem.cpp:1170-1181)
    c_obl, s_obl = math.cos(parent_obl), math.sin(parent_obl)
    c_nod, s_nod = math.cos(parent_nod), math.sin(parent_nod)
    orbit_axis0 = (c_nod, s_nod, 0.0)
    orbit_axis1 = (-s_nod * c_obl, c_nod * c_obl, s_obl)
    orbit_pole = (s_nod * s_obl, -c_nod * s_obl, c_obl)
    j2000_pole = _mat_mul_vec(MAT_J2000_TO_VSOP87, (0.0, 0.0, 1.0))
    j2000_node = _cross(j2000_pole, orbit_pole)
    jn = _norm(j2000_node)
    j2000_node = (j2000_node[0] / jn, j2000_node[1] / jn, j2000_node[2] / jn)
    parent_j2000_lon = math.atan2(
        _dot(j2000_node, orbit_axis1), _dot(j2000_node, orbit_axis0)
    )

    # Orbit::setParentOrientation (Orbit.cpp:164-194)
    cj, sj = math.cos(parent_j2000_lon), math.sin(parent_j2000_lon)
    rot_to_vsop = (
        c_nod * cj - s_nod * c_obl * sj, -c_nod * sj - s_nod * c_obl * cj,  s_nod * s_obl,
        s_nod * cj + c_nod * c_obl * sj, -s_nod * sj + c_nod * c_obl * cj, -c_nod * s_obl,
        s_obl * sj,                       s_obl * cj,                       c_obl,
    )

    # Moon Keplerian elements (SolarSystem.cpp:1074-1147)
    ecc = float(sec.get("orbit_eccentricity", "0.0"))
    if ecc >= 1.0:
        raise SystemExit(
            f"ERROR: [{moon_key}] has eccentricity {ecc} >= 1 (only elliptical orbits supported)."
        )
    if "orbit_pericenterdistance" in sec:
        q_au = float(sec["orbit_pericenterdistance"]) / AU_KM
    elif "orbit_semimajoraxis" in sec:
        q_au = float(sec["orbit_semimajoraxis"]) * (1.0 - ecc) / AU_KM
    else:
        raise SystemExit(
            f"ERROR: [{moon_key}] has neither orbit_PericenterDistance nor orbit_SemiMajorAxis."
        )

    if "orbit_meanmotion" in sec:
        mean_motion = math.radians(float(sec["orbit_meanmotion"]))
    elif "orbit_period" in sec:
        mean_motion = 2.0 * math.pi / float(sec["orbit_period"])
    else:
        raise SystemExit(
            f"ERROR: [{moon_key}] has neither orbit_MeanMotion nor orbit_Period."
        )

    asc_node = math.radians(float(sec.get("orbit_ascendingnode", "0.0")))
    if "orbit_argofpericenter" in sec:
        arg_peri = math.radians(float(sec["orbit_argofpericenter"]))
        long_peri = arg_peri + asc_node
    else:
        long_peri = math.radians(float(sec.get("orbit_longofpericenter", "0.0")))
        arg_peri = long_peri - asc_node

    epoch = float(sec.get("orbit_epoch", str(J2000_JD)))
    if "orbit_timeatpericenter" in sec:
        t0 = float(sec["orbit_timeatpericenter"])
    else:
        if "orbit_meananomaly" in sec:
            m0 = math.radians(float(sec["orbit_meananomaly"]))
        elif "orbit_meanlongitude" in sec:
            m0 = math.radians(float(sec["orbit_meanlongitude"])) - long_peri
        else:
            raise SystemExit(
                f"ERROR: [{moon_key}] needs orbit_TimeAtPericenter, "
                f"orbit_MeanAnomaly, or orbit_MeanLongitude."
            )
        t0 = epoch - m0 / mean_motion

    inc = math.radians(float(sec.get("orbit_inclination", "0.0")))

    a_au = q_au / (1.0 - ecc)
    h1 = q_au * math.sqrt((1.0 + ecc) / (1.0 - ecc))
    cw, sw = math.cos(arg_peri), math.sin(arg_peri)
    c_om, s_om = math.cos(asc_node), math.sin(asc_node)
    ci, si = math.cos(inc), math.sin(inc)
    px = -sw * s_om * ci + cw * c_om
    qx = -cw * s_om * ci - sw * c_om
    py = sw * c_om * ci + cw * s_om
    qy = cw * c_om * ci - sw * s_om
    pz = sw * si
    qz = cw * si

    def pos_j2000(jde):
        # KeplerOrbit::InitEll (Orbit.cpp:90-125)
        m = (mean_motion * (jde - t0)) % (2.0 * math.pi)
        e_anom = m + 0.85 * ecc * (-1.0 if m > math.pi else 1.0)
        for _ in range(11):
            e_prev = e_anom
            f2 = ecc * math.sin(e_anom)
            f = e_anom - f2 - m
            f1 = 1.0 - ecc * math.cos(e_anom)
            sgn = 1.0 if f1 >= 0.0 else -1.0
            e_anom += (-5.0 * f) / (
                f1 + sgn * math.sqrt(abs(16.0 * f1 * f1 - 20.0 * f * f2))
            )
            if abs(e_anom - e_prev) < 1e-10:
                break

        r_cos_nu = a_au * (math.cos(e_anom) - ecc)
        r_sin_nu = h1 * math.sin(e_anom)
        p = (
            px * r_cos_nu + qx * r_sin_nu,
            py * r_cos_nu + qy * r_sin_nu,
            pz * r_cos_nu + qz * r_sin_nu,
        )
        v_vsop = _mat_mul_vec(rot_to_vsop, p)
        return _mat_mul_vec(MAT_VSOP87_TO_J2000, v_vsop)

    return pos_j2000, parent_name


def fetch_horizons_vectors(cmd, parent_id, start_time, stop_time, step_size):
    """
    Query JPL Horizons for planetocentric J2000/ICRF position vectors.

    Returns a list of tuples ``(jd_tdb, calendar_date, (x, y, z))``.
    """
    params = {
        "format": "json",
        "MAKE_EPHEM": "YES",
        "COMMAND": f"'{cmd}'",
        "EPHEM_TYPE": "VECTORS",
        "CENTER": f"'500@{parent_id}'",
        "START_TIME": f"'{start_time}'",
        "STOP_TIME": f"'{stop_time}'",
        "STEP_SIZE": f"'{step_size}'",
        "REF_PLANE": "FRAME",
        "REF_SYSTEM": "ICRF",
        "OUT_UNITS": "AU-D",
        "VEC_TABLE": "1",
        "CSV_FORMAT": "YES",
    }

    resp = requests.get(HORIZONS_URL, params=params, timeout=60)
    resp.raise_for_status()
    data = resp.json()
    text = data.get("result", "")

    if "$$SOE" not in text:
        raise RuntimeError(
            f"No vector data from Horizons for COMMAND={cmd}:\n{text[:800]}"
        )

    block = text.split("$$SOE", 1)[1].split("$$EOE", 1)[0].strip()
    rows = []
    for line in block.splitlines():
        line = line.strip()
        if not line:
            continue
        row = next(csv.reader([line], skipinitialspace=True))
        # CSV columns for VEC_TABLE=1: JDTDB, Calendar Date, X, Y, Z
        jd = float(row[0])
        cal = row[1].strip()
        vec = (float(row[2]), float(row[3]), float(row[4]))
        rows.append((jd, cal, vec))

    if not rows:
        raise RuntimeError(f"Empty Horizons vector response for COMMAND={cmd}")
    return rows


def angular_sep_deg(v1, v2):
    """Return angular separation between two 3D vectors in degrees."""
    cos_a = _dot(v1, v2) / (_norm(v1) * _norm(v2))
    return math.degrees(math.acos(max(-1.0, min(1.0, cos_a))))


def default_ini_path():
    return os.path.normpath(
        os.path.join(
            os.path.dirname(os.path.abspath(__file__)),
            "..",
            "data",
            "ssystem_major.ini",
        )
    )


def parse_args():
    ap = argparse.ArgumentParser(
        description=(
            "Compare planetocentric KeplerOrbit directions from "
            "data/ssystem_major.ini against JPL Horizons vectors."
        ),
        epilog=(
            "Examples:\n"
            "  python3 %(prog)s pan naiad thalassa cressida\n"
            "  python3 %(prog)s ophelia --start 2000-01-01 --stop 2035-01-01 --step '1 y'"
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    ap.add_argument(
        "moons",
        nargs="+",
        help="One or more moon section names in ssystem_major.ini (e.g. pan naiad)",
    )
    ap.add_argument(
        "--ini",
        default=default_ini_path(),
        help="Path to ssystem_major.ini (default: ../data/ssystem_major.ini)",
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
        default="1 y",
        help="Horizons step size (default: '1 y')",
    )
    ap.add_argument(
        "-v",
        "--verbose",
        action="store_true",
        help="Print per-epoch angular errors",
    )
    return ap.parse_args()


def main():
    args = parse_args()
    cp = load_ini(args.ini)

    print(
        f"Range: {args.start} to {args.stop} (step {args.step}), ini: {args.ini}"
    )
    print(f"{'Moon':<12s} {'Parent':<9s} {'Samples':>7s} {'Max err (deg)':>13s}  Max-error date")
    print("-" * 64)

    for moon_arg in args.moons:
        key = moon_arg.lower()
        if key not in MOONS:
            raise SystemExit(
                f"ERROR: Unknown Horizons ID for moon '{moon_arg}'."
            )
        cmd, _ = MOONS[key]
        pos_fn, parent_name = build_kepler_orbit(cp, key)
        parent_id = PARENT_IDS.get(parent_name.lower())
        if not parent_id:
            raise SystemExit(
                f"ERROR: Unknown Horizons parent ID for '{parent_name}'."
            )

        rows = fetch_horizons_vectors(
            cmd, parent_id, args.start, args.stop, args.step
        )
        max_err = -1.0
        max_cal = ""
        for jd, cal, hvec in rows:
            svec = pos_fn(jd)
            err = angular_sep_deg(svec, hvec)
            if args.verbose:
                print(f"  {moon_arg:<10s} {cal}  err = {err:7.3f} deg")
            if err > max_err:
                max_err = err
                max_cal = cal

        print(
            f"{moon_arg:<12s} {parent_name:<9s} {len(rows):>7d} {max_err:>13.2f}  {max_cal}"
        )


if __name__ == "__main__":
    main()
