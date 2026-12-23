#pragma once
#include <atomic>
#include <cstdint>
namespace aimcam {
// The weapon update and HD present are on different threads. Publish just
// the last walking tick. Expire the hint even if the actor stops updating.
inline std::atomic<uint32_t> lastStep{0};
inline void start(uint32_t now){lastStep.store(now?now:1u);}
inline void stop(){lastStep.store(0);}
inline bool recent(uint32_t now){
 const auto then=lastStep.load();
 return then!=0 && uint32_t(now-then)<125u;
}
template<class Window> inline void follow(Window& w,uint32_t now){
 if(!w.mode||w.centre||!w.playerValid||!recent(now))return;
 w.mode=2;w.delay=0.f;w.maxSpeed=0.f;
 if(w.smooth>0.20f)w.smooth=0.20f;
}
// The engine computes the next room angle from the actor's final position.
// Leave scripted locks and the weapon/menu busy bit untouched.
inline bool releaseCut(uint32_t before,uint32_t& after,bool moving,bool pending){
 if((!moving&&!pending)||(before&0x40u)||!(after&0x40u)||(after&0x10400288u))return false;
 after&=~0x40u;
 return true;
}
}
