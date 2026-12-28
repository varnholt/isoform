from naut import *
from math import *
D="D:/media/isoform_nautilus/"; OUT="D:/worktrees/isoform-nautilus/examples/"
def pl(name,pos,col,i,rng=900,soft=3):
    n[0]+=1
    return dict(id=n[0],kind="light",name=name,transform=dict(position=list(pos)),light=dict(type="point",color=col,intensity=i,range=rng,softness=soft,cast_shadows=True))
def panel(name,pos,target,w,h,col,s):
    d=[pos[i]-target[i] for i in range(3)]; L=sqrt(sum(x*x for x in d)); d=[x/L for x in d]
    # +Z of the panel points away from the target; rotation order X then Y then Z
    ry=degrees(acos(max(-1,min(1,d[2])))); rz=degrees(atan2(d[1],d[0]))
    return o(name,"light_panel",dict(width=w,depth=h),pos,(0,ry,rz),mat(("glow",dict(color=col,strength=s))))
if __name__=="__main__":
    import os
    V,K={"A":(dict(glow=.62,shimmer=.5,color=[.95,.79,.65],roughness=.2,gloss=.35,scale=30),.12),
         "B":(dict(glow=.52,shimmer=.65,color=[.95,.81,.69],roughness=.16,gloss=.45,scale=28),.16)}[os.environ.get("VARIANT","A")]
    waves=dict(type="nacre_waves",values=dict(scale=13))
    def bumped(m,k):
        m[0]["bump"]=dict(type="nacre_waves",values=dict(scale=13),strength=k,shade=0); return m
    halfm=bumped(mat(("mother_of_pearl",V),("nautilus_flames",dict(glow=.4),2),("basic",dict(color=[.95,.88,.78],roughness=.3),3)),K)
    whole=bumped(mat(("mother_of_pearl",dict(shimmer=.7)),("nautilus_flames",{},2),("mother_of_pearl",{},3)),.4)
    floor=o("Floor","box",dict(box_length=3000,width=3000,height=5),(0,0,-5),m=mat(("basic",dict(color=[.010,.011,.014],roughness=.13))))
    c=(-10,0,75)
    save(os.environ.get("TO",OUT+"nautilus.isoform"),[
     o("Halved shell","nautilus",{},(0,0,72.5),(90,-6,0),halfm),
     o("Whole shell","nautilus",dict(size=78,halved=0),(-138,95,56.6),(90,-6,150),whole),
     floor,
     pl("Glow behind",(35,150,70),[1,.64,.34],float(__import__("os").environ.get("G","3.0")),700,8),
     pl("Glow behind the coil",(-40,95,105),[1,.58,.28],float(__import__("os").environ.get("G","3.0"))*.6,500,6),
     o("Backdrop","box",dict(box_length=10,width=5000,height=2500),(0,900,0),m=mat(("basic",dict(color=[.10,.16,.24],roughness=.9)))),
     pl("Backdrop glow",(120,620,190),[.35,.6,1],1.1,1100,20),
     panel("Overhead strip",(-40,-170,430),(-30,0,60),360,120,[1,.95,.88],7),
     panel("Cool side panel",(-430,-20,230),c,200,300,[.50,.70,1],8),
     panel("Front wall",(-120,-1000,420),(0,0,60),1500,900,[1,.95,.90],.75),
     panel("Rose panel",(-760,-520,260),(0,0,70),700,700,[1,.62,.72],1.1),
     panel("Aqua panel",(720,-560,330),(0,0,70),500,700,[.50,.92,1],1.2),
     panel("Rim panel",(420,190,260),(0,60,60),120,260,[1,.85,.7],7),
    ],((-66,-500,85),(-39,0,60),35.2,4,480),dict(haze_color=[0,0,0],haze_per_meter=.05))
