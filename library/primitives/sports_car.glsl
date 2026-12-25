// @node sports_car
// @name Sports Car
// @category Showcase
// @order 1100
// @param part float count 0 choices="Paint|Black trim|Windows|Rims|Metal|Tyres|Rear lights|Headlights|Lamp glass|Calipers|Interior|Seats|Number plate" label="Part"
// @param spin float angle 0 label="Wheel turn"
// A sports car at real size (4.8 m long), standing on the XY plane with its nose towards -Y. Every part is a shape of its
// own, so each can have its own material: put one Sports Car per part at the same place. They share one calculation
// per point, so thirteen parts cost about as much as one.
const float CAR_ROOF[13]=float[](.88,.975,1.075,1.19,1.28,1.32,1.325,1.265,1.12,.93,.76,.6,.4);
const float CAR_DECK[13]=float[](.965,.985,.95,.90,.88,.88,.88,.88,.89,.875,.79,.67,.50);
const float CAR_SHOULDER[13]=float[](.66,.875,.985,1.01,.955,.90,.88,.875,.90,.955,.92,.785,.57);
const int CAR_PARTS=13;
float carPart[13];
vec4 carKey=vec4(1e9);

float carMax(float a,float b,float k){float h=max(k-abs(a-b),0.)/k;return max(a,b)+h*h*k*.25;}
float carBox(vec3 p,vec3 b){p=abs(p)-b;return length(max(p,0.))+min(max(p.x,max(p.y,p.z)),0.);}
float carCurve(vec4 h,float f){return h.y+.5*f*(h.z-h.x+f*(2.*h.x-5.*h.y+4.*h.z-h.w+f*(3.*(h.y-h.z)+h.w-h.x)));}
float carDiamond(vec2 p,vec2 r){p=pow(abs(p)/r,vec2(1.2));return p.x+p.y-1.;}
float carTailLight(vec2 p){return min(carDiamond(p-vec2(.755,.825),vec2(.200,.060)),carDiamond(p-vec2(.40,.83),vec2(.16,.050)));}
float carGap(float d){return smoothstep(.009,.002,abs(d));}
int carGroup(int m)
{
   if (m == 3) return 1;
   if (m == 4) return 1;
   if (m == 19) return 2;
   if (m == 5) return 3;
   if (m == 10) return 4;
   if (m == 21) return 4;
   if (m == 15) return 5;
   if (m == 7) return 6;
   if (m == 14) return 6;
   if (m == 8) return 7;
   if (m == 13) return 8;
   if (m == 16) return 9;
   if (m == 17) return 10;
   if (m == 20) return 10;
   if (m == 18) return 11;
   if (m == 12) return 12;
   return 0;
}
void carAdd(float d,int m){int k=carGroup(m);carPart[k]=min(carPart[k],d);}
// The body changes its part along the surface. The other parts lie deeper there, below every groove.
void carBody(float d,int m){for(int k=0;k<CAR_PARTS;k++)if(k!=3&&k!=5&&k!=9&&k!=11&&k!=12)carPart[k]=min(carPart[k],d+(k==carGroup(m)?0.:.06));}

void carEvaluate(vec3 p, float turn)
{
   for(int k=0;k<CAR_PARTS;k++)carPart[k]=1e3;           // origin on the road under the middle, +z is forward
  float sx=p.x,gl=1.;p.x=abs(p.x);
  float z=p.z,x=p.x,y=p.y,d=1e9,e,g,f=clamp((z+2.4)/.4,.5,11.5);
  int I=int(clamp(f,1.,10.)),m=2;f-=float(I);
  float roof=carCurve(vec4(CAR_ROOF[I-1],CAR_ROOF[I],CAR_ROOF[I+1],CAR_ROOF[I+2]),f),arch=exp(-pow(abs(z)-1.37,2.)*6.),door=1.-arch,
    top=mix(carCurve(vec4(CAR_DECK[I-1],CAR_DECK[I],CAR_DECK[I+1],CAR_DECK[I+2]),f),carCurve(vec4(CAR_SHOULDER[I-1],CAR_SHOULDER[I],CAR_SHOULDER[I+1],CAR_SHOULDER[I+2]),f),smoothstep(.36,.76,x)),
    slash=y-.485+.43*(z+.88),                                             // the diagonal intake before the rear wheel
    up=max(y-.62,0.),
    wid=.945+.05*arch-(.80+.55*smoothstep(-1.4,-2.1,z))*up*up-.07*max(z-1.5,0.)-.14*pow(max(-1.45-z,0.),2.)
       -.040*exp(-pow((y-.43)/.13,2.))*door*smoothstep(-1.7,-.9,z)
       -.030*smoothstep(.02,-.02,slash)*smoothstep(.3,-.6,z)*smoothstep(-1.35,-1.1,z)
       -.35*max(.27-y,0.),
    tail=-z-2.35+.20*x*x+.22*x*x*x*x+.055*exp(-pow((y-.67)/.10,2.))+.40*max(.34-y,0.)-.25*max(y-.88,0.),
    nose=z-2.37+.42*x*x+.45*max(y-.50,0.)+.35*max(.46-y,0.);
  e=carMax(carMax(y-top,x-wid,.15),carMax(max(tail,nose),.17-y,.05),mix(.05,.15,smoothstep(-1.5,1.,z)));

  // cabin: leaning sides, narrowing towards the tail; it stops inside the body
  float over=y-roof+.10*x*x,
    side=(x-.80+.055*z*z*step(z,0.)+.11*max(z-.2,0.)+.60*(y-.88))*.86,
    skin=max(carMax(over,side,.12),abs(z)-2.),c=max(skin,.75-y);
  {
    m=3;
    // glass sits a little deeper than the black roof frame around it
    float belt=carCurve(vec4(CAR_SHOULDER[I-1],CAR_SHOULDER[I],CAR_SHOULDER[I+1],CAR_SHOULDER[I+2]),f)+.022;
    g=max(max(belt-y,y-roof+.095),max(z-1.02,-1.40-z));
    g=max(g,.017-abs(z+.50));                                            // side windows with the pillar between them
    if(side<over+.01)g=z>0.?max(side+.075,.28-z):max(side+.115,max(z+.72,-1.60-z));
    c+=.007*smoothstep(.0,-.010,g);
    gl=g+.003;if(gl<0.)m=19;
    if(z<-1.63&&side<-.13)gl=1.,c+=.012*smoothstep(-.3,.3,sin(z*75.)),m=4;     // slats below the rear window
  }
  float b=e;
  if(c>=e)m=2;

  // details that follow the surface
  if(m==2){
    if(z<-1.75){
      g=max(carTailLight(p.xy),(z+1.90)*4.);
      if(g<0.)m=g>-.09?4:7,b+=.007*smoothstep(0.,-.12,g);
      g=y-.565+.022*smoothstep(.30,.42,x)+5.5*pow(max(x-.72,0.),2.);     // black bumper with its curved upper edge
      if(g<0.)m=4,b+=.018*smoothstep(0.,-.02,g);
      else b+=.007*carGap(x-.57-.22*(y-.60))*step(y,.93);                    // boot lid
      if(abs(y-.492-.05*(x-.6))<.013&&abs(x-.60)<.16-1.5*abs(y-.492)||abs(y-.37)<.013&&x<.11)m=14;
    }
    if(z>1.){
      vec2 h=vec2(x-.735,z-1.90);h=vec2(dot(h,vec2(.46,-.888)),dot(h,vec2(.888,.46)));
      h.y+=.35*h.x*h.x;
      float t=clamp((h.x+.33)/.70,0.,1.);                                // 0 at the blunt front end, 1 at the tip
      g=abs(h.y)-.098*smoothstep(-.03,.10,t)*pow(1.-t,.65);
      if(t<=0.||t>=1.)g=.1;
      if(g<0.&&y>.5){m=g>-.007?4:13;b+=.010*smoothstep(0.,-.02,g);
        if(g<-.012&&g>-.024&&(h.y>0.||t<.12)&&t<.80)m=8;                 // light strip along the lower edge
        else if(length(vec2(mod(h.x+.02,.09)-.045,h.y+.012))<.017&&abs(h.x+.02)<.18)m=10;}
      else{
        b+=.006*max(carGap(z-2.10+.62*x*x)*step(x,.50),carGap(x-.50-.10*(1.95-z))*step(z,1.95)*step(1.12,z)*step(.6,y)); // bonnet
        g=max(x-.27,abs(z-1.50-.35*x*x)-.045);if(g<0.)m=4,b+=.03*smoothstep(0.,-.018,g);                   // bonnet outlet
        g=y-.415+2.0*pow(max(x-.60,0.),1.7);            // black lower front
        if(z>1.85&&g<0.)m=4,b+=.045*smoothstep(0.,-.03,g);
      }
    }
    if(x>.7&&m==2){
      if(abs(z)<1.05&&y<.245)m=4;                                        // sill
      g=max(abs(slash-.004)-.040*smoothstep(-.52,-.85,z),abs(z+.85)-.33);if(g<0.)m=4,b+=.05*smoothstep(0.,-.025,g);
      // door seams, bulging to the front and to the back as on the real car
      float u=y-.66;
      g=min(abs(z-.855+(u>0.?1.8:.25)*u*u),abs(z+.63-(u>0.?3.0:.85)*u*u));
      if(y>.24){b+=.010*carGap(g);if(g<.0030)m=4;}
      // flush door handle: only its outline and a shallow dip
      g=length(max(abs(vec2(z+.40,y-.665+.10*(z+.40)))-vec2(.085,.004),0.))-.014;
      b+=.007*carGap(g)+.003*smoothstep(0.,-.01,g);if(abs(g)<.0018)m=4;
      // blade from the wheel arch into the door, thick at the wheel, with a rounded tip
      float t=clamp((1.05-z)/.60,0.,1.),h=.031-.017*t*t;
      g=length(vec2(max(.46-z,0.),y-.662+h-.012*t))-h;
      if(g<0.&&z<1.10)m=4;
      b-=.012*smoothstep(.004,-.006,g)*step(z,1.10);
    }
  }
  // wheel arches and the hollow of the diffuser
  vec3 w=vec3(x-.86,y-.36,abs(z)-1.39);
  float r=length(w.yz);
  b=carMax(b,min(.392-r,x-.5),.012);
  if(r<.402&&x>.5)m=4;
  b=carMax(b,-carBox(p-vec3(0,.235,-2.3),vec3(.80,.075,.25)),.03);
  b=carMax(b,-carBox(p-vec3(0,.485,-2.34),vec3(.29,.075,.05)),.03);
  {
    // roof shell with open windows, a tub cut out of the body, and what sits in it
    g=max(max(abs(skin+.014)-.014,.86-y),-gl);
    e=max(max(x-.70,.30-y),abs(z+.18)-1.12);
    int inner=-e>b?17:2;b=max(b,-e);
    if(g<b)b=g,inner=3;
    carBody(b*.65,inner==2?m:inner);
    carAdd(max(max(abs(skin+.005)-.003,gl),.78-y),19);
    vec3 v=vec3(x-.37,y,z);
    float back=z+.40+.32*(y-.6);                                         // the seats lean back
    g=carMax(carMax(abs(back)-.055-.05*smoothstep(.10,.24,abs(v.x)),abs(v.x)-.25+.35*max(y-.85,0.),.08),y-1.13,.08);
    g=min(max(g,.40-y),carBox(vec3(v.x,y-.47,z+.12),vec3(.22,.05,.26))-.04);
    carAdd(g*.8,abs(v.x)<.12?18:17);
    carAdd(carMax(carBox(vec3(x,y-.74,z-.86),vec3(.70,.13,.26))-.03,.35-y,.05),17); // dashboard
    carAdd(carBox(vec3(x,y-.52,z-.1),vec3(.10,.10,.7))-.02,17);                  // centre console
    carAdd(carBox(vec3(sx,y-.90,z-.60+.2*(y-.9)),vec3(.15,.085,.008)),20);       // screen
    v=vec3(sx+.37,y-.80,z-.40);v.yz=vec2(v.y*.93+v.z*.36,v.z*.93-v.y*.36);
    g=length(vec2(length(v.xy)-.165,v.z))-.016;
    carAdd(min(g,max(max(abs(v.y)-.022,abs(v.x)-.16),abs(v.z)-.012)),4);     // steering wheel
  }
  // diffuser fins, plates, front lip with its fins, sills
  carAdd(carBox(vec3(abs(x-.41)-.19,y-.25,z+2.20-.34*x*x),vec3(.007,.09,.13)),4);
  carAdd(carBox(p-vec3(0,.485,-2.300),vec3(.25,.053,.010)),12);
  carAdd(carBox(p-vec3(0,.165,2.14-.40*x*x),vec3(.90,.010,.24))*.75,4);
  carAdd(carBox(vec3(abs(x-.48)-.13-.6*(y-.27),y-.27,z-2.13+.28*x),vec3(.008,.13,.13))*.8,4);
  carAdd(carBox(p-vec3(0,.165,0),vec3(.955,.010,1.0)),4);
  // mirrors
  vec3 q=p-vec3(1.04,.985,.52);
  e=(length(q*vec3(1,1.9,1.35-.5*q.x))-.125)*.5;
  carAdd(max(e,q.z*-.5-.04),q.y>-.018?2:4);
  carAdd(carBox(p-vec3(.92,.915+.1*(x-.9),.53),vec3(.09,.010,.028)),4);
  // racing parts: rear wing with end plates on struts
  q=p-vec3(0,1.205,-2.20);
  e=carBox(q+vec3(0,.03*x*x-.12*q.z-.5*q.z*q.z,0),vec3(1.0,.006,.14))-.006;
  e=min(e,max(carBox(q-vec3(1.02,-.015,-.01),vec3(.004,.062,.135)),dot(q.yz,vec2(-.80,.60))-.075)-.004);
  e=min(e,carBox(q-vec3(.39,-.10,.10-.7*q.y-1.5*q.y*q.y),vec3(.007,.11,.030))-.003);
  carAdd(e*.75,4);
// three blades follow the bumper's surface and sweep up towards the wheel
  e=y-.345-1.0*pow(max(2.17-z,0.),2.);
  e=abs(e-.066*clamp(round(e/.066),0.,2.))-.005;
  carAdd(max(max(max(e,b-.030),-b-.02),max(abs(z-1.975)-.175,.70-x))*.6,4);
  // wheels: tyre with grooves, dished rim with five pairs of ridged spokes, drilled disc, caliper towards the middle of the car
  float th=atan(w.z,w.y),tread=smoothstep(.350,.356,r);
  e=carMax(r-.36,abs(w.x)-.132+.35*max(r-.315,0.),.035);
  e+=tread*(.006*smoothstep(.006,.002,abs(abs(abs(w.x)-.045)-.022))+.0025*smoothstep(.35,.7,sin(th*64.+w.x*30.)));
  e+=.003*smoothstep(.003,.001,abs(r-.322));
  carAdd(max(e,-max(r-.306,-.09-w.x))*.8,15);
  float a=mod(th+turn,1.2566)-.6283,                                     // turns slower than it should, so the spokes stay readable
    face=.030+.060*smoothstep(.04,.30,r);                                 // the rim sinks in towards the hub
  vec2 k=r*vec2(cos(a),abs(sin(a))),t0=vec2(.045,.030),t1=vec2(.300,.0975)-t0;
  g=length(k-t0-t1*clamp(dot(k-t0,t1)/dot(t1,t1),0.,1.));                 // distance to the middle line of a spoke
  float wide=.0135+.010*smoothstep(.16,.05,r)+.006*smoothstep(.26,.30,r);
  e=max(max(g-wide,w.x-face+.9*max(g-.0045,0.)),face-.045-w.x);
  e=min(e,max(max(r-.066,w.x-.032),-.03-w.x));                            // hub
  e=max(e,-max(length(k-vec2(.058,0))-.0125,.004-w.x));                   // pockets for the wheel bolts
  e=max(e,r-.303);
  e=min(e,max(abs(r-.3035)-.0035,abs(w.x-.0)-.092));                      // barrel
  e=min(e,length(vec2(r-.303,w.x-.094))-.0065);                           // outer edge
  carAdd(e*.7,5);
  carAdd(max(length(k-vec2(.058,0))-.008,abs(w.x-.010)-.010),10);            // bolts
  carAdd(max(r-.027,abs(w.x-.026)-.011),10);                                 // centre cap
  float dr=mod(th+turn+r*9.,.3142)-.1571;
  e=max(r-.222,abs(w.x+.035)-.014);
  e=max(e,.0045-length(vec2(r*dr,mod(r,.036)-.018)));
  carAdd(max(e,.085-r),21);
  carAdd(max(r-.09,abs(w.x+.035)-.024),4);
  e=max(max(abs(r-.208)-.046,abs(w.x+.030)-.038),max(abs(w.y-.01)-.125,w.z));
  carAdd((e+.006*smoothstep(.006,.0,abs(abs(w.y-.01)-.045)))*.8-.003,16);
}

float sdf(vec3 p)
{
   // metres, Y up and the nose towards +Z, as the car is built
   vec3 q=vec3(-p.x,p.z,-p.y)*.001;
   float box=carBox(q-vec3(0,.66,0),vec3(1.12,.70,2.5));
   if(box>.4)return box*1000.;
   if(carKey!=vec4(q,spin)){carKey=vec4(q,spin);carEvaluate(q,spin);}
   return carPart[int(part+.5)]*1000.;
}
