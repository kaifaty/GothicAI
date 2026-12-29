#include "npc.h"

#include "graphics/mesh/animationsolver.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/skeleton.h"
#include "world/world.h"

using namespace Tempest;

// Up to the top of the head as the skeleton stands at rest, cm.
float Npc::standingHeight() const {
  constexpr float Skull = 20.f; // over the joint of the head
  const auto*  sk   = visual.visualSkeleton();
  const size_t head = sk!=nullptr ? sk->findRole(BoneRole::Head) : SkeletonProfile::Invalid;
  if(head==SkeletonProfile::Invalid)
    return 0;
  Matrix4x4 m;
  m.identity();
  for(size_t n=head; n<sk->nodes.size(); n=sk->nodes[n].parent)
    m = sk->nodes[n].tr*m;
  return m.at(3,1)+Skull;
  }

// Where the head and the feet pass as the clip of getting up plays, from the place the person rises at, turned as `angle`
// says. The body travels as the root of the clip does, so the root counts from its first frame.
std::vector<Vec3> Npc::getupLimbs(bool onBack) const {
  constexpr int Frames = 16;
  std::vector<Vec3> ret;
  const auto* sk  = visual.visualSkeleton();
  const auto* seq = sk!=nullptr ? sk->sequence(onBack ? "T_WOUNDEDB_2_STAND" : "T_WOUNDED_2_STAND") : nullptr;
  if(seq==nullptr || seq->data==nullptr)
    return ret;
  Pose            clip;
  AnimationSolver solver;
  clip.setSkeleton(sk);
  solver.setSkeleton(sk);
  if(!clip.startAnim(solver,seq,0,BS_NONE,Pose::Force,0))
    return ret;
  size_t root = 0;
  while(root<sk->nodes.size() && sk->nodes[root].parent!=size_t(-1))
    ++root;
  const float first = seq->reverse ? 1.f : 0.f;
  Matrix4x4   start;
  if(root==sk->nodes.size() || !clip.animRelative(seq->name,first,size_t(-1),root,start))
    return ret;

  Matrix4x4 turn;
  turn.identity();
  turn.rotateOY(90-angle);
  turn.scale(sz[0],sz[1],sz[2]);
  for(const auto role:{BoneRole::Head,BoneRole::LeftFoot,BoneRole::RightFoot}) {
    const size_t bone = sk->findRole(role);
    if(bone>=sk->nodes.size())
      continue;
    for(int i=0; i<=Frames; ++i) {
      const float at = float(i)/float(Frames);
      Matrix4x4   m;
      if(!clip.animRelative(seq->name,seq->reverse ? 1.f-at : at,size_t(-1),bone,m))
        continue;
      Vec3 p(m.at(3,0)-start.at(3,0),m.at(3,1),m.at(3,2)-start.at(3,2));
      turn.project(p);
      ret.push_back(p);
      }
    }
  return ret;
  }
