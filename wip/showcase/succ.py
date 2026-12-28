from watch import *
import random
def build2():
    n[0]=0
    leafm=[L(("succulent_leaf",{}))]
    soil=[L(("basic",dict(color=[.035,.026,.02],roughness=.9)))]
    a=sh("Echeveria","succulent",dict(leaves=54),(0,0,0),leafm)
    b=sh("Small one","succulent",dict(radius=34,leaves=34),(80,40,-4),[L(("succulent_leaf",dict(size=34,color=[.30,.36,.30],tip=[.55,.05,.16])))],40)
    c=sh("Left one","succulent",dict(radius=42,leaves=40),(-82,48,-8),[L(("succulent_leaf",dict(size=42,color=[.17,.36,.33],tip=[.60,.12,.10])))],90)
    return [a,b,c,sh("Soil","box",dict(box_length=2500,width=2500,height=10),(0,0,-16),soil,mods=[dict(type="surface_noise",values=dict(kind=1,scale=9,strength=3,octaves=5,roughness=.6,seed=2))]),
      panel("Window",(-230,210,260),(0,0,10),260,260,[1,.93,.82],7),
      panel("Sky",(60,-60,420),(0,0,0),300,300,[.65,.82,1],1.1),
      panel("Low sun",(260,180,90),(0,0,15),70,60,[1,.72,.42],14)]
if __name__=="__main__": save("D:/worktrees/isoform-nautilus/examples/succulent.isoform",build2(),((6,-120,172),(1,4,16),34,2.2,205),dict(exposure=1.55,vignette=.15,haze_color=[0,0,0],haze_per_meter=.05))
