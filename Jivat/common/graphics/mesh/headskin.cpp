#include "headskin.h"

#include "renderrig.h"
#include "skeleton.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>

using namespace Tempest;

namespace {

constexpr float PoseEps = 1e-4f;

bool iequals(std::string_view a, std::string_view b) {
  if(a.size()!=b.size())
    return false;
  for(size_t i=0; i<a.size(); ++i)
    if(std::tolower(uint8_t(a[i]))!=std::tolower(uint8_t(b[i])))
      return false;
  return true;
  }

bool isRigidHeadName(std::string_view name) {
  return iequals(name,"Head") || iequals(name,"BIP01 HEAD");
  }

size_t findJointBone(const Skeleton& skel, std::string_view name) {
  if(const size_t id = skel.findNode(name); id!=size_t(-1))
    return id;
  for(size_t i=0; i<skel.nodes.size(); ++i)
    if(iequals(skel.nodes[i].name,name))
      return i;
  // Graceful fallback when a SOMA-skinned head is mounted on MPFB or vanilla Gothic HUMANS.MDH
  static constexpr std::pair<std::string_view,std::string_view> Aliases[] = {
    {"Head",   "head"},
    {"Head",   "BIP01 HEAD"},
    {"Neck2",  "neck_01"},
    {"Neck2",  "BIP01 NECK"},
    {"Neck1",  "neck_01"},
    {"Neck1",  "BIP01 NECK"},
    {"Chest",  "spine_03"},
    {"Chest",  "BIP01 SPINE2"},
    {"Spine2", "spine_02"},
    {"Spine2", "BIP01 SPINE1"},
    {"Spine1", "spine_01"},
    {"Spine1", "BIP01 SPINE"},
    };
  for(const auto& [from,to]:Aliases) {
    if(!iequals(name,from))
      continue;
    if(const size_t id = skel.findNode(to); id!=size_t(-1))
      return id;
    }
  return size_t(-1);
  }

// Compute inv(parent) * child, subtracting world translations first so distant world coordinates
// cancel cleanly before multiplying by the inverse linear basis.
bool relativeTransform(const Matrix4x4& parent, const Matrix4x4& child, Matrix4x4& out) {
  double a[3][3];
  for(int r=0; r<3; ++r)
    for(int c=0; c<3; ++c)
      a[r][c] = double(parent.at(c,r));
  const double c00 = a[1][1]*a[2][2] - a[1][2]*a[2][1];
  const double c01 = a[1][2]*a[2][0] - a[1][0]*a[2][2];
  const double c02 = a[1][0]*a[2][1] - a[1][1]*a[2][0];
  const double det = a[0][0]*c00 + a[0][1]*c01 + a[0][2]*c02;
  if(!std::isfinite(det) || std::abs(det)<1e-12)
    return false;
  const double invDet = 1.0/det;
  const double inv[3][3] = {
    { c00*invDet, (a[0][2]*a[2][1] - a[0][1]*a[2][2])*invDet, (a[0][1]*a[1][2] - a[0][2]*a[1][1])*invDet },
    { c01*invDet, (a[0][0]*a[2][2] - a[0][2]*a[2][0])*invDet, (a[0][2]*a[1][0] - a[0][0]*a[1][2])*invDet },
    { c02*invDet, (a[0][1]*a[2][0] - a[0][0]*a[2][1])*invDet, (a[0][0]*a[1][1] - a[0][1]*a[1][0])*invDet },
    };
  out = Matrix4x4::mkIdentity();
  for(int c=0; c<4; ++c)
    for(int r=0; r<3; ++r) {
      double v = 0.0;
      for(int k=0; k<3; ++k) {
        const double rhs = c<3 ? double(child.at(c,k)) : (double(child.at(3,k)) - double(parent.at(3,k)));
        v += inv[r][k]*rhs;
        }
      out.set(c,r,float(v));
      }
  return true;
  }

Vec3 applyPoint(const Matrix4x4& m, const Vec3& p) {
  return {m.at(0,0)*p.x + m.at(1,0)*p.y + m.at(2,0)*p.z + m.at(3,0),
          m.at(0,1)*p.x + m.at(1,1)*p.y + m.at(2,1)*p.z + m.at(3,1),
          m.at(0,2)*p.x + m.at(1,2)*p.y + m.at(2,2)*p.z + m.at(3,2)};
  }

Vec3 applyVector(const Matrix4x4& m, const Vec3& v) {
  return {m.at(0,0)*v.x + m.at(1,0)*v.y + m.at(2,0)*v.z,
          m.at(0,1)*v.x + m.at(1,1)*v.y + m.at(2,1)*v.z,
          m.at(0,2)*v.x + m.at(1,2)*v.y + m.at(2,2)*v.z};
  }

// Matches shader/materials/skin_dqs.glsl dqsDualPart(v, q) where q is (x,y,z,w)
Vec4 dqsDualPart(const Vec3& v, const IkMath::Quat& q) {
  return Vec4(
    0.5f*(v.x*q.w + v.y*q.z - v.z*q.y),
    0.5f*(v.y*q.w + v.z*q.x - v.x*q.z),
    0.5f*(v.z*q.w + v.x*q.y - v.y*q.x),
   -0.5f*(v.x*q.x + v.y*q.y + v.z*q.z));
  }

// Matches shader/materials/skin_dqs.glsl dqsRotate(q, v)
Vec3 dqsRotate(const IkMath::Quat& q, const Vec3& v) {
  const Vec3 qv(q.x,q.y,q.z);
  const Vec3 t = Vec3::crossProduct(qv,v) + v*q.w;
  return v + Vec3::crossProduct(qv,t)*2.f;
  }

bool matrixDiffers(const Matrix4x4& a, const Matrix4x4& b, float eps) {
  for(int c=0; c<4; ++c)
    for(int r=0; r<3; ++r)
      if(std::abs(a.at(c,r)-b.at(c,r))>eps)
        return true;
  return false;
  }

}

HeadSkin::JointPose HeadSkin::makeJointPose(const Matrix4x4& m) {
  JointPose jp;
  jp.mat = m;
  const Vec3 c0 = IkMath::normalize(Vec3(m.at(0,0),m.at(0,1),m.at(0,2)));
  const Vec3 r1 = Vec3(m.at(1,0),m.at(1,1),m.at(1,2));
  const Vec3 c1 = IkMath::normalize(r1 - c0*IkMath::dot(c0,r1));
  const Vec3 c2 = IkMath::cross(c0,c1);
  if(IkMath::length(c0)>=IkMath::Eps && IkMath::length(c1)>=IkMath::Eps) {
    const IkMath::Mat3 rot = IkMath::fromColumns(c0,c1,c2);
    IkMath::Quat q = IkMath::toQuat(rot);
    const float len = std::sqrt(q.w*q.w + q.x*q.x + q.y*q.y + q.z*q.z);
    if(len>IkMath::Eps) {
      const float inv = (q.w<0.f ? -1.f : 1.f)/len;
      q.w *= inv; q.x *= inv; q.y *= inv; q.z *= inv;
      jp.quat = q;
      }
    }
  return jp;
  }

std::shared_ptr<const HeadSkin::SharedTable> HeadSkin::buildSharedTable(const GltfHeadMesh& h, size_t& bytes) {
  bytes = 0;
  if(h.skin.empty())
    return nullptr;

  const auto& names   = h.skin.jointNames;
  const auto& verts   = h.skin.vertices;
  const size_t nJoints = names.size();
  const size_t nVerts  = std::min(verts.size(),h.mesh.positions.size());

  std::vector<uint8_t> rigidHead(nJoints,0);
  for(size_t j=0; j<nJoints; ++j)
    rigidHead[j] = isRigidHeadName(names[j]) ? 1 : 0;

  auto table = std::make_shared<SharedTable>();
  table->vertSkinned.assign(h.mesh.positions.size(),0);
  for(size_t v=0; v<nVerts; ++v) {
    const auto& inf = verts[v];
    if(inf.weights[0]<=0.f)
      continue;
    if(inf.weights[0]>=0.9999f && inf.joints[0]<nJoints && rigidHead[inf.joints[0]]!=0)
      continue;
    table->vertSkinned[v] = 1;
    table->skinnedVerts.push_back(uint32_t(v));
    }
  if(table->skinnedVerts.empty())
    return nullptr;
  table->skinnedVerts.shrink_to_fit();
  bytes = table->memoryBytes();
  return table;
  }

void HeadSkin::setup(const GltfHeadMesh* h) {
  head = h;
  shared.reset();
  boneIdx.clear();
  invBindSockBind.clear();
  pose.clear();
  shownMat.clear();
  bodyUsesDqs = false;
  nonIdentity = false;
  poseDirty   = false;
  if(head==nullptr || head->skin.empty())
    return;

  shared = head->headSkinCache().getOrBuild<SharedTable>([h](size_t& bytes) {
    return buildSharedTable(*h,bytes);
    });
  if(!shared || shared->skinnedVerts.empty())
    return;

  const size_t nJoints = head->skin.jointNames.size();
  boneIdx.assign(nJoints,size_t(-1));
  invBindSockBind.assign(nJoints,Matrix4x4::mkIdentity());
  pose.assign(nJoints,JointPose{});
  shownMat.assign(nJoints,Matrix4x4::mkIdentity());
  }

void HeadSkin::bindSkeleton(const Skeleton* skel, const RenderRig* rig, size_t headSourceBone) {
  bodyUsesDqs = (rig!=nullptr);
  if(!hasSkin())
    return;
  const auto& names = head->skin.jointNames;
  const size_t nJoints = names.size();
  boneIdx.assign(nJoints,size_t(-1));
  invBindSockBind.assign(nJoints,Matrix4x4::mkIdentity());
  if(skel==nullptr)
    return;

  Matrix4x4 sockBind = Matrix4x4::mkIdentity();
  if(rig!=nullptr && rig->socketBind(headSourceBone,sockBind)) {
    // exact socket bind from RenderRig
    } else if(headSourceBone<skel->tr.size()) {
    sockBind = skel->tr[headSourceBone];
    } else {
    return;
    }

  for(size_t j=0; j<nJoints; ++j) {
    const size_t b = findJointBone(*skel,names[j]);
    if(b==size_t(-1) || b>=skel->tr.size())
      continue;
    Matrix4x4 invBind = skel->tr[b];
    invBind.inverse();
    boneIdx[j]         = b;
    invBindSockBind[j] = invBind*sockBind;
    }
  poseDirty = true;
  }

void HeadSkin::setBodyUsesDqs(bool on) {
  if(bodyUsesDqs==on)
    return;
  bodyUsesDqs = on;
  poseDirty   = true;
  }

void HeadSkin::applyJoint(size_t j, const Matrix4x4& m, const Matrix4x4& id,
                          bool& anyNonId, bool& anyDiff) {
  pose[j] = makeJointPose(m);
  if(matrixDiffers(m,id,PoseEps))
    anyNonId = true;
  if(matrixDiffers(m,shownMat[j],PoseEps))
    anyDiff = true;
  }

bool HeadSkin::applyRelative(const Matrix4x4* next, size_t nextCount) {
  const size_t    n  = pose.size();
  const Matrix4x4 id = Matrix4x4::mkIdentity();
  bool anyNonId = false;
  bool anyDiff  = false;
  for(size_t j=0; j<n; ++j) {
    const Matrix4x4& m = (next!=nullptr && j<nextCount) ? next[j] : id;
    applyJoint(j,m,id,anyNonId,anyDiff);
    }
  nonIdentity = anyNonId;
  if(anyDiff)
    poseDirty = true;
  return poseDirty;
  }

bool HeadSkin::updatePose(const Matrix4x4& headWorldFrame, const Matrix4x4* bodyPalette, size_t bodyCount) {
  if(!hasSkin() || bodyPalette==nullptr || bodyCount==0)
    return false;
  const size_t    n  = pose.size();
  const Matrix4x4 id = Matrix4x4::mkIdentity();
  bool anyNonId = false;
  bool anyDiff  = false;
  for(size_t j=0; j<n; ++j) {
    Matrix4x4 m = id;
    const size_t b = boneIdx[j];
    if(b<bodyCount) {
      Matrix4x4 relBone;
      if(relativeTransform(headWorldFrame,bodyPalette[b],relBone))
        m = relBone*invBindSockBind[j];
      }
    applyJoint(j,m,id,anyNonId,anyDiff);
    }
  nonIdentity = anyNonId;
  if(anyDiff)
    poseDirty = true;
  return poseDirty;
  }

bool HeadSkin::setRelativePose(const Matrix4x4* relBones, size_t count) {
  if(!hasSkin())
    return false;
  return applyRelative(relBones, relBones!=nullptr ? count : 0);
  }

void HeadSkin::markShown() {
  for(size_t j=0; j<pose.size() && j<shownMat.size(); ++j)
    shownMat[j] = pose[j].mat;
  poseDirty = false;
  }

void HeadSkin::deformVertex(uint32_t v, Vec3& p, Vec3& n) const {
  if(!isActive() || !isSkinnedVertex(v))
    return;
  const auto& inf = head->skin.vertices[v];
  const float w0  = inf.weights[0];
  if(w0<=0.f)
    return;
  const size_t nJ = pose.size();
  const uint16_t j0 = inf.joints[0];
  if(j0>=nJ)
    return;

  const bool useDqs = bodyUsesDqs && RenderRig::dqsEnabled();
  const Vec3 t0 = applyPoint(pose[j0].mat,p);
  if(w0>=0.9999f) {
    p = t0;
    n = useDqs ? dqsRotate(pose[j0].quat,n) : applyVector(pose[j0].mat,n);
    const float l = n.quadLength();
    if(l>1e-12f)
      n = n/std::sqrt(l);
    return;
    }

  if(!useDqs) {
    Vec3 pout = t0*w0;
    Vec3 nout = applyVector(pose[j0].mat,n)*w0;
    for(int k=1; k<4; ++k) {
      const float wk = inf.weights[k];
      if(wk<=0.f || inf.joints[k]>=nJ)
        continue;
      const auto& jm = pose[inf.joints[k]].mat;
      pout += applyPoint(jm,p)*wk;
      nout += applyVector(jm,n)*wk;
      }
    p = pout;
    const float l = nout.quadLength();
    n = l>1e-12f ? nout/std::sqrt(l) : n;
    return;
    }

  // Vertex-origin-shifted Dual-Quaternion Skinning (identical to shader/materials/skin_dqs.glsl)
  const IkMath::Quat& q0 = pose[j0].quat;
  IkMath::Quat qr(q0.w*w0, q0.x*w0, q0.y*w0, q0.z*w0);
  Vec4 qd(0.f,0.f,0.f,0.f);
  Vec3 lbsFallback(0.f,0.f,0.f);

  for(int k=1; k<4; ++k) {
    const float wkRaw = inf.weights[k];
    if(wkRaw<=0.f || inf.joints[k]>=nJ)
      continue;
    const auto& jp = pose[inf.joints[k]];
    const Vec3  dv = applyPoint(jp.mat,p) - t0;
    lbsFallback += dv*wkRaw;
    const float dot0 = q0.w*jp.quat.w + q0.x*jp.quat.x + q0.y*jp.quat.y + q0.z*jp.quat.z;
    const float wk   = dot0<0.f ? -wkRaw : wkRaw;
    qr.w += jp.quat.w*wk;
    qr.x += jp.quat.x*wk;
    qr.y += jp.quat.y*wk;
    qr.z += jp.quat.z*wk;
    qd   += dqsDualPart(dv,jp.quat)*wk;
    }

  const float qLen2 = qr.w*qr.w + qr.x*qr.x + qr.y*qr.y + qr.z*qr.z;
  if(qLen2<=1e-12f) {
    p = t0 + lbsFallback;
    n = dqsRotate(q0,n);
    const float l = n.quadLength();
    if(l>1e-12f)
      n = n/std::sqrt(l);
    return;
    }

  const float invLen2 = 1.f/qLen2;
  const float invLen  = std::sqrt(invLen2);
  const IkMath::Quat outQ(qr.w*invLen, qr.x*invLen, qr.y*invLen, qr.z*invLen);
  const Vec3 qrV(qr.x,qr.y,qr.z);
  const Vec3 qdV(qd.x,qd.y,qd.z);
  const Vec3 disp = (qdV*qr.w - qrV*qd.w + Vec3::crossProduct(qrV,qdV))*(2.f*invLen2);
  p = t0 + disp;
  n = dqsRotate(outQ,n);
  const float l = n.quadLength();
  if(l>1e-12f)
    n = n/std::sqrt(l);
  }
