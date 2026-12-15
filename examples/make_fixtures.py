"""Regenerate the original test assets. Normal builds use the checked-in copies."""
from pathlib import Path
from math import sin, cos, pi, exp, hypot
import struct
import wave
import hashlib

assets = Path(__file__).resolve().parent / 'assets'
with (assets / 'spark.tga').open('wb') as f:
    f.write(struct.pack('<BBB9xHHBB',0,0,2,48,48,32,40))
    for y in range(48):
        for x in range(48):
            u,v = abs(x-23.5)/24,abs(y-23.5)/24
            r = hypot(u,v)
            a = min(1, max(0, 1-r) ** 3 + exp(-42*u*v-3*r)*(1-r)*1.45)
            f.write(bytes((238,247,int(100+155*exp(-r*7)),round(255*max(0,a)))))
with wave.open(str(assets / 'arrival.wav'),'wb') as out:
    out.setparams((1,2,48000,0,'NONE','NONE'))
    for i in range(24000):
        t = i / 48000
        value = (sin(2*pi*528*t)+.4*sin(2*pi*792*t)) * min(1,100*t) * exp(-11*t)
        out.writeframesraw(struct.pack('<h', round(8800*value)))
# Each triangular facet has its own vertices so the colour seam is preserved.
ring = lambda r,y,k: [(r*cos((i+k)*pi/4),y,r*sin((i+k)*pi/4)) for i in range(8)]
top,belt,base = ring(.42,.81,.5),ring(1.06,.18,0),ring(.91,-.17,.25)
colors=['68e9ce','62abc4','a7fff0','3bbfb8','5cdaba','86cddf','2eb39e','3f8aa4']
vertices=[]
def face(a,b,c,p,q,r):
    for (x,y,z),rgb in zip((a,b,c),(p,q,r)):
        vertices.append(f'      <vertex posx="{x:.6f}" posy="{y:.6f}" posz="{z:.6f}" color="0xff{rgb}"/>')
for i in range(8):
    j=(i+1)%8
    face((0,.94,0),top[i],top[j],'eafffb',colors[i],'91fce2')
    face(top[i],belt[i],belt[j],'c8fff0',colors[i],colors[j])
    face(top[i],top[j],belt[j],colors[j],'ebfffa',colors[(i+3)%8])
    face(belt[i],base[i],belt[j],colors[i],'196993','33869e')
    face(belt[j],base[i],base[j],colors[j],'479b98','22566a')
    face(base[i],base[j],(0,-1.36,0),colors[(i+5)%8],'298aab','122e50' if i%2 else '77e0ea')
indices = [f'      <index value="{i}"/>' for i in range(len(vertices))]
mesh = ['<root>','  <mesh name="crystal" texname="" is_transparent="0">','    <vertices>',*vertices,'    </vertices>',
        '    <indexes>',*indices,'    </indexes>','  </mesh>','</root>']
(assets/'crystal.3dmsh').write_text('\n'.join(mesh)+'\n',encoding='utf-8',newline='\n')
entries = [p for p in sorted(assets.iterdir()) if p.is_file() and p.name!='Manifest.xml']
manifest = ['<Manifest version="1.0.0.1" items_number="%d">'%len(entries)]
for path in entries:
    digest = hashlib.md5(path.read_bytes()).hexdigest()
    manifest.append(f'  <File name="{path.name}" md5="{digest}"/>')
(assets/'Manifest.xml').write_text('\n'.join(manifest+['</Manifest>'])+'\n',encoding='utf-8',newline='\n')
