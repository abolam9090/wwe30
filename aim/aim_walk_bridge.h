#pragma once
#include "aim_walk.h"
#include "aim_camera.h"
#include "aim_magnum.h"
#include <cstdlib>
namespace aimwalk {
using Update=void(__cdecl*)(uint8_t*,uintptr_t,uintptr_t);
using Translate=void(__cdecl*)(uint8_t*,int);
inline Update nativeUpdate=nullptr;
inline Translate nativeTranslate=nullptr;
inline Library clips;
inline Walk state;
inline ActionState actions;
inline bool ready=false;
inline uint64_t verified=0;
// 3DD calls this after it has recognized the active English EXE, before
// installing any hooks. The unwrapped GOG builds keep their disk checks.
inline bool supported(){
 if(re3exe::gRunning==re3exe::Exe::Main)return re3exe::gSteam||verified==0x09e525e878ae09f4ull;
 if(re3exe::gRunning==re3exe::Exe::Merce)return re3exe::gSteam||verified==0x470ce52d7955fee1ull;
 return false;
}
// Callback uses the already polled 3DD 1.60 recovery pad. Negative = native input.
inline int (*recoveryButton)(int)=nullptr;
inline float stepScale=1.70f;
// Sideways bias for AimWalk movement, as a percentage of the forward/back step.
// 15% is roughly an 8.5-degree diagonal. Positive side is the local +Z side;
// set pilot.ini aim_walk_diagonal_side=-1 to mirror it.
inline int diagonalPercent=15;
inline int diagonalSide=1;
inline unsigned seen=0;
inline uint32_t region(){
 return read<uint32_t>(reinterpret_cast<uint8_t*>(gameBase+0x661fa6));
}
inline bool r2Held(){
 if(recoveryButton){
  const int button=recoveryButton(55);
  if(button>=0)return button!=0;
 }
 // English DirectInput sample, button 7 at byte 55. Read the same
 // first pad the game uses. The keyboard's alternate aim bit cannot enable it.
 using re3modern::detail::Readable;
 const auto pad=read<const uint8_t*>(reinterpret_cast<const uint8_t*>(gameBase+0x1349c0));
 if(!Readable(pad,0x1428)||read<uint32_t>(pad)!=gameBase+0x10ac04)return false;
 const auto manager=read<const uint8_t*>(pad+0x1424);
 if(!Readable(manager,0x154)||read<uint32_t>(manager)!=gameBase+0x10a7e4||
    !Readable(manager+0xa0d74,4))return false;
 int count=read<int32_t>(manager+0xa0d74);
 return count>=1&&count<=10&&manager[0x104+55]!=0;
}
inline void idle(){state.clear();actions.reset();aimcam::stop();}
inline void __cdecl update(uint8_t* p,uintptr_t a,uintptr_t b){
 if(!ready||!enabled||moviePlaying||p!=reinterpret_cast<uint8_t*>(gameBase+0x65cbf4)||!playerModel(p[0x4a])||
    family(p[0x46])==None||p[4]!=1||p[5]!=5||p[6]>2||re3modern::gSuspended||
    re3modern::detail::Blocked(gameBase)||p[8]<15||(p[0x47]&128)){
  idle();nativeUpdate(p,a,b);return;
 }
 auto& held=*reinterpret_cast<uint32_t*>(gameBase+0x65c864);
 auto& edge=*reinterpret_cast<uint32_t*>(gameBase+0x65c868);
 const int dir=intent(held,r2Held());
 // R2 is also the default scenery target. Keep ordinary enemy aim when
 // both shoulders are held while stepping. Never consume a stationary input.
 const uint32_t mask=dir?(0x35u|((held&0x100u)?0x400u:0u)):0u;
 auto& flags=re3modern::detail::At<uint32_t>(gameBase,0x661f5c);
 const uint32_t prior=flags;
 const bool last=state.walking&&state.room==region()&&state.model==p[0x4a]&&state.weapon==p[0x46];
 uint32_t saveH=held&mask,saveE=edge&mask;
 held&=~mask;edge&=~mask;
 const int weapon=p[0x46];const unsigned room=region();
 nativeUpdate(p,a,b);
 held=(held&~mask)|saveH;edge=(edge&~mask)|saveE;
 if(!valid(p)||p[0x46]!=weapon||room!=region()){idle();return;}
 actions.tick((GetAsyncKeyState('C')&0x8000)!=0,
              (GetAsyncKeyState(0x20)&0x8000)!=0,GetTickCount());
 const int speed=advance(state,clips,p,dir,room,stepScale);
 // The zone query runs before the player update. A request caused by the
 // final step can therefore arrive on the first tick after releasing R2.
 const bool pending=last&&re3modern::detail::At<uint8_t>(gameBase,0x65cbee)!=
                         re3modern::detail::At<uint16_t>(gameBase,0x661faa);
 const bool unlocked=aimcam::releaseCut(prior,flags,speed!=0,pending);
 if(unlocked&&pending)log("AIM_WALK camera transition from=%u to=%u",
    unsigned(re3modern::detail::At<uint16_t>(gameBase,0x661faa)),
    unsigned(re3modern::detail::At<uint8_t>(gameBase,0x65cbee)));
 if(!speed){aimcam::stop();return;}
 aimcam::start(GetTickCount());
 // Native motion uses a signed local XYZ triple at +C0. The game's regular
 // post-dispatch stage performs environment resolution after this callback.
 // Add a small, configurable local sideways component to the forward/back
 // step so the aimed walk follows a slight diagonal rather than a perfectly
 // straight line. Use abs(speed), so backward movement leans to the same chosen
 // side instead of mirroring to the opposite side.
 const int lateral=int(std::lround(float(std::abs(speed))*float(diagonalPercent)*0.01f))*diagonalSide;
 int16_t step[3]={int16_t(speed),0,int16_t(lateral)},before[3];
 std::memcpy(before,p+0xc0,6);std::memcpy(p+0xc0,step,6);
 nativeTranslate(p,0);
 std::memcpy(p+0xc0,before,6);
 const unsigned mark=1u<<((p[0x4a]==8?6:0)+2*int(family(weapon))+(dir<0));
 if(!(seen&mark)){seen|=mark;log("AIM_WALK motion model=%d weapon=%02x direction=%d speed=%d",int(p[0x4a]),weapon,dir,speed);}
}
inline void render(std::vector<M>& bones,const void* actor){
 if(!ready||actor!=reinterpret_cast<const void*>(gameBase+0x65cbf4))return;
 auto p=static_cast<const uint8_t*>(actor);
 if(!valid(p)){idle();return;}
 if(state.mix&&(p[0x4a]!=state.model||p[0x46]!=state.weapon||state.room!=region()))state.clear();
 if(state.mix&&pose(bones,state,clips,read<int16_t>(p+0x6e))){
  unsigned mark=1u<<(16+(p[0x4a]==8?3:0)+int(family(state.weapon)));
  if(!(seen&mark)){seen|=mark;log("AIM_WALK pose model=%u weapon=%02x frames=%u",unsigned(p[0x4a]),p[0x46],clips.clip[family(p[0x46])][state.direction<0].count);}
 }
 const float hop=actions.hop(GetTickCount());
 if((actions.crouch>.001f||hop>.001f)&&actionPose(bones,actions.crouch,hop)){
  const unsigned mark=1u<<(28+(hop>.001f?1:0));
  if(!(seen&mark)){seen|=mark;log("AIM_WALK action %s",hop>.001f?"visual hop":"crouch");}
 }
}
inline void applyMagnum(std::vector<M>& bones,MagnumArm& arm,const void* actor,uint32_t serial){
 if(!ready||!enabled||moviePlaying||actor!=reinterpret_cast<const void*>(gameBase+0x65cbf4)){
  arm={};return;
 }
 const auto p=static_cast<const uint8_t*>(actor);
 if(p[0x46]!=5||p[0x4a]>1){arm={};return;}
 const bool play=!(re3modern::detail::At<uint32_t>(gameBase,0x661f5c)&0x10400208u)&&
   !(re3modern::detail::At<uint32_t>(gameBase,0x65c880)&0x115b0400u)&&
   !re3modern::detail::At<uint16_t>(gameBase,0x6591a4);
 if(freeHand(bones,arm,clips,state,p,serial,region(),play)&&arm.amount>=1.f){
  unsigned bit=1u<<(24+(p[6]==2?2:state.walking?1:0));
  if(!(seen&bit)){seen|=bit;log("AIM_WALK Magnum one-hand model=%u action=%u walking=%u",
    unsigned(p[0x4a]),unsigned(p[6]),unsigned(state.walking));}
 }
}
inline void install(bool models){
 const auto ini=root+"\\pilot.ini";
 if(!models||!GetPrivateProfileIntA("pilot","aim_walk",1,ini.c_str())){log("AIM_WALK disabled");return;}
 auto* entry=reinterpret_cast<Update*>(gameBase+0x12a28c);
 if(!supported()||
    uintptr_t(*entry)!=gameBase+0x63c60||!re3modern::detail::Matches(gameBase+0x55e9e,"668b4e6e")||
    !re3modern::detail::Matches(gameBase+0x55f06,"8b46348b4e3c")){
  log("AIM_WALK inactive: build / dispatch mismatch");return;
 }
 stepScale=float((std::min)(200u,(std::max)(100u,GetPrivateProfileIntA("pilot","aim_walk_scale",170,ini.c_str()))))/100.f;
 const int requestedDiagonal=int(GetPrivateProfileIntA("pilot","aim_walk_diagonal",15,ini.c_str()));
 diagonalPercent=(std::max)(0,(std::min)(30,requestedDiagonal));
 diagonalSide=GetPrivateProfileIntA("pilot","aim_walk_diagonal_side",1,ini.c_str())<0?-1:1;
 clips.build(stepScale);
 nativeUpdate=*entry;nativeTranslate=reinterpret_cast<Translate>(gameBase+0x55e90);
 DWORD old=0,junk=0;
 if(!VirtualProtect(entry,sizeof(*entry),PAGE_READWRITE,&old)){log("AIM_WALK cannot update dispatch");return;}
 *entry=update;ready=true;
 VirtualProtect(entry,sizeof(*entry),old,&junk);
 log("AIM_WALK ready 1.4 Actions: R2 walk; hold C crouch; tap Space visual hop; diagonal=%d%% side=%d.",diagonalPercent,diagonalSide);
}
}
