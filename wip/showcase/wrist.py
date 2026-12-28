from watch import *
OUT="D:/worktrees/isoform-nautilus/examples/wristwatch.isoform"
def g(name,ch,pos=(0,0,0),rot=(0,0,0)):
    r=group(name,ch); r["transform"]=dict(position=list(pos),rotation_degrees=list(rot)); return r
def txt(s,size,y,m): 
    return sh(s.title(),"text",dict(text=s,size=size),(0,y,67.0),m,mods=[dict(type="extrude",values=dict(height=.9))])
def build3():
    n[0]=0
    S=[.60,.60,.61]
    case=[L(met(S,.24),bump=("sunburst",dict(grain=.55,circles=1)),strength=.05),L(met(S,.045),mask=part(2))]
    BL=[.010,.045,.17]
    dial=[L(("basic",dict(color=BL,roughness=.27,metallic=.85)),bump=("sunburst",dict(grain=.5)),strength=.05),
          L(met([.78,.78,.79],.05),mask=part(2)),L(("basic",dict(color=[.82,.83,.85],roughness=.5)),mask=part(3)),
          L(("basic",dict(color=[.008,.034,.13],roughness=.24,metallic=.85)),mask=part(4))]
    hand=polished([.80,.80,.81],.05)
    leather=[L(("basic",dict(color=[.26,.085,.028],roughness=.46)),bump=("noise_relief",dict(scale=5.5,detail=4)),strength=1.1,shade=.25),L(("basic",dict(color=[.72,.60,.44],roughness=.8)),mask=part(2))]
    z=62; ang=lambda t:-t
    parts=[sh("Case","watch_case",{},(0,0,0),case),sh("Dial","watch_dial",{},(0,0,z),dial),
      sh("Hour hand","watch_hand",dict(hand_length=88,tail=24,width=17,height=4,hub=9),(0,0,z+12),hand,ang(304)),
      sh("Minute hand","watch_hand",dict(hand_length=138,tail=30,width=13,height=3.6,hub=7.5),(0,0,z+17),hand,ang(50)),
      sh("Seconds hand","watch_hand",dict(hand_length=35,tail=11,width=2.6,height=1.2,hub=3.4),(0,-78,z+6),hand,ang(205)),
      sh("Centre cap","chamfer_cyl",dict(radius=4,height=4,fillet=1),(0,0,z+20),hand),
      dict(sh("Crown","watch_wheel",dict(radius=31,teeth=34,tooth_depth=3.4,rim=4,spokes=0,hub=5,thickness=30,bevel=4),(203,0,32),polished(S,.06)),transform=dict(position=[203,0,32],rotation_degrees=[0,90,0])),
      sh("Strap","watch_strap",{},(0,0,121),leather)]
    parts+=TEXT
    return parts
TEXT=[]
if __name__=="__main__":
    tilt=62
    # lowest point of the tilted loop: centre (0, 121-235), half axes 262+12 and 235+12
    c=cos(radians(tilt)); s=sin(radians(tilt)); lift=c*114+hypot(274*s,247*c)
    w=g("Wristwatch",build3(),(0,0,lift),(tilt,0,-14))
    table=sh("Table","box",dict(box_length=5000,width=5000,height=10),(0,0,-10),[L(("basic",dict(color=[.018,.017,.017],roughness=.30)))])
    lights=[panel("Key soft box",(-660,-430,1080),(0,0,300),700,520,[1,.96,.90],5),
      panel("Front fill",(560,-1450,260),(0,0,260),1000,620,[1,.95,.90],1.5),
      panel("Low left fill",(-1000,-700,200),(0,0,220),500,420,[.80,.88,1],2),
      panel("Cool side",(900,-150,520),(0,0,220),240,640,[.62,.78,1],4),
      panel("Back light",(100,700,1250),(0,0,150),900,300,[1,.93,.84],4),
      sh("Backdrop","box",dict(box_length=10,width=9000,height=5000),(0,1900,0),[L(("basic",dict(color=[.13,.12,.11],roughness=.9)))]),
      pl("Backdrop glow",(-150,1450,420),[1,.80,.58],3.4,2200,25)]
    save(OUT,[w,table]+lights,((230,-1330,640),(4.8,-10,303.6),41.6,12,1327),dict(exposure=1.25,vignette=.2))
