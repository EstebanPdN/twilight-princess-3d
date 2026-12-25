"""Compare the original attack order and the candidate mask, including mutations on hit."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]

STUB = r'''
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>
#include "d/d_native_logic.h"
#define JUT_ASSERT(n,condition) assert(condition)
namespace dNativeLogic {
 Census census{};
 Config settings;
 const Config& config(){return settings;}
}
struct cXyz {int x{},y{},z{};};
struct cM3dGAab {void CalcCenter(cXyz* c){*c={-1,0,1};}};
struct fopAc_ac_c {};
struct cCcD_ShapeAttr {
 unsigned id{};
 cM3dGAab box;
 cM3dGAab& GetWorkAab(){return box;}
 bool CrossAtTg(const cCcD_ShapeAttr& t,cXyz* c)const {
  *c={int(id),int(t.id),2};return ((id+t.id)%7)==0;
 }
};
struct Divide {
 u32 x,y,z;
 bool Chk(const Divide& b)const{return (x&b.x)&&(z&b.z)&&(y&b.y);}
};
struct cCcD_Obj {
 unsigned id,groups,type;
 bool active,reverse;
 Divide area;
 cCcD_ShapeAttr shape;
 bool ChkTgSet()const{return active;}
 bool ChkAtSet()const{return active;}
 bool ChkBsRevHit()const{return reverse;}
 unsigned GetAtGrp()const{return groups&0x1e;}
 unsigned GetTgGrp()const{return GetAtGrp();}
 unsigned GetAtType()const{return type;}
 unsigned GetTgType()const{return type;}
 fopAc_ac_c* GetAc(){return nullptr;}
 cCcD_Obj* GetGObjInf(){return this;}
 cCcD_Obj* GetStts(){return this;}
 cCcD_Obj* GetGStts(){return this;}
 Divide* GetPDivideInfo(){return &area;}
 cCcD_ShapeAttr* GetShapeAttr(){return &shape;}
};
struct cCcS {
 cCcD_Obj* mpObjTg[0x300];
 cCcD_Obj* mpObjAt[0x100];
 unsigned mObjAtCount,mObjTgCount;
 std::vector<std::array<int,5>> events;
 void ClrAtHitInf(){}
 void ClrTgHitInf(){}
 bool ChkNoHitAtTg(cCcD_Obj*,cCcD_Obj*);
 bool ChkNoHitGAtTg(cCcD_Obj* a,cCcD_Obj* b,cCcD_Obj*,cCcD_Obj*){
  events.push_back({0,int(a->id),int(b->id),0,0});return (b->id%11)==0;
 }
 void SetAtTgCommonHitInf(cCcD_Obj* a,cCcD_Obj* b,cXyz* c){
  events.push_back({1,int(a->id),int(b->id),c->x,c->y});
  // Change both lists, including the remaining targets of this very attack.
  if(mObjTgCount>1){
   a->groups^=30;
   auto*& target=mpObjTg[mObjTgCount-1];
   if(target){target->groups=a->groups;target->active=true;target->area=a->area;}
   if(mObjTgCount>2)mpObjTg[mObjTgCount-2]=nullptr;
   // The original loop retains its current attacker until the inner walk ends.
   if(mObjAtCount>2 && a!=mpObjAt[mObjAtCount-1])mpObjAt[mObjAtCount-1]=nullptr;
  }
 }
 void ChkAtTg();
};
'''

MAIN = r'''
int main(){
 using namespace dNativeLogic;
 assert(settings.atGroups==On);
 assert(!parseConfig("atgroups=1",settings)&&settings.atGroups==On);
 assert(!parseConfig("verify",settings)&&settings.atGroups==Verify);
 assert(!parseConfig("none",settings)&&settings.atGroups==Off);
 assert(parseConfig("atgroups=3",settings)==1&&settings.atGroups==Off);
 std::mt19937 rng(784);
 unsigned long long offered=0,skipped=0,hits=0;
 for(unsigned round=0;round<1024;++round){
  constexpr unsigned lengths[]={0,1,23,24,31,32,33,63,64,65,95,127,128,255,767,768};
  const unsigned n=lengths[round%16],a=round%31==0?256:round%49;
  std::vector<cCcD_Obj> init(n+a);
  for(unsigned j=0;j<n+a;++j){
   auto& o=init[j];o.id=o.shape.id=j;o.type=rng();
   o.groups=round%13?unsigned(rng())&30u:0u;
   o.active=(rng()%11)!=0;o.reverse=rng()%5==0;
   o.area={1u<<(rng()%4),1u<<(rng()%2),1u<<(rng()%4)};
  }
  std::vector<std::array<int,5>> ref;
  unsigned referenceSkipped=0,referencePairs=0;
  for(unsigned mode:{Off,Verify,On}){
   auto objects=init;cCcS set{};set.mObjAtCount=a;set.mObjTgCount=n;
   for(unsigned j=0;j<n;++j)if((j+round)%17)set.mpObjTg[j]=&objects[j];
   for(unsigned j=0;j<a;++j)if((j+round)%23)set.mpObjAt[j]=&objects[n+j];
   settings.atGroups=mode;census={};
   set.ChkAtTg();
   if(mode==Off){ref=set.events;hits+=std::count_if(ref.begin(),ref.end(),[](auto& e){return e[0]==1;});}
   else assert(ref==set.events);
   assert(census.groupWrong==0 && census.groupPassedOver<=census.groupPairs);
   if(n<24||a<8||mode==Off)assert(census.groupPairs==0);
   if(mode==Verify){
    referenceSkipped=census.groupPassedOver;referencePairs=census.groupPairs;
    skipped+=referenceSkipped;offered+=referencePairs;
   }
   if(mode==On)assert(census.groupPassedOver==referenceSkipped&&census.groupPairs==referencePairs);
  }
 }
 assert(skipped>100000 && hits>1000);
 std::printf("matched 1024 scenes, %llu pairs, %llu skipped, %llu hit callbacks\n",offered,skipped,hits);
}
'''


class AttackGroupTests(unittest.TestCase):
    def test_actual_attack_loop(self):
        source=(ROOT/'Source/src/SSystem/SComponent/c_cc_s.cpp').read_text()
        code=source[source.index('bool cCcS::ChkNoHitAtTg('):source.index('bool cCcS::ChkNoHitCo(')]
        with tempfile.TemporaryDirectory() as tmp:
            exe=Path(tmp)/'groups'
            subprocess.run(['clang++','-std=c++20','-O1','-fsanitize=address,undefined','-fno-sanitize-recover=all',
                            '-DTARGET_PC=1','-DDUSK_TARGET_3DS','-DDUSK_GAME_DIAGNOSTICS',
                            '-I','Source/include','-include','Source/extern/aurora/include/dolphin/types.h',
                            '-x','c++','-','-o',exe],input=STUB+code+MAIN,text=True,cwd=ROOT,check=True)
            run=subprocess.run([exe],cwd=tmp,capture_output=True,text=True)
            self.assertEqual(run.returncode,0,run.stderr)
            self.assertIn('matched 1024 scenes',run.stdout)
            print(run.stdout.strip())


if __name__=='__main__':
    unittest.main()
