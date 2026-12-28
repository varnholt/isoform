import json,sys
def mat(*l):
    r=[]
    for x in l:
        d=dict(look=dict(type=x[0],values=x[1]),space="follow_modifiers")
        if len(x)>2: d["mask"]=dict(type="part",values=dict(number=x[2]))
        r.append(d)
    return r
n=[0]
def o(name,t,v,pos=(0,0,0),rot=(0,0,0),m=(),mods=()):
    n[0]+=1
    return dict(id=n[0],name=name,operation=dict(type="union"),shape=dict(type=t,values=v),transform=dict(position=list(pos),rotation_degrees=list(rot)),modifiers=list(mods),material=list(m))
shell=mat(("mother_of_pearl",{}),("nautilus_flames",{},2),("basic",dict(color=[.85,.78,.68],roughness=.45),3))
glowing=mat(("thin_shell",dict(color=[.96,.74,.52],glow=.55)),("nautilus_flames",{},2),("basic",dict(color=[.85,.78,.68],roughness=.45),3))
def lamp(name,pos,rot,w,l,col,s): return o(name,"box",dict(box_length=w,width=l,height=1),pos,rot,mat(("glow",dict(color=col,strength=s))))
def save(path,objs,cam=None,look=None):
    d=dict(format="isoform-scene",version=1,next_id=n[0]+1,objects=objs)
    if cam:
        e,t,a,l,f=cam
        d["animation"]=dict(duration=1.0,loop=False,tracks=[],camera=[dict(time=0.0,eye=e,target=t,angle=a,roll=0.0,lens_radius=l,focus=f)])
        if look: d["picture"]=look
    json.dump(d,open(path,"w"),indent=1)
