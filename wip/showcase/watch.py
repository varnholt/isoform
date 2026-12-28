from naut import *
from scene1 import pl,panel
from math import *
D="D:/media/isoform_nautilus/"
UP=dict(type="facing_up",values=dict(angle=20,softness=10))
def layer(t,v,mask=None,bump=None,strength=0,shade=0,space="object"):
    d=dict(look=dict(type=t,values=v),space=space)
    if mask: d["mask"]=mask
    if bump: d["bump"]=dict(type=bump[0],values=bump[1],strength=strength,shade=shade)
    return d
part=lambda k:dict(type="part",values=dict(number=k))
STEEL=[.56,.56,.58]; RHOD=[.60,.595,.59]; BRASS=[.83,.60,.28]; GOLD=[.93,.66,.32]
met=lambda c,r:("basic",dict(color=c,roughness=r,metallic=1))
def L(m,**k): return layer(m[0],m[1],**k)
def polished(c,r=.10): return [L(met(c,r))]
def striped(c,w=15,a=0): return [L(met(c,.09)),L(met(c,.2),mask=UP,bump=("geneva_stripes",dict(width=w,angle=a,grain=.45)),strength=1.25)]
def burst(c,**v): return [L(met(c,.1)),L(met(c,.2),mask=UP,bump=("sunburst",dict(dict(grain=.7),**v)),strength=.045)]
brass_wheel=burst(BRASS,circles=1,grain=.6)
blue=[L(("basic",dict(color=[.035,.09,.50],roughness=.12,metallic=1)))]
jewelm=[L(("glass",dict(color=[.62,.004,.035],roughness=.04,clarity=.6))),L(met(GOLD,.1),mask=part(2)),L(met(STEEL,.08),mask=part(3))]
def sh(name,t,v,pos,m,rot=0,mods=(),op=None):
    r=o(name,t,v,pos,(0,0,rot),m,mods)
    if op: r["operation"]=op
    return r
def group(name,ch):
    n[0]+=1
    return dict(id=n[0],kind="group",name=name,operation=dict(type="union"),children=ch,modifiers=[],transform=dict(position=[0,0,0]))
def ext(h,bevel=1.6): return [dict(type="extrude",values=dict(height=h,bevel=bevel))]
def outline(name,pts,z,h,m,bevel=1.8): return sh(name,"outline",dict(points=[list(p) for p in pts]),(0,0,z),m,mods=ext(h,bevel))
def cut(name,x,y,z,r,m,ch=1.2): return sh(name,"cylinder",dict(radius=r,height=60),(x,y,z),m,op=dict(type="subtract_chamfer",values=dict(radius=ch)))
def polar(cx,cy,r,a): return (cx+r*cos(radians(a)),cy+r*sin(radians(a)))
def screw(x,y,z,r=7,rot=0): return sh("Blued screw","slotted_screw",dict(radius=r,height=.8*r,slot=.24*r,bevel=.13*r),(x,y,z),blue,rot)
def jewel(x,y,z,r=6,s=2.4): return sh("Ruby","watch_jewel",dict(radius=r,setting=s,height=3.2,pivot=.17*r),(x,y,z),jewelm)
def wheel(name,x,y,z,r,t,m,**v):
    d=dict(radius=r,teeth=t,tooth_depth=2.6,rim=4.5,spokes=5,spoke_width=3,hub=6,thickness=3,bevel=.45); d.update(v)
    return sh(name,"watch_wheel",d,(x,y,z),m,v.get("rot",0)) if "rot" not in v else sh(name,"watch_wheel",{k:q for k,q in d.items() if k!="rot"},(x,y,z),m,v["rot"])
top=34
def build():
    B=(-58,-66)
    bridge_m=striped(RHOD)
    # three-quarter bridge: along the rim, then back around the balance and the open gear train
    pts=[polar(0,0,141,a)+(-1,) for a in range(28,190,18)]
    pts[0]=pts[0][:2]+(4,); pts[-1]=pts[-1][:2]+(4,)
    pts+=[(-96,-14,6),(-60,-4,-1),(-30,-14,-1),(-8,-32,8),(18,-14,-1),(34,8,-1),(62,20,-1),(96,34,6)]
    R=(40,78); C=(-29,86)
    sc=[(-104,62),(-14,125),(104,66),(-112,20),(12,2)]
    jw=[(-14,-10),(78,42)]
    bridge=[outline("Bridge plate",pts,14,top-14,bridge_m)]
    bridge+=[cut("Screw seat",x,y,top-7,8.2,polished(RHOD)) for x,y in sc]
    bridge+=[cut("Jewel seat",x,y,top-3.2,8.4,polished(RHOD)) for x,y in jw]
    bridge+=[cut("Ratchet recess",*R,top-2,44,polished(RHOD),.8),cut("Crown recess",*C,top-2,28.5,polished(RHOD),.8)]
    # finger bridge over the fourth wheel
    f=[(141*cos(radians(a)),141*sin(radians(a)),4) for a in (-4,-14,-24)]+[(98,-62,20),(70,-74,-1),(56,-64,-1),(60,-49,-1),(74,-46,-1),(100,-30,20)]
    finger=[outline("Finger bridge",f,14,top-14,striped(RHOD,15,.5)),cut("Screw seat",118,-34,top-7,8.2,polished(RHOD)),cut("Jewel seat",67,-60,top-3.2,8.4,polished(RHOD))]
    g=[polar(0,0,141,a)+(4,) for a in (-52,-62,-73)]+[(28,-104,18),(18,-86,-1),(8,-82,-1),(2,-92,-1),(10,-103,-1),(40,-124,18)]
    g=[polar(0,0,141,a)+(4,) for a in (-73,-62,-52)][::-1]
    g+=[(34,-118,16),(16,-101,-1),(7,-93,-1),(12,-80,-1),(26,-82,-1),(56,-96,16)]
    esc=[outline("Escape bridge",g,14,top-16,striped(RHOD,15,-.6)),cut("Screw seat",58,-114,top-9,7.2,polished(RHOD)),cut("Jewel seat",18,-90,top-5.2,7.0,polished(RHOD))]
    # balance cock
    c=[polar(0,0,141,a)+(4,) for a in (196,206,216,224)]+[(-86,-86,24),(-62,-79,-1),(-46,-72,-1),(-46,-60,-1),(-58,-53,-1),(-74,-55,-1),(-100,-44,24)]
    cock=[outline("Balance cock",c,40,14,striped(RHOD,15,.75)),cut("Screw seat",-107,-61,47,8.2,polished(RHOD)),cut("Jewel seat",*B,50.4,8.6,polished(RHOD))]
    foot=sh("Cock foot","cylinder",dict(radius=17,height=42),(-107,-61,0),polished(RHOD,.2))
    plate_m=[L(met([.52,.51,.50],.12)),L(met([.52,.51,.50],.22),mask=UP,bump=("perlage",dict(spot=11,grain=.5)),strength=.10)]
    objs=[
     group("Main plate",[sh("Plate","chamfer_cyl",dict(radius=150,height=24,fillet=2),(0,0,-24),plate_m),
        cut("Balance well",*B,-9,54,plate_m,1.5)]),
     group("Three-quarter bridge",bridge),group("Third bridge",finger),group("Escape bridge",esc),group("Balance cock",cock),foot,
     wheel("Ratchet wheel",*R,top-1.5,42,64,burst(STEEL,swirl=.9),spokes=0,thickness=6,tooth_depth=4,bevel=.9),
     wheel("Crown wheel",*C,top-1.5,27.5,42,burst(STEEL,circles=1),spokes=0,thickness=6,tooth_depth=4,bevel=.9,rot=4),
     screw(*R,top+4.5,12,25),screw(*C,top+4.5,9,-40),
     wheel("Centre wheel",14,-34,3,48,84,brass_wheel,rot=10,rim=5.5,spoke_width=3.6),
     wheel("Fourth wheel",67,-60,8,38,72,brass_wheel,rot=30),
     wheel("Third wheel",100,2,3.5,33,60,brass_wheel,rot=5),
     sh("Fourth pinion","spur_gear",dict(teeth=12,gear_module=1.4,thickness=12,bore_diameter=0),(67,-60,1),polished(STEEL)),
     sh("Centre pinion","spur_gear",dict(teeth=12,gear_module=1.1,thickness=9,bore_diameter=0),(14,-34,3),polished(STEEL)),
     sh("Centre arbor","chamfer_cyl",dict(radius=3.6,height=17,fillet=1),(14,-34,3),polished(STEEL)),
     sh("Third arbor","chamfer_cyl",dict(radius=3.2,height=12,fillet=1),(100,2,3),polished(STEEL)),
     wheel("Escape wheel",18,-90,9,21,18,polished(STEEL,.08),tooth_depth=6,lean=.55,spokes=4,rim=2.2,spoke_width=1.8,hub=4,thickness=2,rot=8),
     sh("Balance wheel","balance_wheel",dict(radius=46,rim=4.4,thickness=5.5),(*B,22),[L(met(GOLD,.09)),L(met(GOLD,.14),mask=part(2))],20),
     sh("Hairspring","hairspring",dict(radius=27,inner_radius=5,turns=11,strip=.45,height=2.6),(*B,31),[L(("basic",dict(color=[.05,.11,.45],roughness=.18,metallic=1)))]),
     sh("Balance staff","cylinder",dict(radius=3,height=52),(*B,-2),polished(STEEL)),
     sh("Winding stem","cylinder",dict(radius=5,height=40),(0,0,0),polished(STEEL)),
     jewel(*B,50.4,6.2,2.4),
     *[jewel(x,y,top-3.2) for x,y in jw],jewel(67,-60,top-3.2),jewel(18,-90,top-5.2,5,2),
     *[screw(x,y,top-7,7,r) for (x,y),r in zip(sc,(20,75,-35,50,110))],screw(118,-34,top-7,7,15),screw(58,-114,top-9,6.2,-20),screw(-107,-61,47,7,62)]
    objs=[x for x in objs if x["name"]!="Winding stem"]
    return objs
import os
K=float(os.environ.get("K","1.9"))
if __name__=="__main__":
    n[0]=0
    objs=build()
    objs+=[sh("Table","box",dict(box_length=3000,width=3000,height=10),(0,0,-34),[L(("basic",dict(color=[.012,.013,.016],roughness=.3)))]),
     panel("Key soft box",(190,470,330),(0,0,20),520,250,[1,.95,.88],K),
     panel("Cool strip",(520,160,260),(0,0,20),160,520,[.55,.74,1],3.2),
     panel("Overhead",(80,120,700),(0,0,0),300,140,[1,1,1],3),
     panel("Front fill",(-160,-700,420),(0,0,0),700,160,[1,.80,.58],.7)]
    save("D:/worktrees/isoform-nautilus/examples/watch_movement.isoform",objs,((-165,-285,190),(-14,-40,26),34,3,345),dict(exposure=.52,vignette=.15))
