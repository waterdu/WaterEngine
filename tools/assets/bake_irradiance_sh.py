"""Bake normalized 3-band irradiance spherical harmonics for a Studio environment.

The output is a small JSON asset consumed by the Runner's
`environment.radiance.irradiance` field. Coefficients use Filament's
IndirectLight irradiance convention (Lambertian 1/pi and SH reconstruction
factors already folded in) and are normalized so the mean diffuse luminance
of sh[0] is 1.0. The engine multiplies them by `pbr.ambient_lux`, so
ambient_lux keeps owning the total diffuse energy while the environment
recipe supplies the directional shape and colour.

The engine's strict JSON parser is integer-only, so coefficients are stored
as fixed-point integers: value = coefficient * scale (scale = 1,000,000).
"""
import argparse
import json
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bake_radiance import source_pfm, source_recipe  # noqa: E402

# Real SH basis constants and irradiance convolution factors (Filament
# IndirectLight.h table). index(l,m) = l*(l+1)+m.
A0 = 0.282095
A1 = 0.488603
A2XY = 1.092548
A2Z = 0.315392
A2XY2 = 0.546274
# sh[i] = (1/pi) * A_i^2 * C_l * integral(L * f_i dw), with f_i the unit
# monomials [1, y, z, x, xy, yz, 3z^2-1, xz, x^2-y^2].
K0 = A0 * A0
K1 = A1 * A1 * 2.0 / 3.0
K2XY = A2XY * A2XY / 4.0
K2Z = A2Z * A2Z / 4.0
K2XY2 = A2XY2 * A2XY2 / 4.0


def sphere_samples(count):
    """Deterministic Fibonacci sphere directions (area-uniform)."""
    golden = math.pi * (3.0 - math.sqrt(5.0))
    for i in range(count):
        y = 1.0 - 2.0 * (i + 0.5) / count
        r = math.sqrt(max(0.0, 1.0 - y * y))
        phi = golden * i
        yield math.cos(phi) * r, y, math.sin(phi) * r


def bake_sh(src, samples=65536):
    acc = [[0.0, 0.0, 0.0] for _ in range(9)]
    for x, y, z in sphere_samples(samples):
        c = src((x, y, z))
        terms = (
            (K0, 1.0),
            (K1, y),
            (K1, z),
            (K1, x),
            (K2XY, x * y),
            (K2XY, y * z),
            (K2Z, 3.0 * z * z - 1.0),
            (K2XY, x * z),
            (K2XY2, x * x - y * y),
        )
        for i, (k, b) in enumerate(terms):
            w = k * b
            acc[i][0] += c[0] * w
            acc[i][1] += c[1] * w
            acc[i][2] += c[2] * w
    scale = 4.0 * math.pi / samples
    return [[v * scale for v in row] for row in acc]


def normalize(sh):
    lum = 0.2126 * sh[0][0] + 0.7152 * sh[0][1] + 0.0722 * sh[0][2]
    if not lum > 1e-9:
        raise ValueError("environment has no diffuse energy")
    return [[v / lum for v in row] for row in sh]


SCALE = 1000000


def write_sh(path, sh, source):
    path.parent.mkdir(parents=True, exist_ok=True)
    doc = {
        "bands": 3,
        "scale": SCALE,
        "sh": [[int(round(v * SCALE)) for v in row] for row in sh],
    }
    text = json.dumps(doc, separators=(",", ":")) + "\n"
    with path.open("x", encoding="utf-8", newline="\n") as f:
        f.write(text)


def main():
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    g = a.add_mutually_exclusive_group(required=True)
    g.add_argument("--recipe", type=Path)
    g.add_argument("--panorama", type=Path)
    a.add_argument("--output", required=True, type=Path)
    a.add_argument("--samples", type=int, default=65536)
    o = a.parse_args()
    if o.samples < 1024 or o.samples > 1 << 20:
        a.error("--samples must be in 1024..1048576")
    src = source_recipe(o.recipe) if o.recipe else source_pfm(o.panorama)
    sh = normalize(bake_sh(src, o.samples))
    write_sh(o.output, sh, (o.recipe or o.panorama).name)
    print(o.output, "sh0", sh[0], flush=True)


if __name__ == "__main__":
    main()
