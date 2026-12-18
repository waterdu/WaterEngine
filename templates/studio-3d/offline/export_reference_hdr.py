"""Export the original analytic Studio radiance as a scene-linear RGBE lat-long.
Output is for engine-to-engine calibration only, not a runtime project asset."""
from __future__ import annotations
import argparse
import math
from pathlib import Path
import sys

ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/"tools/assets"))
from bake_radiance import source_recipe

def rgbe(c):
    m=max(c)
    if m<=1e-32:
        return (0,0,0,0)
    f,e=math.frexp(m)
    s=256*f/m
    return (*[min(255,int(v*s)) for v in c],e+128)

def export(path,height):
    src=source_recipe(Path(__file__).with_name("reflections.json"))
    width=height*2
    with path.open("xb") as f:
        f.write(f"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {height} +X {width}\n".encode("ascii"))
        for j in range(height):
            lat=(.5-(j+.5)/height)*math.pi
            c=math.cos(lat)
            row=[rgbe(src((math.sin(phi)*c,math.sin(lat),math.cos(phi)*c)))
                 for phi in ((i+.5-width*.5)*2*math.pi/width for i in range(width))]
            f.write(bytes((2,2,width>>8,width&255)))
            for channel in range(4):
                for k in range(0,width,120):
                    chunk=row[k:k+120]
                    f.write(bytes([len(chunk),*[p[channel] for p in chunk]]))

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output",required=True,type=Path)
    p.add_argument("--height",type=int,choices=(128,256,512),default=256)
    a=p.parse_args()
    export(a.output,a.height)
