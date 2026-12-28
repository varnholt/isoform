import numpy as np
from math import *
def R(ax,d):
    a=radians(d);c,s=cos(a),sin(a)
    return np.array({"x":[[1,0,0],[0,c,-s],[0,s,c]],"z":[[c,-s,0],[s,c,0],[0,0,1]]}[ax])
M=R("z",-14)@R("x",62); c,s=cos(radians(62)),sin(radians(62)); T=np.array([0,0,c*114+hypot(274*s,247*c)]); W=lambda p:M@np.array(p)+T
P=[W((200*cos(a),200*sin(a),z)) for a in np.linspace(0,2*pi,72) for z in (0,88)]+[W((233,y,32)) for y in(-31,31)]
P+=[W((x,274*sin(a),121-235+247*cos(a))) for a in np.linspace(pi*.3,pi*1.7,72) for x in(-50,50)]+[W((x,y,30)) for x in(-79,79) for y in(-258,258)]
def box(eye,tgt,ang):
    f=np.array(tgt)-eye; f/=np.linalg.norm(f); r=np.cross(f,[0,0,1]); r/=np.linalg.norm(r); u=np.cross(r,f); k=tan(radians(ang/2)); q=[]
    for p in P:
        d=p-eye; z=d@f; q.append((d@r/z/k,d@u/z/k*16/9))
    q=np.array(q); return q.min(0),q.max(0)
eye=np.array([230.,-1330.,640.]); tgt=[0.,-10.,300.]; ang=35.
for _ in range(40):  # centre the watch, then fit its height to 88% of the picture
    lo,hi=box(eye,tgt,ang); mid=(lo+hi)/2; dist=np.linalg.norm(eye-tgt); k=tan(radians(ang/2))
    tgt[0]+=mid[0]*k*dist*.8; tgt[2]+=mid[1]*k*dist*9/16*.8
    ang=degrees(2*atan(k*(hi[1]-lo[1])/2/.92))
print("target",[round(t,1) for t in tgt],"angle",round(ang,2),"box",box(eye,tgt,ang),"focus",np.linalg.norm(eye-W((0,0,67))).round())
