#include "npc.h"
#include "npc_transformback.h"

#include "game/gamerules.h"
#include "game/serialize.h"
#include "graphics/mesh/skeleton.h"
#include "resources.h"
#include "world/world.h"

#include <cstring>
#include <string>
#include <utility>

Npc::TransformBack::TransformBack(Npc& self) {
    hnpc        = self.owner.rules().copyNpc(self.hnpc);
    npcInstanceSymbol = self.npcInstanceSymbol;
    invent      = std::move(self.invent);
    self.invent = Inventory(); // cleanup

    std::memcpy(talentsSk,self.talentsSk,sizeof(talentsSk));
    std::memcpy(talentsVl,self.talentsVl,sizeof(talentsVl));

    body     = std::move(self.body);
    head     = std::move(self.head);
    vHead    = self.vHead;
    vTeeth   = self.vTeeth;
    vColor   = self.vColor;
    bdColor  = self.bdColor;

    skeleton = self.visual.visualSkeleton();
    }

Npc::TransformBack::TransformBack(Npc& owner, Serialize& fin) {
    hnpc = owner.owner.rules().loadNpc(fin,nullptr,npcInstanceSymbol);
    invent.load(fin,owner);
    fin.read(talentsSk,talentsVl);
    fin.read(body,head,vHead,vTeeth,vColor,bdColor);

    std::string sk;
    fin.read(sk);
    skeleton = Resources::loadSkeleton(sk);
    }

void Npc::TransformBack::undo(Npc& self) {
    int32_t aivar[NpcRecord::aivar_count]={};

    auto exp      = self.hnpc->exp;
    auto exp_next = self.hnpc->exp_next;
    auto lp       = self.hnpc->lp;
    auto level    = self.hnpc->level;
    std::memcpy(aivar,self.hnpc->aivar,sizeof(aivar));

    self.owner.rules().restoreNpc(self.hnpc,hnpc,self);
    self.npcInstanceSymbol = npcInstanceSymbol;
    self.owner.noteNpcInstanceChange(self);
    self.hnpc->exp      = exp;
    self.hnpc->exp_next = exp_next;
    self.hnpc->lp       = lp;
    self.hnpc->level    = level;
    std::memcpy(self.hnpc->aivar,aivar,sizeof(aivar));

    self.invent = std::move(invent);
    std::memcpy(self.talentsSk,talentsSk,sizeof(talentsSk));
    std::memcpy(self.talentsVl,talentsVl,sizeof(talentsVl));

    self.body    = std::move(body);
    self.head    = std::move(head);
    self.vHead   = vHead;
    self.vTeeth  = vTeeth;
    self.vColor  = vColor;
    self.bdColor = bdColor;
    }

void Npc::TransformBack::save(Serialize& fout) {
    fout.write(npcInstanceSymbol,*hnpc);
    invent.save(fout);
    fout.write(talentsSk,talentsVl);
    fout.write(body,head,vHead,vTeeth,vColor,bdColor);
    fout.write(skeleton!=nullptr ? skeleton->name() : "");
    }

bool Npc::transformInto(size_t instance) {
  if(transformSpl!=nullptr)
    return false;
  transformSpl.reset(new TransformBack(*this));
  invent.updateView(*this);
  visual.clearOverlays();

  npcInstanceSymbol = owner.rules().initializeInstanceNpc(hnpc, instance);
  owner.noteNpcInstanceChange(*this);
  hnpc->level = transformSpl->hnpc->level;
  return true;
  }

void Npc::transformBack() {
  if(transformSpl==nullptr)
    return;
  transformSpl->undo(*this);
  setVisual(transformSpl->skeleton);
  setVisualBody(vHead,vTeeth,vColor,bdColor,body,head);
  closeWeapon(true);

  // invalidate tallent overlays
  for(size_t i=0; i<TALENT_MAX_G2; ++i)
    setTalentSkill(Talent(i),talentsSk[i]);

  invent.updateView(*this);
  transformSpl.reset();
  }
