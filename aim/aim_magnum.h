#pragma once
#include "aim_walk.h"
namespace aimwalk {
// Presentation only. The weapon, muzzle, recoil, feet and controller remain native
// or driven by the existing AimWalk logic. No game file or native skeleton writes.
struct MagnumArm {
 uint32_t last=0,area=0;
 int model=-1;
 float amount=0;
};
inline bool freeHand(std::vector<M>& bone,MagnumArm& arm,const Library& bank,
                     const Walk& gait,const uint8_t* p,uint32_t serial,uint32_t room,bool gameplay){
 if(!gameplay||!p||bone.size()!=15||p[0x4a]>1||p[0x46]!=5||p[4]!=1||p[5]!=5||
    p[6]>4||p[8]<15||(p[0x47]&128)||read<int16_t>(p+0xcc)<=0||
    bank.clip[Sidearm][0].count!=34||bank.clip[Sidearm][1].count!=38){
  arm={};return false;
 }
 const bool fresh=arm.model!=p[0x4a]||arm.area!=room||serial-arm.last>4;
 const bool oneHanded=p[6]<=2;
 if(fresh){
  arm={};arm.model=p[0x4a];arm.area=room;
  if(p[6]==1||p[6]==2)arm.amount=1.f;
 }
 if(fresh||arm.last!=serial){
  arm.last=serial;
  // Engage during the raise. Free the reload animation well before its first event.
  arm.amount=oneHanded?(std::min)(1.f,arm.amount+0.2f):(std::max)(0.f,arm.amount-0.25f);
 }
 if(arm.amount<=0)return false;
 const bool sync=gait.weapon==5&&gait.model==arm.model&&gait.room==room&&gait.direction!=0&&
    gait.frame<bank.clip[Sidearm][gait.direction<0].count&&gait.mix>0.f;
 M out[3];
 for(unsigned i=0;i<3;++i){
  const int parent=i?4+i:0;
  M inverse;
  if(!re3motion::Inverse(bone[parent],inverse))return false;
  const M orig=Multiply(inverse,bone[5+i]);
  M target=bank.neutral.local[i],shown;
  if(sync&&!re3motion::Interpolate(bank.neutral.local[i],
     bank.arm[gait.direction<0][gait.frame].local[i],curve(gait.mix),target))return false;
  for(int k=3;k<12;k+=4)target.m[k]=orig.m[k];
  if(!re3motion::Interpolate(orig,target,curve(arm.amount),shown))return false;
  const M& anchor=i?out[i-1]:bone[0];
  out[i]=Multiply(anchor,shown);
  if(!i){
   for(int k=3;k<12;k+=4)out[0].m[k]=bone[5].m[k];
  }else{
   float before=0,after=0;
   for(int k=3;k<12;k+=4){
    float a=bone[5+i].m[k]-bone[parent].m[k],b=out[i].m[k]-anchor.m[k];
    before+=a*a;after+=b*b;
   }
   if(!(before>1.f&&after>1.f))return false;
   float ratio=std::sqrt(before/after);
   for(int k=3;k<12;k+=4)out[i].m[k]=anchor.m[k]+(out[i].m[k]-anchor.m[k])*ratio;
  }
  if(!re3model::Finite(out[i]))return false;
 }
 for(unsigned i=0;i<3;++i)bone[5+i]=out[i];
 return true;
}
}
