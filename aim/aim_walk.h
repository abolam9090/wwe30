#pragma once
// Standalone aim walk. Generate motion from stride, cadence and support phase.
#include "model_motion_smoothing.h"
#include <fstream>
#include <algorithm>
#include <array>
#include <vector>
#include <cmath>
#include <cstring>
#include <cstdint>
namespace aimwalk {
using M=re3model::Matrix3x4;
using re3model::Multiply;
using Bytes=std::vector<uint8_t>;
constexpr float rad=3.14159265358979323846f/2048.f;
enum Family { Sidearm, LongGun, Launcher, None };
inline Family family(int id){
 switch(id){
 case 2:case 3:case 5:case 13:case 16:case 17:case 18:case 0x53:case 0x54:return Sidearm;
 case 4:case 14:case 15:case 19:return LongGun;
 case 6:case 7:case 8:case 9:case 10:case 11:case 12:case 20:return Launcher;
 default:return None;
 }
}
inline bool playerModel(int m){return m==0||m==1||m==8;}
template<class T> T read(const uint8_t* p){T v;std::memcpy(&v,p,sizeof(T));return v;}
inline M axis(int i,float a){
 M m;int x=(i+1)%3,y=(i+2)%3;
 m.m[4*x+x]=m.m[4*y+y]=std::cos(a);
 m.m[4*y+x]=std::sin(a);m.m[4*x+y]=-m.m[4*y+x];return m;
}
struct Sample {M local[7];float side=0, rise=0;};
struct FreeArm {M local[3];};
struct Clip {unsigned count=0;float step=0;Sample samples[40];};
struct Library {
 Clip clip[3][2];
 FreeArm neutral{},arm[2][40]{};
 // A procedural two-link gait. +X travels forward, +Y points down.
 // Each contact travels backwards at world speed. The swing spline joins
 // both contacts at the same velocity, so the foot does not stop at toe-off.
 static FreeArm relaxed(float swing){
  FreeArm a;
  a.local[0]=Multiply(axis(0,.275f),axis(2,.14f+swing));
  a.local[1]=Multiply(axis(2,-.38f-.23f*swing),axis(0,-.055f));
  a.local[2]=axis(2,.045f+.18f*swing);
  return a;
 }
 void build(float scale){
  constexpr float tau=6.28318530718f;
  neutral=relaxed(0);
  for(int kind=0;kind<3;kind++)for(int back=0;back<2;back++){
   Clip& c=clip[kind][back];
   c.count=(kind==Sidearm?34:36)+4*back;
   c.step=back?-30.f:43.f;
   const float travel=std::round(c.step*scale)*c.count;
   const float brace=kind==Launcher?1.f:kind==LongGun?.65f:0.f;
   const float support=.545f+.012f*brace;
   for(unsigned i=0;i<c.count;i++){
    auto& sample=c.samples[i];
    const float t=float(i)/c.count, phi=t*tau;
    const float shift=std::sin(phi-.12f);
    const float yaw=(back?-1.f:1.f)*(.095f-.025f*brace)*std::cos(phi);
    sample.local[0]=axis(1,yaw);
    sample.side=-(26.f+6.f*brace)*shift;
    sample.rise=11.f*std::cos(2.f*phi);
    for(int side=0;side<2;side++){
     const float sign=side?1.f:-1.f;
     float u=t+.5f*side;if(u>=1.f)u-=1.f;
     float q=(std::max)(0.f,(u-support)/(1.f-support));
     const float blend=q*q*q*(10.f+q*(-15.f+6.f*q));
     const float lift=16.f*q*q*(1.f-q)*(1.f-q);
     const float stride=travel*(support*.5f-u+blend);
     const float x=stride-sign*149.f*std::sin(yaw)+sign*brace*35.f;
     const float baseY=std::sqrt((1490.f-25.f*brace)*(1490.f-25.f*brace)-x*x*.82f);
     const float y=baseY-(back?126.f:156.f)*lift;
     constexpr float thigh=652.f,shin=872.f;
     const float cosine=(x*x+y*y-thigh*thigh-shin*shin)/(2*thigh*shin);
     const float knee=std::acos((std::max)(-.95f,(std::min)(.999f,cosine)));
     const float hip=-std::atan2(x,y)-std::atan2(shin*std::sin(knee),thigh+shin*std::cos(knee));
     const float bank=(sign*(41.f+34.f*brace)-1.45f*sample.side)/y;
     const float toe=sign*(-.079f-.03f*brace);
     const float roll=(back?-1.f:1.f)*lift*(.36f-.56f*q);
     M upper=Multiply(axis(0,bank),axis(2,hip));
     int j=1+3*side;
     sample.local[j]=Multiply(axis(1,-yaw),upper);
     sample.local[j+1]=axis(2,knee+.021f);
     M end=Multiply(axis(2,-hip-knee-.021f),axis(0,-bank));
     sample.local[j+2]=Multiply(end,Multiply(axis(1,toe),axis(2,roll)));
    }
    if(kind==Sidearm)arm[back][i]=relaxed((back?.095f:-.14f)*std::cos(phi-.32f));
   }
  }
 }
};
struct Walk{
 int model=-1,weapon=-1,direction=0;unsigned frame=0;
 float mix=0;bool walking=false;int lastX=0,lastZ=0;uint32_t room=0;
 void clear(){*this=Walk{};}
};
// Optional visual actions layered over the AimWalk pose. These actions only
// affect the rendered HD skeleton; they do not change game collision or physics.
struct ActionState {
 float crouch=0.f;
 bool jumpDown=false,jumping=false;
 uint32_t jumpStart=0;
 void reset(){*this=ActionState{};}
 void tick(bool crouchKey,bool jumpKey,uint32_t now){
  const float target=crouchKey?1.f:0.f;
  crouch+=(target-crouch)*.22f;
  if(std::abs(target-crouch)<.004f)crouch=target;
  if(jumpKey&&!jumpDown&&!jumping&&!crouchKey){
   jumping=true;jumpStart=now?now:1u;
  }
  jumpDown=jumpKey;
  if(jumping&&uint32_t(now-jumpStart)>=620u)jumping=false;
 }
 float hop(uint32_t now) const {
  if(!jumping)return 0.f;
  const float t=(std::min)(1.f,float(uint32_t(now-jumpStart))/620.f);
  return std::sin(3.14159265358979323846f*t);
 }
};
inline bool valid(const uint8_t* p){
 return playerModel(p[0x4a])&&p[4]==1&&p[5]==5&&(p[6]==1||p[6]==2)
 &&p[8]>=15&&!(p[0x47]&128)&&read<int16_t>(p+0xcc)>0&&family(p[0x46])!=None;
}
inline int intent(uint32_t keys,bool r2){
 if(!r2||!(keys&0x500))return 0;
 return (keys&5)==1?1:(keys&5)==4?-1:0;
}
inline float curve(float v){return v*v*(3-2*v);}
inline int advance(Walk& w,const Library& bank,const uint8_t* p,int dir,uint32_t room,float scale){
 if(!valid(p)){w.clear();return 0;}
 const int id=p[0x46],model=p[0x4a],x=read<int32_t>(p+0x34),z=read<int32_t>(p+0x3c);
 if(!dir){w.walking=false;w.mix=(std::max)(0.f,w.mix-0.25f);if(!w.mix)w.clear();return 0;}
 if(w.model!=model||w.weapon!=id||w.direction!=dir||room!=w.room){
  w.clear();w.model=model;w.weapon=id;w.direction=dir;w.room=room;
 }
 const Clip& c=bank.clip[family(id)][dir<0];
 if(!c.count){w.clear();return 0;}
 if(w.walking){
  const float dx=float(x)-w.lastX,dz=float(z)-w.lastZ;
  const float dist=dx*dx+dz*dz;
  if(dist>400*400){w.clear();return 0;}
  if(dist>=16)w.frame=(w.frame+1)%c.count;
 }
 w.lastX=x;w.lastZ=z;w.walking=true;w.mix=(std::min)(1.f,w.mix+0.25f);
 return int(std::lround(c.step*scale*(0.55f+0.45f*curve(w.mix))));
}
inline bool pose(std::vector<M>& bones,const Walk& w,const Library& lib,int yaw){
 if(!w.mix||bones.size()!=15||family(w.weapon)==None)return false;
 const Clip& c=lib.clip[family(w.weapon)][w.direction<0];
 if(w.frame>=c.count)return false;
 const Sample& s=c.samples[w.frame];const float t=curve(w.mix);
 // Keep the hip joint anchored to the native body transform. Moving only bone 8
 // sideways/up while the upper torso remains on its native root can separate the
 // waist seam. Apply gait yaw in the existing pelvis frame and preserve its exact
 // native world-space position; the thigh/shin/foot joints provide the stride.
 (void)yaw;
 M next[7];
 M pelvis=Multiply(bones[8],s.local[0]);
 for(unsigned i=3;i<12;i+=4)pelvis.m[i]=bones[8].m[i];
 if(!re3motion::Interpolate(bones[8],pelvis,t,next[0]))return false;
 // Blend in parent space, then use each 3DD rig's own segment lengths.
 for(int i=9;i<=14;++i){
  int parent=(i==9||i==12)?8:i-1;
  M inv;
  if(!re3motion::Inverse(bones[parent],inv))return false;
  M local=Multiply(inv,bones[i]),target=s.local[i-8],shown;
  for(unsigned k=3;k<12;k+=4)target.m[k]=local.m[k];
  if(!re3motion::Interpolate(local,target,t,shown))return false;
  next[i-8]=Multiply(next[parent-8],shown);
  if(!re3model::Finite(next[i-8]))return false;
  // Native GTE matrices include quantization and small residual scale.
  // A new rotation must not turn that residual into a longer shin.
  auto& end=next[i-8];const auto& start=next[parent-8];
  float wanted=0,actual=0;
  for(unsigned k=3;k<12;k+=4){
   float a=bones[i].m[k]-bones[parent].m[k],b=end.m[k]-start.m[k];
   wanted+=a*a;actual+=b*b;
  }
  if(!(actual>1&&wanted>1))return false;
  const float correction=std::sqrt(wanted/actual);
  for(unsigned k=3;k<12;k+=4)end.m[k]=start.m[k]+(end.m[k]-start.m[k])*correction;
 }
 // Align the lower ankle to the original stance. Avoid lifting the gun or altering hit tests.
 float plane=(std::max)(bones[11].m[7],bones[14].m[7]);
 float offset=plane-(std::max)(next[3].m[7],next[6].m[7]);
 if(!std::isfinite(offset)||std::abs(offset)>420.f)return false;
 for(int i=0;i<7;i++){next[i].m[7]+=offset;bones[i+8]=next[i];}
 return true;
}
// Blend crouch / hop offsets into the two leg chains while retaining each
// source frame's joint translations and segment lengths. Bone 8 is the pelvis;
// 9-11 and 12-14 are the left and right leg chains.
inline bool actionPose(std::vector<M>& bones,float crouch,float hop){
 if(bones.size()!=15)return false;
 crouch=(std::max)(0.f,(std::min)(1.f,crouch));
 hop=(std::max)(0.f,(std::min)(1.f,hop));
 if(crouch<.001f&&hop<.001f)return false;
 M base[15],next[15];
 for(int i=0;i<15;i++)base[i]=next[i]=bones[i];
 const float drop=96.f*crouch;
 for(int i=0;i<=8;i++)next[i].m[7]+=drop;
 const float hipAngle=-.34f*crouch-.22f*hop;
 const float kneeAngle=.92f*crouch+1.08f*hop;
 const float footAngle=-.58f*crouch-.82f*hop;
 auto copyTranslation=[](M& dst,const M& src){
  for(unsigned k=3;k<12;k+=4)dst.m[k]=src.m[k];
 };
 auto keepLength=[](M& end,const M& start,const M& oldEnd,const M& oldStart){
  float wanted=0.f,actual=0.f;
  for(unsigned k=3;k<12;k+=4){
   const float a=oldEnd.m[k]-oldStart.m[k];
   const float b=end.m[k]-start.m[k];
   wanted+=a*a;actual+=b*b;
  }
  if(!(wanted>1.f&&actual>1.f))return false;
  const float correction=std::sqrt(wanted/actual);
  if(!std::isfinite(correction)||correction<.5f||correction>2.f)return false;
  for(unsigned k=3;k<12;k+=4)end.m[k]=start.m[k]+(end.m[k]-start.m[k])*correction;
  return re3model::Finite(end);
 };
 for(int side=0;side<2;side++){
  const int h=side?12:9,k=side?13:10,f=side?14:11;
  M inv,local,target,world;
  if(!re3motion::Inverse(base[8],inv))return false;
  local=Multiply(inv,base[h]);
  target=Multiply(local,axis(2,hipAngle));copyTranslation(target,local);
  world=Multiply(next[8],target);
  if(!keepLength(world,next[8],base[h],base[8]))return false;
  next[h]=world;
  if(!re3motion::Inverse(base[h],inv))return false;
  local=Multiply(inv,base[k]);
  target=Multiply(local,axis(2,kneeAngle));copyTranslation(target,local);
  world=Multiply(next[h],target);
  if(!keepLength(world,next[h],base[k],base[h]))return false;
  next[k]=world;
  if(!re3motion::Inverse(base[k],inv))return false;
  local=Multiply(inv,base[f]);
  target=Multiply(local,axis(2,footAngle));copyTranslation(target,local);
  world=Multiply(next[k],target);
  if(!keepLength(world,next[k],base[f],base[k]))return false;
  next[f]=world;
 }
 // A crouch keeps the feet near their original floor plane. A hop deliberately
 // lifts the whole rendered skeleton and therefore skips this ground alignment.
 if(crouch>.001f&&hop<.001f){
  const float plane=(std::max)(base[11].m[7],base[14].m[7]);
  const float lowest=(std::max)(next[11].m[7],next[14].m[7]);
  const float offset=plane-lowest;
  if(!std::isfinite(offset)||std::abs(offset)>260.f)return false;
  for(int i=0;i<15;i++)next[i].m[7]+=offset;
 }
 if(hop>.001f){
  const float lift=210.f*hop;
  for(int i=0;i<15;i++)next[i].m[7]-=lift;
 }
 for(int i=0;i<15;i++){
  if(!re3model::Finite(next[i]))return false;
  bones[i]=next[i];
 }
 return true;
}
} // aimwalk
