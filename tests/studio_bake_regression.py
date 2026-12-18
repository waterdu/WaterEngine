"""Golden and numeric checks for the opt-in Studio reflection bake (stdlib only)."""
from hashlib import sha256
from math import isclose
from pathlib import Path
import json
import os
import struct
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/assets'))
from bake_radiance import lod_to_roughness

def main(out):
    assert not out.exists(), "choose a fresh test directory"
    out.mkdir(parents=True)
    for n in (4,7,9):
        for i in range(n):
            r=lod_to_roughness(i,n,'filament')
            assert isclose(r*(2-r),i/(n-1),abs_tol=1e-10)
    recipe=ROOT/'templates/studio-3d/offline/reflections.json'
    baker=ROOT/'tools/assets/bake_radiance.py'
    args=[sys.executable,'-B',str(baker),'--recipe',str(recipe),'--kind','reflections']
    def run(cmd,output):
        subprocess.run([*args,*cmd,'--output',str(output)],check=True)
        return output.read_bytes()
    old=run(['--face','32','--samples','64'],out/'legacy.ktx')
    assert sha256(old).hexdigest()=='a97071280fb976e4962febcec1be59c5422c4b97581bb50dd066bb1b3d07aa8f'
    new=run(['--face','128','--samples','256','--lod-convention','filament'],out/'filament.ktx')
    assert sha256(new).digest()==sha256((ROOT/'templates/studio-3d/assets/studio-reflections.ktx').read_bytes()).digest()
    assert struct.unpack_from('<I',new,36)[0]==128 and struct.unpack_from('<I',new,56)[0]==8
    bad=out/'invalid.ktx'
    r=subprocess.run([*args,'--kind','sky','--lod-convention','filament','--output',str(bad)],capture_output=True)
    assert r.returncode!=0 and not bad.exists() and b'requires --kind reflections' in r.stderr
    sh_baker=ROOT/'tools/assets/bake_irradiance_sh.py'
    sh_out=out/'studio-irradiance.json'
    subprocess.run([sys.executable,'-B',str(sh_baker),'--recipe',str(recipe),'--output',str(sh_out),
                    '--samples','65536'],check=True)
    assert sha256(sh_out.read_bytes()).digest()==sha256((ROOT/'templates/studio-3d/assets/studio-irradiance.json').read_bytes()).digest()
    doc=json.loads(sh_out.read_text(encoding='utf-8'))
    assert doc['bands']==3 and doc['scale']==1000000 and len(doc['sh'])==9
    assert all(len(row)==3 and all(isinstance(v,int) and abs(v)<=32*doc['scale'] for v in row) for row in doc['sh'])
    r0,g0,b0=doc['sh'][0]
    lum=(0.2126*r0+0.7152*g0+0.0722*b0)/doc['scale']
    assert abs(lum-1.0)<1e-4
    sh_bad=out/'sh-invalid.json'
    r=subprocess.run([sys.executable,'-B',str(sh_baker),'--recipe',str(recipe),'--output',str(sh_bad),'--samples','512'],capture_output=True)
    assert r.returncode!=0 and not sh_bad.exists() and b'samples must be in 1024' in r.stderr
    print('STUDIO_BAKE_PASS legacy bytes, exact inverse, promoted asset bytes, invalid sky mode, irradiance SH JSON bytes')

if __name__=='__main__':
    main(Path(sys.argv[1]))
