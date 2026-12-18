#!/usr/bin/env python3
"""Generate the owned Studio 3D reference GLBs. Standard library only."""
from pathlib import Path
import argparse,json,math,struct,zlib
from collections import defaultdict
PI=math.pi
def png(w,h,fn):
    def c(t,d): return struct.pack(">I",len(d))+t+d+struct.pack(">I",zlib.crc32(t+d))
    data=b"".join(b"\0"+b"".join(bytes(fn(x,y)) for x in range(w)) for y in range(h))
    return bytes.fromhex("89504e470d0a1a0a")+c(b"IHDR",struct.pack(">IIBBBBB",w,h,8,6,0,0,0))+c(b"IDAT",zlib.compress(data,9))+c(b"IEND",b"")
def face(normal, verts):
    a,b,c=(verts[i] for i in (0,1,2))
    v=tuple(b[i]-a[i] for i in range(3)); w=tuple(c[i]-a[i] for i in range(3))
    cross=(v[1]*w[2]-v[2]*w[1],v[2]*w[0]-v[0]*w[2],v[0]*w[1]-v[1]*w[0])
    assert sum(a*b for a,b in zip(cross,normal))>0
    return verts,[normal]*4,[(0,0),(1,0),(1,1),(0,1)],[0,1,2,0,2,3]
def box(cx,y,cz,w,h,d):
    a,b=cx-w/2,cx+w/2;c,e=cz-d/2,cz+d/2;z=y+h
    return [
      face((0,1,0),[(a,z,e),(b,z,e),(b,z,c),(a,z,c)]),
      face((0,-1,0),[(a,y,c),(b,y,c),(b,y,e),(a,y,e)]),
      face((0,0,1),[(a,y,e),(b,y,e),(b,z,e),(a,z,e)]),
      face((0,0,-1),[(b,y,c),(a,y,c),(a,z,c),(b,z,c)]),
      face((1,0,0),[(b,y,e),(b,y,c),(b,z,c),(b,z,e)]),
      face((-1,0,0),[(a,y,c),(a,y,e),(a,z,e),(a,z,c)])]
def sphere(cx,cy,cz,r,size=(1,1,1),rings=20,steps=40):
    p=[];n=[];uv=[];idx=[]
    for j in range(rings+1):
        theta=PI*j/rings
        for i in range(steps+1):
            phi=2*PI*i/steps
            a=(math.sin(theta)*math.cos(phi),math.cos(theta),math.sin(theta)*math.sin(phi))
            v=tuple(a[k]/size[k] for k in range(3)); mag=math.sqrt(sum(x*x for x in v))
            p.append(tuple(o+a[k]*r*size[k] for k,o in enumerate((cx,cy,cz))));n.append(tuple(x/mag for x in v))
            uv.append((i/steps,j/rings))
    for j in range(rings):
        for i in range(steps):
            a=j*(steps+1)+i;b=a+1;c=a+steps+1;d=c+1
            if j:idx += [a,b,c]
            if j<rings-1:idx += [b,d,c]
    return [(p,n,uv,idx)]
class Scene:
    def __init__(self):
        self.g={"asset":{"version":"2.0","generator":"WaterEngine Studio original procedural content"},"scene":0,"scenes":[{"nodes":[]}],"nodes":[],"meshes":[],"materials":[],"buffers":[{}],"bufferViews":[],"accessors":[]}
        self.data=bytearray()
    def view(self,data,target=None):
        self.data+=bytes((-len(self.data))%4); spec={"buffer":0,"byteOffset":len(self.data),"byteLength":len(data)}
        if target:spec["target"]=target
        self.data+=data; self.g["bufferViews"].append(spec);return len(self.g["bufferViews"])-1
    def accessor(self,values,kind='SCALAR',code='f',target=None,limits=False):
        dim={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4}[kind]
        rows=[(v,) for v in values] if dim==1 else values
        data=struct.pack('<'+code*(len(values)*dim),*(y for row in rows for y in row))
        spec={'bufferView':self.view(data,target),'componentType':{'f':5126,'H':5123}[code],'count':len(rows),'type':kind}
        if limits:
            spec['min']=[min(row[i] for row in rows) for i in range(dim)];spec['max']=[max(row[i] for row in rows) for i in range(dim)]
        self.g['accessors'].append(spec);return len(self.g['accessors'])-1
    def material(self,name,rgb,m=0,r=.65,**ext):
        spec={'name':name,'pbrMetallicRoughness':{'baseColorFactor':[*rgb,1],'metallicFactor':m,'roughnessFactor':r},**ext}
        self.g['materials'].append(spec);return len(self.g['materials'])-1
    def texture(self,name,blob):
        for k in ('textures','images','samplers'): self.g.setdefault(k,[])
        if not self.g['samplers']:self.g['samplers'].append({'minFilter':9987,'magFilter':9729,'wrapS':33071,'wrapT':33071})
        self.g['images'].append({'name':name,'mimeType':'image/png','bufferView':self.view(blob)})
        self.g['textures'].append({'source':len(self.g['images'])-1,'sampler':0})
        return len(self.g['textures'])-1
    def node(self,name,shape):
        primitives=[]
        for material, parts in shape.items():
            points=[]; normals=[]; uv=[]; indices=[]
            for p,n,t,idx in parts:
                indices.extend(len(points)+i for i in idx);points.extend(p);normals.extend(n);uv.extend(t)
            primitives.append({"attributes":{"POSITION":self.accessor(points,'VEC3',target=34962,limits=True),"NORMAL":self.accessor(normals,'VEC3',target=34962),"TEXCOORD_0":self.accessor(uv,'VEC2',target=34962)},"indices":self.accessor(indices,code='H',target=34963),"material":material})
        self.g['meshes'].append({'name':name,'primitives':primitives})
        i=len(self.g['nodes']);self.g['nodes'].append({'mesh':len(self.g['meshes'])-1,'name':name})
        self.g['scenes'][0]['nodes'].append(i);return i
    def bytes(self):
        self.g['buffers'][0]['byteLength']=len(self.data)
        j=json.dumps(self.g,separators=(',',':'),ensure_ascii=True).encode();j+=b' '*((-len(j))%4)
        b=self.data+bytes((-len(self.data))%4)
        return struct.pack('<4sII',b'glTF',2,28+len(j)+len(b))+struct.pack('<I4s',len(j),b'JSON')+j+struct.pack('<I4s',len(b),b'BIN\0')+b
def satin_silver(s,metal):
    """Core glTF PBR, with the same base metal as the polished control."""
    size=128
    def grain(x,y):
        u,v=(x+.5)/size,(y+.5)/size
        taper=math.sin(PI*v)**2
        drift=.34*math.sin(2*PI*3*u)
        return (taper, math.sin(2*PI*(29*v+drift)),
                math.sin(2*PI*(47*v-drift)),
                math.sin(2*PI*(2*v+u))*math.cos(2*PI*3*u))
    def roughness(x,y):
        t,r,f,b=grain(x,y)
        return 255,round(255*(.46+t*(.011*r+.008*f+.009*b))),255,255
    def normal(x,y):
        t,r,f,b=grain(x,y)
        nx=t*(.013*b+.012*f)
        ny=t*(.038*r+.026*f)
        return (round(127.5*(nx+1)),round(127.5*(ny+1)),
                round(127.5*(math.sqrt(1-nx*nx-ny*ny)+1)),255)
    mr=s.texture('Satin silver linear roughness G / metallic B',png(size,size,roughness))
    nm=s.texture('Satin silver linear tangent normal',png(size,size,normal))
    s.g['materials'][metal]['pbrMetallicRoughness']['metallicRoughnessTexture']={'index':mr}
    s.g['materials'][metal]['normalTexture']={'index':nm,'scale':.85}
    return metal
def calibration():
    s=Scene(); sh=defaultdict(list)
    sand=s.material('Neutral plaster',(0.50,.49,.45),r=.83)
    dark=s.material('Graphite floor',(.145,.159,.166),r=.66)
    rim=s.material('Slate edges',(.062,.079,.083),r=.48)
    trim=s.material('Warm brass',(.65,.38,.18),m=.85,r=.3)
    teal=s.material('Teal ceramic',(.021,.24,.23),r=.26)
    gray=s.material('Middle-grey matte',(.18,.18,.18),r=.9)
    pale=s.material('Pale porcelain',(.77,.75,.69),r=.32)
    silver=s.material('Polished metal',(.78,.78,.78),m=1,r=.13)
    rough=s.material('Satin-machined silver',(.78,.78,.78),m=1,r=1)
    glow=s.material('Practical diffuser',(.78,.50,.27),r=.35,emissiveFactor=[.80,.37,.13])
    mask=s.material('Fine mask test',(.16,.48,.43),r=.60,alphaMode='MASK',alphaCutoff=.5,doubleSided=True)
    tex=s.texture('Procedural perforations',png(64,64,lambda x,y:(255,255,255,255 if (x%8 in (0,1,2) or y%8 in (0,1)) else 0)))
    s.g['materials'][mask]['pbrMetallicRoughness']['baseColorTexture']={'index':tex}
    satin_silver(s,rough)
    def q(m,*v):sh[m].extend(box(*v))
    q(dark,0,-.28,0,14,.28,11)
    q(rim,-3.25,0,2.05,1.45,.11,1.48)
    q(trim,-3.25,.11,2.05,1.32,.028,1.34)
    q(sand,0,0,-3.8,13,4.8,.24)
    q(rim,0,0,-3.62,13,.22,.18)
    for x in (-5.4,-3.7,3.7,5.4):
        q(rim,x,0,-3.58,.10,4.6,.19)
        q(glow,x,3.98,-3.44,.032,.51,.10)
    q(sand,0,4.52,-3.52,13,.30,.48)
    for x in (-3.0,-1.0,1.0,3.0):
        q(rim,x,0,-.25,1.7,.19,2.01)
        q(trim,x,.19,-.25,1.61,.045,1.92)
        q(sand,x,.235,-.25,1.53,.39,1.84)
    for x,m in ((-3,gray),(-1,pale),(1,silver),(3,rough)):
        # Preserve the original three controls at their original tessellation.
        rings,steps=(48,96) if m==rough else (20,40)
        sh[m].extend(sphere(x,1.256,-.25,.63,rings=rings,steps=steps))
    for x in (-4.65,4.65):
        q(rim,x,0,.50,.65,.075,.91)
        for i in range(8):q(trim,x+(i-3.5)*.071,.075,.50,.018,1.46,.06)
        q(teal,x,1.53,.50,.69,.039,.10)
    sh[mask].append(face((0,0,1),[(4.45,.20,-.75),(5.48,.20,-.75),(5.48,1.50,-.75),(4.45,1.50,-.75)]))
    s.node('Studio calibration fixtures',sh)
    arm={trim:box(0,0,0,.11,.84,.11),teal:box(.27,.58,0,.46,.17,.11)}
    i=s.node('Moving highlight target',arm)
    s.g['nodes'][i]['translation']=[0,.13,1.91]
    angles=[0,PI/2,PI,PI*1.5,PI*2]
    vals=[(0,math.sin(a/2),0,math.cos(a/2)) for a in angles]
    s.g['animations']=[{'name':'Sweep','samplers':[{'input':s.accessor([0.,1.6,3.2,4.8,6.4],limits=True),'interpolation':'LINEAR','output':s.accessor(vals,'VEC4')}],'channels':[{'sampler':0,'target':{'node':i,'path':'rotation'}}]}]
    return s
def display(style):
    s=Scene()
    if style=='ceramic':
        a=s.material('Glazed teal',(.025,.33,.29),r=.23)
        b=s.material('Porcelain pale',(.76,.73,.64),r=.45)
        items={a:sphere(0,.60,0,.55,(.89,1.08,.89)),b:sphere(0,1.21,0,.25,(1,.65,1))}
    else:
        a=s.material('Copper',(.64,.35,.20),m=.95,r=.29)
        b=s.material('Carbon base',(.049,.067,.079),r=.64)
        items={a:sphere(0,.77,0,.52,(.86,1.17,.86)),b:box(0,0,0,.96,.2,.96)}
    i=s.node('Replaceable '+style,items)
    s.g['animations']=[{'name':'Standstill','samplers':[{'input':s.accessor([0.,1.],limits=True),'interpolation':'LINEAR','output':s.accessor([(0,0,0),(0,0,0)],'VEC3')}],'channels':[{'sampler':0,'target':{'node':i,'path':'translation'}}]}]
    return s
def main():
    p=argparse.ArgumentParser();p.add_argument('out',type=Path);a=p.parse_args()
    a.out.mkdir(parents=True,exist_ok=True)
    for name,s in [('calibration.glb',calibration()),('display-ceramic.glb',display('ceramic')),('display-copper.glb',display('copper'))]:
        (a.out/name).write_bytes(s.bytes())
if __name__=='__main__':main()
