"""Offline KTX1 baker for a linear RGB PFM or an original analytic environment."""
import argparse
import array
import hashlib
import json
import math
import struct
import sys
from pathlib import Path

TAU = math.tau
PI = math.pi
MAGIC = bytes.fromhex("ab4b5458203131bb0d0a1a0a")


def dot(a, b):
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]


def unit(v):
    d = 1/math.sqrt(dot(v, v))
    return v[0]*d, v[1]*d, v[2]*d


def direction(yaw, elevation):
    az, el = map(math.radians, (yaw, elevation))
    return math.sin(az)*math.cos(el), math.sin(el), math.cos(az)*math.cos(el)


def cubedir(f, u, v):
    # OpenGL cube face order and cube t=-Y. Filament's mirrored cubemap
    # points the image's -Z face toward world +Z.
    x, y, z = [(1,-v,-u),(-1,-v,u),(u,1,v),(u,-1,-v),(u,-v,1),(-u,-v,-1)][f]
    return unit((x, y, -z))


def triplet(item, key):
    v = item[key]
    if not isinstance(v,list) or len(v)!=3 or any(not isinstance(x,(int,float)) or not 0<=x<=64 for x in v):
        raise ValueError("expected 3 finite scene-linear values in 0..64 for "+key)
    return tuple(v)


def source_recipe(path):
    v = json.loads(path.read_text(encoding="utf8"))
    zen, horizon, ground = (triplet(v,k) for k in ("zenith","horizon","ground"))
    cloud = v.get("cloud",{})
    strength = float(cloud.get("strength",0.0))
    if not 0 <= strength <= 1:
        raise ValueError("cloud strength outside 0..1")
    cloud_rgb = triplet(cloud,"color") if cloud else (0.,0.,0.)
    seed = float(v.get("phase",0.0))
    spots = []
    for s in v.get("spots",[]):
        radius = float(s["degrees"])
        if not 1<=radius<=85 or len(spots)>=8:
            raise ValueError("spot radius out of range or too many spots")
        rim = math.cos(math.radians(radius))
        # The smooth halo begins at twice the disc size, capped at a hemisphere.
        halo = math.cos(math.radians(min(85,radius*2)))
        spots.append((direction(float(s["yaw"]),float(s["elevation"])),rim,halo,triplet(s,"color"),bool(s.get("disc",False))))
    def src(d):
        x, y, z = d
        t = abs(y)**.52
        pole = zen if y>=0 else ground
        c = [horizon[i]*(1-t)+pole[i]*t for i in range(3)]
        if strength and y>-.05:
            # Shared direction space avoids seams; two broad cloud banks and small
            # noise bands, all fixed rather than updated per rendered frame.
            wave=(.43*math.sin(x*15+z*11+seed+y*8)
                +.25*math.sin(z*23-y*22+x*9-seed)
                +.13*math.sin((x+z)*51+y*29+seed)
                +.08*math.sin(x*96-z*81+y*33)
                +.025*math.sin(z*181-y*73+x*58))
            cov=max(0.,min(1.,(wave-.03+y*.37)*1.8))
            bank=math.exp(-((y-.11)/.22)**2)
            alpha=cov*bank*strength
            silver=max(0.,min(1.,(wave-.15)*1.7))*alpha
            c=[c[i]*(1-alpha*.87)+cloud_rgb[i]*(alpha*.62+silver*.65) for i in range(3)]
        for sd,rim,halo,rgb,disc in spots:
            a=dot(d,sd)
            if a<=halo:
                continue
            if disc:
                w=max(0.,min(1.,(a-rim)/max(.00001,(1-rim)*.20)))
                glow=((a-halo)/(1-halo))**5*.10
                crater=.78+.16*math.sin(x*136-y*118+z*46)*math.sin(y*173+z*76)
                w=w*crater+glow
            else:
                w=((a-halo)/(1-halo))**4
            c=[c[i]+rgb[i]*w for i in range(3)]
        return c
    return src


def source_pfm(path):
    with path.open("rb") as f:
        if f.readline().strip() != b"PF":
            raise ValueError("expected three-channel RGB PFM")
        w,h=map(int,f.readline().split())
        scale=float(f.readline())
        if not 4<=h<=2048 or w!=h*2 or not 0<abs(scale)<=64:
            raise ValueError("expected 2:1 panorama with height 4..2048 and finite positive magnitude scale")
        pixels=array.array("f")
        pixels.frombytes(f.read(w*h*12))
        if len(pixels)!=w*h*3 or f.read(1):
            raise ValueError("incorrect panorama byte count")
    if (scale<0) != (sys.byteorder=="little"):
        pixels.byteswap()
    scale=abs(scale)
    if any(not math.isfinite(x) for x in pixels):
        raise ValueError("non-finite PFM radiance")
    def src(d):
        # PFM rows start at the lower edge: world up is the last row.
        xx=((math.atan2(d[0],d[2])/TAU+.5)*w-.5)
        yy=max(0.,min(h-1.,((math.asin(max(-1.,min(1.,d[1])))/PI+.5)*h-.5)))
        xi, yi = math.floor(xx), math.floor(yy)
        fx, fy = xx-xi, yy-yi
        a=(yi*w+xi%w)*3; b=(yi*w+(xi+1)%w)*3
        c=(min(h-1,yi+1)*w+xi%w)*3; e=(min(h-1,yi+1)*w+(xi+1)%w)*3
        return [max(0.,((pixels[a+i]*(1-fx)+pixels[b+i]*fx)*(1-fy)+(pixels[c+i]*(1-fx)+pixels[e+i]*fx)*fy)*scale) for i in range(3)]
    return src


def uintfloat(x, bits):
    half=struct.unpack("<H",struct.pack("<e",max(0.,min(65000.,x))))[0]
    exponent, fraction=half>>10, half&1023
    shift=10-bits
    rounded=(fraction+(1<<(shift-1))-1+((fraction>>shift)&1))>>shift
    return min((30<<bits)|((1<<bits)-1),(exponent<<bits)+rounded)


def packed(c):
    return uintfloat(c[0],6) | uintfloat(c[1],6)<<11 | uintfloat(c[2],5)<<22


def ggx(rough, count):
    # Hammersley low-discrepancy points. For V=N, rotate reflected
    # half-vectors to world and accumulate only the upper hemisphere.
    out=[]
    a2=rough**4
    for i in range(count):
        b=0.; a=i; place=.5
        while a:
            b+=(a&1)*place
            place*=.5
            a>>=1
        phi=(i+.5)/count*TAU
        hz=math.sqrt((1-b)/(1+(a2-1)*b))
        t=math.sqrt(max(0.,1-hz*hz))*2*hz
        z=2*hz*hz-1
        if z>0:
            out.append((math.cos(phi)*t, math.sin(phi)*t, z))
    return out


def filtered(src,d,samples):
    nx,ny,nz=d
    tangent=unit((-nz,0,nx)) if abs(ny)<.999 else unit((0,nz,-ny))
    tx,ty,tz=tangent
    bx,by,bz=ny*tz-nz*ty,nz*tx-nx*tz,nx*ty-ny*tx
    r=g=b=total=0.
    for x,y,z in samples:
        c=src((tx*x+bx*y+nx*z,ty*x+by*y+ny*z,tz*x+bz*y+nz*z))
        r+=c[0]*z
        g+=c[1]*z
        b+=c[2]*z
        total+=z
    return r/total,g/total,b/total


def lod_to_roughness(level, levels, convention):
    x=level/max(1,levels-1)
    # Invert Filament v1.81.2's perceptual roughness -> normalized LOD
    # r(2-r). Keep original linear behavior for existing bake recipes.
    return 1-math.sqrt(1-x) if convention=="filament" else x


def bake(src,dest,side,reflection,sample_count,convention="legacy-linear"):
    levels=side.bit_length()
    result=bytearray(MAGIC+struct.pack("<13I",0x04030201,0x8c3b,4,0x1907,0x8c3a,0x1907,
                                       side,side,0,0,6,levels,0))
    for level in range(levels):
        n=side>>level
        result.extend(struct.pack("<I",n*n*4))
        rough=lod_to_roughness(level,levels,convention)
        samples=ggx(rough,sample_count) if reflection and level else None
        for f in range(6):
            for j in range(n):
                v=(j+.5)*2/n-1
                for i in range(n):
                    u=(i+.5)*2/n-1
                    d=cubedir(f,u,v)
                    if samples:
                        c=filtered(src,d,samples)
                    elif not reflection and level:
                        cs=[src(cubedir(f,u+du/n,v+dv/n)) for du,dv in ((-.45,-.45),(.45,-.45),(-.45,.45),(.45,.45))]
                        c=tuple(sum(k[c] for k in cs)*.25 for c in range(3))
                    else:
                        c=src(d)
                    result.extend(struct.pack("<I",packed(c)))
    dest.parent.mkdir(parents=True,exist_ok=True)
    with dest.open("xb") as f:
        f.write(result)
    print(dest,len(result),hashlib.sha256(result).hexdigest(),flush=True)


def main():
    a=argparse.ArgumentParser(description=__doc__)
    g=a.add_mutually_exclusive_group(required=True)
    g.add_argument("--recipe",type=Path)
    g.add_argument("--panorama",type=Path,help="scene-linear RGB PFM, yaw zero is +Z")
    a.add_argument("--output",required=True,type=Path)
    a.add_argument("--kind",required=True,choices=["sky","reflections"])
    a.add_argument("--face",type=int,choices=[4,8,16,32,64,128,256],default=64)
    a.add_argument("--samples",type=int,choices=[16,32,64,128,256],default=64)
    a.add_argument("--lod-convention",choices=["legacy-linear","filament"],default="legacy-linear",
                   help="prefilter-only roughness convention; default preserves old artifacts")
    o=a.parse_args()
    if o.kind!="reflections" and o.lod_convention!="legacy-linear":
        a.error("--lod-convention filament requires --kind reflections")
    bake(source_recipe(o.recipe) if o.recipe else source_pfm(o.panorama),o.output,o.face,o.kind=="reflections",o.samples,o.lod_convention)


if __name__=="__main__":
    main()
