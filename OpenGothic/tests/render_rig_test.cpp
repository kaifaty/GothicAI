// The render skeleton of our own under a Gothic one (graphics/mesh/renderrig): synthetic source and rig skeletons
// with turned node frames, render-rigs.json from a string. A rig equal to its source repeats it in random poses; the
// legs' IK puts the foot on the target with the knee towards the pole and the bone lengths kept, and stretches the
// leg towards a target out of reach; the fingers' bend is spread by the shares; a socket rides its bone; each broken
// rig is left out with its reason, the others load. CPU only: no device, no game data.
#include "graphics/mesh/renderrig.h"
#include "graphics/mesh/skeleton.h"
#include "resources.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <map>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

using namespace Tempest;

namespace {

constexpr double Pi = 3.14159265358979323846;
size_t assertions = 0;

void require(bool condition, const std::string& message) {
  ++assertions;
  if(!condition)
    throw std::runtime_error(message);
  }

bool contains(const std::string& s, const std::string& part) {
  return s.find(part)!=std::string::npos;
  }

Vec3 position(const Matrix4x4& m) {
  return {m.at(3,0), m.at(3,1), m.at(3,2)};
  }

double distance(const Vec3& a, const Vec3& b) {
  const double x = double(a.x)-b.x, y = double(a.y)-b.y, z = double(a.z)-b.z;
  return std::sqrt(x*x + y*y + z*z);
  }

double length(const Vec3& a) {
  return distance(a,Vec3());
  }

// degrees between two directions
double angle(const Vec3& a, const Vec3& b) {
  const double c = (double(a.x)*b.x + double(a.y)*b.y + double(a.z)*b.z)/(length(a)*length(b));
  return std::acos(std::max(-1.0,std::min(1.0,c)))*180.0/Pi;
  }

// degrees of the turn from a to b (their linear parts)
double turnAngle(const Matrix4x4& a, const Matrix4x4& b) {
  double trace = 0;
  for(int k=0; k<3; ++k)
    for(int r=0; r<3; ++r)
      trace += double(a.at(k,r))*b.at(k,r);  // trace of a^T b
  return std::acos(std::max(-1.0,std::min(1.0,(trace-1.0)/2.0)))*180.0/Pi;
  }

Matrix4x4 linearOnly(Matrix4x4 m) {
  m.set(3,0,0);
  m.set(3,1,0);
  m.set(3,2,0);
  return m;
  }

// parent^-1 * child of the linear parts: the turn of a child against its parent
Matrix4x4 relative(const Matrix4x4& parent, const Matrix4x4& child) {
  Matrix4x4 p = linearOnly(parent);
  p.transpose();
  return p*linearOnly(child);
  }

double maxDiff(const Matrix4x4& a, const Matrix4x4& b) {
  double d = 0;
  for(int c=0; c<4; ++c)
    for(int r=0; r<4; ++r)
      d = std::max(d,std::abs(double(a.at(c,r))-b.at(c,r)));
  return d;
  }

bool finite(const Matrix4x4& m) {
  for(int c=0; c<4; ++c)
    for(int r=0; r<4; ++r)
      if(!std::isfinite(m.at(c,r)))
        return false;
  return true;
  }

Vec3 apply(const Matrix4x4& m, const Vec3& p) {
  Vec3 v = p;
  m.project(v);
  return v;
  }

Matrix4x4 inverse(Matrix4x4 m) {
  m.inverse();
  return m;
  }

Matrix4x4 turn(const Vec3& axis, float degrees) {
  Matrix4x4 m;
  m.identity();
  m.rotate(degrees,axis.x,axis.y,axis.z);
  return m;
  }

Matrix4x4 placed(const Vec3& at, const Matrix4x4& frame) {
  Matrix4x4 m = frame;
  m.set(3,0,at.x);
  m.set(3,1,at.y);
  m.set(3,2,at.z);
  return m;
  }

std::mt19937 rng(11);

float uniform(float a, float b) {
  return std::uniform_real_distribution<float>(a,b)(rng);
  }

Vec3 randomAxis() {
  for(;;) {
    const Vec3 v(uniform(-1,1),uniform(-1,1),uniform(-1,1));
    const double l = length(v);
    if(l>0.2 && l<=1.0)
      return v*float(1.0/l);
    }
  }

// A skeleton given in world terms: each node's bind place and a turned frame; parents before children.
struct Joint final {
  std::string name;
  int         parent;
  Vec3        at;
  };

struct Skel final {
  std::vector<Joint>     joints;
  std::vector<Matrix4x4> world, local;

  explicit Skel(std::vector<Joint> j) : joints(std::move(j)) {
    for(size_t i=0; i<joints.size(); ++i) {
      world.push_back(placed(joints[i].at,turn(randomAxis(),uniform(-180,180))));
      local.push_back(joints[i].parent<0 ? world[i] : inverse(world[size_t(joints[i].parent)])*world[i]);
      }
    }

  size_t find(const std::string& name) const {
    for(size_t i=0; i<joints.size(); ++i)
      if(joints[i].name==name)
        return i;
    throw std::runtime_error("no joint "+name);
    }

  asset::ModelHierarchy hierarchy() const {
    asset::ModelHierarchy h {};
    for(size_t i=0; i<joints.size(); ++i) {
      asset::ModelHierarchyNode n {};
      n.parent_index = int16_t(joints[i].parent);
      n.name         = joints[i].name;
      std::memcpy(static_cast<void*>(&n.transform),static_cast<const void*>(&local[i]),sizeof(n.transform));
      h.nodes.push_back(n);
      }
    return h;
    }

  // world matrices of a pose: each node turned in its own frame (the bone lengths kept), the whole under `object`
  std::vector<Matrix4x4> pose(const std::vector<Matrix4x4>& turns, const Matrix4x4& object) const {
    std::vector<Matrix4x4> w(joints.size());
    for(size_t i=0; i<joints.size(); ++i) {
      const Matrix4x4 l = local[i]*turns[i];
      w[i] = joints[i].parent<0 ? object*l : w[size_t(joints[i].parent)]*l;
      }
    return w;
    }

  std::vector<Matrix4x4> randomPose(float maxDegrees, Matrix4x4 object) const {
    std::vector<Matrix4x4> turns;
    for(size_t i=0; i<joints.size(); ++i)
      turns.push_back(turn(randomAxis(),uniform(-maxDegrees,maxDegrees)));
    return pose(turns,object);
    }

  std::vector<Matrix4x4> bindTurns() const {
    return std::vector<Matrix4x4>(joints.size(),Matrix4x4::mkIdentity());
    }
  };

Matrix4x4 randomObject() {
  return placed(Vec3(uniform(-50,50),uniform(-10,10),uniform(-50,50)),turn(randomAxis(),uniform(-180,180)));
  }

std::string floats(const Matrix4x4& m) {
  std::string s = "[";
  for(int c=0; c<4; ++c)
    for(int r=0; r<4; ++r)
      s += (s.size()>1 ? "," : "")+std::to_string(m.at(c,r));
  return s+"]";
  }

std::string vec(const Vec3& v) {
  return "["+std::to_string(v.x)+","+std::to_string(v.y)+","+std::to_string(v.z)+"]";
  }

// node i and all below it turned about the node's place by `degrees` around a world axis
void bend(const Skel& s, std::vector<Matrix4x4>& w, size_t i, const Vec3& axis, float degrees) {
  const Vec3 at = position(w[i]);
  const Matrix4x4 r = placed(at,Matrix4x4::mkIdentity())*turn(axis,degrees)*placed(at*-1.f,Matrix4x4::mkIdentity());
  for(size_t j=0; j<s.joints.size(); ++j) {
    bool below = j==i;
    for(int p=s.joints[j].parent; p>=0 && !below; p=s.joints[size_t(p)].parent)
      below = size_t(p)==i;
    if(below)
      w[j] = r*w[j];
    }
  }

// the same about a given point
void bendAbout(const Skel& s, std::vector<Matrix4x4>& w, size_t i, const Vec3& at, const Vec3& axis, float degrees) {
  const Matrix4x4 r = placed(at,Matrix4x4::mkIdentity())*turn(axis,degrees)*placed(at*-1.f,Matrix4x4::mkIdentity());
  for(size_t j=0; j<s.joints.size(); ++j) {
    bool below = j==i;
    for(int p=s.joints[j].parent; p>=0 && !below; p=s.joints[size_t(p)].parent)
      below = size_t(p)==i;
    if(below)
      w[j] = r*w[j];
    }
  }
}

int main() {
  try {
    // Gothic's side: a hip, a leg, an arm with one finger and a socket (cm, y up, z ahead)
    const Skel source({
      {"BIP01",           -1, {0, 90, 0}},
      {"BIP01 PELVIS",     0, {0, 90, 0}},
      {"BIP01 SPINE",      1, {0, 102, 0}},
      {"BIP01 L THIGH",    1, {10, 85, 0}},
      {"BIP01 L CALF",     3, {10, 42, 2}},
      {"BIP01 L FOOT",     4, {10, 5, 0}},
      {"BIP01 L TOE0",     5, {10, 0, 12}},
      {"BIP01 L UPPERARM", 2, {18, 140, 0}},
      {"BIP01 L HAND",     7, {18, 88, 0}},
      {"BIP01 L FINGER0",  8, {18, 80, 0}},
      {"ZS_LEFTHAND",      8, {18, 84, 2}},
      });
    // (a) the same skeleton as the source
    const Skel& same = source;
    // (b, c) our leg: the thigh longer, the knee lower than Gothic's
    const Skel leg({
      {"root",    -1, {0, 0, 0}},
      {"pelvis",   0, {0, 92, 0}},
      {"thigh_l",  1, {9, 88, 1}},
      {"calf_l",   2, {9, 46, 3}},
      {"foot_l",   3, {9, 8, -1}},
      {"ball_l",   4, {9, 1, 12}},
      });
    // (d) a hand with two fingers of three phalanges
    const Skel hand({
      {"hand_l",      -1, {18, 88, 0}},
      {"index_01_l",   0, {19, 81, 1}},
      {"index_02_l",   1, {19, 77, 1.5f}},
      {"index_03_l",   2, {19, 74.5f, 1.8f}},
      {"middle_01_l",  0, {17, 81, 1}},
      {"middle_02_l",  4, {17, 76.5f, 1.4f}},
      {"middle_03_l",  5, {17, 73.8f, 1.6f}},
      });
    // (h) an arm with twist bones and a clavicle that follows the arm's rise
    const Skel arm({
      {"chest",       -1, {0, 130, 0}},
      {"clav",         0, {5, 140, 1}},
      {"upper",        1, {18, 140, 0}},
      {"upper_twist",  2, {18, 140, 0}},
      {"fore",         2, {18, 114, 0.5f}},
      {"fore_twist",   4, {18, 101, 0.5f}},
      {"fore_full",    4, {18, 90, 0.5f}},
      {"hand",         4, {18, 88, 0}},
      });
    // (i, j) two legs and two arms: Gothic's and ours - longer legs, a longer trunk, other arms
    const Skel source2({
      {"BIP01",           -1, {0, 90, 0}},
      {"BIP01 PELVIS",     0, {0, 90, 0}},
      {"BIP01 SPINE",      1, {0, 102, 0}},
      {"BIP01 L THIGH",    1, {10, 85, 0}},
      {"BIP01 L CALF",     3, {10, 45, 2}},
      {"BIP01 L FOOT",     4, {10, 8, 0}},
      {"BIP01 L TOE0",     5, {10, 0, 12}},
      {"BIP01 R THIGH",    1, {-10, 85, 0}},
      {"BIP01 R CALF",     7, {-10, 45, 2}},
      {"BIP01 R FOOT",     8, {-10, 8, 0}},
      {"BIP01 R TOE0",     9, {-10, 0, 12}},
      {"BIP01 L UPPERARM", 2, {18, 140, 0}},
      {"BIP01 L FOREARM", 11, {18, 119, -1}},
      {"BIP01 L HAND",    12, {18, 98, 0}},
      {"BIP01 R UPPERARM", 2, {-18, 140, 0}},
      {"BIP01 R FOREARM", 14, {-18, 119, -1}},
      {"BIP01 R HAND",    15, {-18, 98, 0}},
      });
    const Skel body({
      {"root",     -1, {0, 0, 0}},
      {"pelvis",    0, {0, 93, 0}},
      {"thigh_l",   1, {9, 89, 1}},
      {"calf_l",    2, {9, 47, 3}},
      {"foot_l",    3, {9, 8, -1}},
      {"ball_l",    4, {9, 1, 12}},
      {"thigh_r",   1, {-9, 89, 1}},
      {"calf_r",    6, {-9, 47, 3}},
      {"foot_r",    7, {-9, 8, -1}},
      {"ball_r",    8, {-9, 1, 12}},
      {"spine",     1, {0, 106, -1}},
      {"upper_l",  10, {20, 146, 0}},
      {"lower_l",  11, {20, 121, -1}},
      {"hand_l",   12, {20, 96, 0}},
      {"finger_l", 13, {20, 88, 1}},
      {"upper_r",  10, {-20, 146, 0}},
      {"lower_r",  15, {-20, 121, -1}},
      {"hand_r",   16, {-20, 96, 0}},
      });
    // (k) the same body with a short foot: the ankle 4 cm ahead of Gothic's, 8 cm to the ball against Gothic's 12
    std::vector<Joint> shortFoot = body.joints;
    for(auto& j:shortFoot)
      if(j.name=="foot_l" || j.name=="foot_r")
        j.at.z = 4;
    const Skel body3(shortFoot);
    std::vector<Joint> many;
    for(int i=0; i<int(Resources::MAX_NUM_SKELETAL_NODES)+1; ++i)
      many.push_back({"node"+std::to_string(i),i-1,{0,float(i),0}});
    const Skel big(many);

    std::map<std::string,asset::ModelHierarchy> records = {
      {"SRC.MDH",  source.hierarchy()},
      {"SAME.MDH", same.hierarchy()},
      {"LEG.MDH",  leg.hierarchy()},
      {"HAND.MDH", hand.hierarchy()},
      {"BIG.MDH",  big.hierarchy()},
      {"ARM.MDH",  arm.hierarchy()},
      {"SRC2.MDH", source2.hierarchy()},
      {"BODY.MDH", body.hierarchy()},
      {"BODY3.MDH", body3.hierarchy()},
      };
    std::vector<std::string> messages;
    RenderRigIndex index([&](std::string_view name, asset::ModelHierarchy& out) {
                           const auto it = records.find(std::string(name));
                           if(it==records.end())
                             return false;
                           out = it->second;
                           return true;
                           },
                         [&](const std::string& m) { messages.push_back(m); });

    // the ankle: 2 cm under and 4 cm ahead of Gothic's foot node, in its frame
    const size_t sFoot = source.find("BIP01 L FOOT");
    const Vec3   ankle = apply(inverse(source.world[sFoot]),position(source.world[sFoot])+Vec3(0,-2,4));
    const Matrix4x4 offset = placed(Vec3(1,-2,3),turn(Vec3(0.3f,0.9f,0.1f),35));

    const Vec3 ankleL = apply(inverse(source2.world[source2.find("BIP01 L FOOT")]),
                              position(source2.world[source2.find("BIP01 L FOOT")])+Vec3(0,-2,4));
    const Vec3 ankleR = apply(inverse(source2.world[source2.find("BIP01 R FOOT")]),
                              position(source2.world[source2.find("BIP01 R FOOT")])+Vec3(0,-2,4));
    std::string bodyBones;
    for(const auto& [rig,src]:std::vector<std::pair<std::string,std::string>>{
          {"pelvis","BIP01 PELVIS"},{"spine","BIP01 SPINE"},{"thigh_l","BIP01 L THIGH"},{"calf_l","BIP01 L CALF"},
          {"foot_l","BIP01 L FOOT"},{"ball_l","BIP01 L TOE0"},{"thigh_r","BIP01 R THIGH"},{"calf_r","BIP01 R CALF"},
          {"foot_r","BIP01 R FOOT"},{"ball_r","BIP01 R TOE0"},{"upper_l","BIP01 L UPPERARM"},
          {"lower_l","BIP01 L FOREARM"},{"hand_l","BIP01 L HAND"},{"upper_r","BIP01 R UPPERARM"},
          {"lower_r","BIP01 R FOREARM"},{"hand_r","BIP01 R HAND"}})
      bodyBones += std::string(bodyBones.empty() ? "" : ",")+"{\"name\": \""+rig+"\", \"source\": \""+src+"\"}";
    const std::string bodyLegs = R"("legs": [{"thigh": "thigh_l", "calf": "calf_l", "foot": "foot_l", "ball": "ball_l",
                  "source_foot": "BIP01 L FOOT", "source_knee": "BIP01 L CALF", "ankle": )"+vec(ankleL)+R"(},
                 {"thigh": "thigh_r", "calf": "calf_r", "foot": "foot_r", "ball": "ball_r",
                  "source_foot": "BIP01 R FOOT", "source_knee": "BIP01 R CALF", "ankle": )"+vec(ankleR)+R"(}])";
    const std::string bodyArms = R"("arms": [{"upper": "upper_l", "lower": "lower_l", "hand": "hand_l",
                  "source_hand": "BIP01 L HAND", "holds": "hand_r"},
                 {"upper": "upper_r", "lower": "lower_r", "hand": "hand_r", "source_hand": "BIP01 R HAND"}])";
    std::string sameBones;
    for(const auto& j:same.joints)
      sameBones += std::string(sameBones.empty() ? "" : ",")+"{\"name\": \""+j.name+"\", \"source\": \""+j.name+"\", \"align\": [1,0,0,0]}";
    const std::string json = R"({
      "format": "gothic-render-rigs", "version": 1,
      "rigs": {
        "SAME": {"skeleton": "SAME.MDH", "source": "SRC.MDH", "bones": [)"+sameBones+R"(],
                 "root": {"bone": "BIP01 PELVIS", "source": "BIP01 PELVIS"},
                 "sockets": {"ZS_LEFTHAND": {"bone": "BIP01 L HAND", "offset": )"+floats(offset)+R"(}}},
        "LEG": {"skeleton": "LEG.MDH", "source": "SRC.MDH",
                "bones": [{"name": "root"}, {"name": "pelvis", "source": "BIP01 PELVIS"},
                          {"name": "thigh_l", "source": "BIP01 L THIGH"}, {"name": "calf_l", "source": "BIP01 L CALF"},
                          {"name": "foot_l", "source": "BIP01 L FOOT"}, {"name": "ball_l", "source": "BIP01 L TOE0"}],
                "root": {"bone": "pelvis", "source": "BIP01 PELVIS"},
                "legs": [{"thigh": "thigh_l", "calf": "calf_l", "foot": "foot_l", "ball": "ball_l",
                          "source_foot": "BIP01 L FOOT", "source_knee": "BIP01 L CALF", "ankle": )"+vec(ankle)+R"(}]},
        "LIFT": {"skeleton": "LEG.MDH", "source": "SRC.MDH",
                "bones": [{"name": "root"}, {"name": "pelvis", "source": "BIP01 PELVIS"},
                          {"name": "thigh_l", "source": "BIP01 L THIGH"}, {"name": "calf_l", "source": "BIP01 L CALF"},
                          {"name": "foot_l", "source": "BIP01 L FOOT"}, {"name": "ball_l", "source": "BIP01 L TOE0"}],
                "root": {"bone": "pelvis", "source": "BIP01 PELVIS", "lift": 0.04},
                "legs": [{"thigh": "thigh_l", "calf": "calf_l", "foot": "foot_l", "ball": "ball_l",
                          "source_foot": "BIP01 L FOOT", "source_knee": "BIP01 L CALF", "ankle": )"+vec(ankle)+R"(,
                          "soft": 1.0}]},
        "HAND": {"skeleton": "HAND.MDH", "source": "SRC.MDH",
                 "bones": [{"name": "hand_l", "source": "BIP01 L HAND"}],
                 "root": {"bone": "hand_l", "source": "BIP01 L HAND"},
                 "fingers": [{"source_hand": "BIP01 L HAND", "source_finger": "BIP01 L FINGER0",
                              "chains": [["index_01_l", "index_02_l", "index_03_l"], ["middle_01_l", "middle_02_l", "middle_03_l"]],
                              "shares": [1.0, 0.9, 0.7]}]},
        "ARM":  {"skeleton": "ARM.MDH", "source": "SRC.MDH",
                 "bones": [{"name": "chest", "source": "BIP01 SPINE"}, {"name": "upper", "source": "BIP01 L UPPERARM"},
                           {"name": "hand", "source": "BIP01 L HAND"}],
                 "root": {"bone": "chest", "source": "BIP01 SPINE"},
                 "twists": [{"bone": "upper_twist", "of": "upper", "against": "clav", "axis": "fore", "share": -1.0},
                            {"bone": "fore_twist", "of": "hand", "against": "fore", "axis": "hand", "share": 0.5},
                            {"bone": "fore_full", "of": "hand", "against": "fore", "axis": "hand", "share": 1.0}],
                 "shoulders": [{"clavicle": "clav", "arm": "upper", "elbow": "fore", "chest": "chest",
                                "share": 0.5, "from": 30, "max": 40}]},
        "ARM_FLAT": {"skeleton": "ARM.MDH", "source": "SRC.MDH",
                 "bones": [{"name": "chest", "source": "BIP01 SPINE"}, {"name": "upper", "source": "BIP01 L UPPERARM"},
                           {"name": "hand", "source": "BIP01 L HAND"}],
                 "root": {"bone": "chest", "source": "BIP01 SPINE"}},
        "KNEES":  {"skeleton": "BODY.MDH", "source": "SRC2.MDH", "bones": [)"+bodyBones+R"(],
                   "root": {"bone": "pelvis", "source": "BIP01 PELVIS", "knees": true, "heel": false}, )"+bodyLegs+R"(},
        "HEEL":   {"skeleton": "BODY3.MDH", "source": "SRC2.MDH", "bones": [)"+bodyBones+R"(],
                   "root": {"bone": "pelvis", "source": "BIP01 PELVIS", "knees": true}, )"+bodyLegs+R"(},
        "PLAIN3": {"skeleton": "BODY3.MDH", "source": "SRC2.MDH", "bones": [)"+bodyBones+R"(],
                   "root": {"bone": "pelvis", "source": "BIP01 PELVIS"}, )"+bodyLegs+R"(},
        "PLAIN2": {"skeleton": "BODY.MDH", "source": "SRC2.MDH", "bones": [)"+bodyBones+R"(],
                   "root": {"bone": "pelvis", "source": "BIP01 PELVIS"}, )"+bodyLegs+R"(},
        "ARMS2":  {"skeleton": "BODY.MDH", "source": "SRC2.MDH", "bones": [)"+bodyBones+R"(],
                   "root": {"bone": "pelvis", "source": "BIP01 PELVIS"}, )"+bodyLegs+R"(, )"+bodyArms+R"(},
        "BAD_KNEES":  {"skeleton": "LEG.MDH", "source": "SRC.MDH",
                       "bones": [{"name": "root", "source": "BIP01"}, {"name": "thigh_l", "source": "BIP01 L THIGH"},
                                 {"name": "calf_l", "source": "BIP01 L CALF"}],
                       "root": {"bone": "root", "source": "BIP01", "knees": true},
                       "legs": [{"thigh": "thigh_l", "calf": "calf_l", "foot": "foot_l", "ball": "ball_l",
                                 "source_foot": "BIP01 L FOOT", "source_knee": "BIP01 L CALF", "ankle": [0,0,0]}]},
        "BAD_HOLDS":  {"skeleton": "BODY.MDH", "source": "SRC2.MDH", "bones": [)"+bodyBones+R"(],
                       "root": {"bone": "pelvis", "source": "BIP01 PELVIS"},
                       "arms": [{"upper": "upper_l", "lower": "lower_l", "hand": "hand_l", "source_hand": "BIP01 L HAND",
                                 "holds": "finger_l"}]},
        "BAD_BONE":   {"skeleton": "LEG.MDH", "source": "SRC.MDH", "bones": [{"name": "knee_l"}],
                       "root": {"bone": "pelvis", "source": "BIP01 PELVIS"}},
        "BAD_SOURCE": {"skeleton": "LEG.MDH", "source": "SRC.MDH", "bones": [{"name": "pelvis", "source": "BIP01 R THIGH"}],
                       "root": {"bone": "pelvis", "source": "BIP01 PELVIS"}},
        "BAD_BIG":    {"skeleton": "BIG.MDH", "source": "SRC.MDH", "bones": [{"name": "node0"}],
                       "root": {"bone": "node0", "source": "BIP01"}},
        "BAD_RECORD": {"skeleton": "NONE.MDH", "source": "SRC.MDH", "bones": [{"name": "pelvis"}],
                       "root": {"bone": "pelvis", "source": "BIP01 PELVIS"}},
        "BAD_TWIST":  {"skeleton": "ARM.MDH", "source": "SRC.MDH", "bones": [{"name": "chest"}],
                       "root": {"bone": "chest", "source": "BIP01 SPINE"},
                       "twists": [{"bone": "fore", "of": "hand", "against": "upper", "axis": "hand", "share": 0.5}]},
        "BAD_RHYTHM": {"skeleton": "ARM.MDH", "source": "SRC.MDH", "bones": [{"name": "chest"}],
                       "root": {"bone": "chest", "source": "BIP01 SPINE"},
                       "shoulders": [{"clavicle": "clav", "arm": "upper", "elbow": "fore", "chest": "chest", "share": 0.5}]}
        },
      "meshes": {"HUM_BODY_TEST.MDM": "LEG"},
      "bodies": {"hum_body_naked0": {"8": "HUM_BODY_TEST.MDM"}}
      })";
    index.parse(json);
    require(messages.empty(),"a good file is read without messages: "+(messages.empty() ? "" : messages[0]));
    require(index.size()==19,"nineteen rigs are read");
    // a body drawn as another mesh for one texture variant: the hero's clothes of the shared naked body
    require(index.bodyOf("Hum_Body_Naked0.ASC",8)=="HUM_BODY_TEST" && index.bodyOf("hum_body_naked0",0).empty() &&
            index.bodyOf("HUM_BODY_BABE0",8).empty(),"a body's texture variant has its own mesh, the others keep the body");

    // (a) the same skeleton repeats the source
    const RenderRig* sameRig = index.rig("SAME");
    require(sameRig!=nullptr && sameRig->bones()==same.joints.size(),"the rig equal to the source loads");
    require(sameRig->fits(Skeleton(source.hierarchy(),nullptr,"SRC.MDH")),"the rig fits its source skeleton");
    require(!sameRig->fits(Skeleton(leg.hierarchy(),nullptr,"LEG.MDH")),"the rig does not fit another skeleton");
    std::vector<Matrix4x4> out(Resources::MAX_NUM_SKELETAL_NODES);
    require(!sameRig->solve(source.world.data(),source.world.size()-1,out.data()),"too few source matrices are refused");
    double worst = 0;
    for(int n=0; n<200; ++n) {
      const auto w = source.randomPose(180,randomObject());
      require(sameRig->solve(w.data(),w.size(),out.data()),"the pose is solved");
      for(size_t i=0; i<w.size(); ++i)
        worst = std::max(worst,maxDiff(out[i],w[i]));
      }
    require(worst<=1e-4,"the same skeleton repeats the source within 1e-4: "+std::to_string(worst));

    // (e) a socket rides its bone: M_bone(t) * offset
    {
      const auto w = source.randomPose(90,randomObject());
      sameRig->solve(w.data(),w.size(),out.data());
      Matrix4x4 m, k;
      const size_t handNode = sameRig->skeleton().findNode("BIP01 L HAND");
      require(sameRig->socket("ZS_LEFTHAND",out.data(),m) && maxDiff(m,out[handNode]*offset)<=1e-5,
              "the socket is M_bone * offset");
      require(sameRig->socket(source.find("ZS_LEFTHAND"),out.data(),k) && maxDiff(k,m)==0,
              "the socket is found by the source node's index");
      require(!sameRig->socket("ZS_RIGHTHAND",out.data(),m) && !sameRig->socket(size_t(0),out.data(),m),
              "a node without a socket has none");
    }

    // (b, c) the leg: IK onto the ankle, out of reach - straight
    const RenderRig* legRig = index.rig("LEG");
    require(legRig!=nullptr && index.rigOfMesh("models/hum_body_test.asc")==legRig,"the leg rig loads, by its mesh too");
    require(index.meshTable().size()==1 && index.meshTable().count("HUM_BODY_TEST")==1 && index.rigNames().size()==19,
            "the table lists its rigs and meshes");
    // a bone's Gothic node: its source, else its parent's, else the source's root
    require(legRig->sourceOf(leg.find("ball_l"))==source.find("BIP01 L TOE0") &&
            legRig->sourceOf(leg.find("pelvis"))==source.find("BIP01 PELVIS") &&
            legRig->sourceOf(leg.find("root"))==source.find("BIP01") && legRig->sourceOf(99)==size_t(-1),
            "a leg bone belongs to its source node");
    const size_t th = leg.find("thigh_l"), ca = leg.find("calf_l"), fo = leg.find("foot_l"), ba = leg.find("ball_l");
    const double L1 = distance(leg.joints[ca].at,leg.joints[th].at), L2 = distance(leg.joints[fo].at,leg.joints[ca].at);
    const size_t sThigh = source.find("BIP01 L THIGH");
    // the foot's own turn: R_source(t) * R_source_bind^T * R_bind (align 1)
    const Matrix4x4 footTurn = relative(source.world[sFoot],leg.world[fo]);
    int reached = 0, stretched = 0, poled = 0;
    for(int n=0; n<400; ++n) {
      auto w = n==0 ? source.pose(source.bindTurns(),Matrix4x4::mkIdentity()) : source.randomPose(70,randomObject());
      require(legRig->solve(w.data(),w.size(),out.data()),"the leg pose is solved");
      for(size_t i=0; i<leg.joints.size(); ++i)
        require(finite(out[i]),"no NaN in the leg, pose "+std::to_string(n));
      const Vec3 H = position(out[th]), K = position(out[ca]), F = position(out[fo]);
      const Vec3 T = apply(w[sFoot],ankle);
      const double reach = distance(T,H);
      const std::string at = ", pose "+std::to_string(n);
      require(std::abs(distance(K,H)-L1)<=1e-3 && std::abs(distance(F,K)-L2)<=1e-3,
              "the thigh and the calf keep their lengths"+at+": "+std::to_string(distance(K,H))+" "+std::to_string(distance(F,K)));
      // the bones point at the solved joints: the skin bends with them
      require(distance(apply(out[th],position(leg.local[ca])),K)<=1e-3 && distance(apply(out[ca],position(leg.local[fo])),F)<=1e-3,
              "the thigh and the calf turn onto the knee and the ankle"+at);
      require(maxDiff(linearOnly(out[fo]),linearOnly(w[sFoot])*footTurn)<=1e-4,"the foot keeps its turn"+at);
      require(distance(position(out[ba]),apply(out[fo],position(leg.local[ba])))<=1e-3,"the ball follows the foot"+at);
      if(reach<L1+L2-0.5 && reach>std::abs(L1-L2)+0.5) {
        ++reached;
        require(distance(F,T)<=0.01,"the foot stands on the target within 0.01 cm"+at+": "+std::to_string(distance(F,T)));
        // the knee's way: the model's front (+z) of the bind pose carried by Gothic's thigh turn (align 1)
        const Vec3 u = (T-H)*float(1.0/reach);
        const Vec3 front = apply(linearOnly(w[sThigh])*inverse(linearOnly(source.world[sThigh])),Vec3(0,0,1));
        const float along = u.x*front.x + u.y*front.y + u.z*front.z;
        const Vec3 side = front-u*along, knee = K-H;
        if(length(side)>0.2) {
          ++poled;
          const double off = length(knee-u*float(u.x*knee.x + u.y*knee.y + u.z*knee.z));
          require(side.x*knee.x + side.y*knee.y + side.z*knee.z>=0.999*length(side)*off,
                  "the knee bends towards the thigh's front"+at);
          }
        }
      else if(reach>L1+L2) {
        ++stretched;
        require(angle(K-H,F-K)<=0.05,"out of reach the leg is straight"+at+": "+std::to_string(angle(K-H,F-K)));
        require(angle(F-H,T-H)<=0.05,"out of reach the leg points at the target"+at);
        }
      }
    require(reached>=50 && poled>=50 && stretched>=20,"the poses cover reach and stretch: "+std::to_string(reached)+" "+
            std::to_string(poled)+" "+std::to_string(stretched));
    require(distance(apply(source.world[sFoot],ankle),position(leg.world[th]))>L1+L2,"the bind pose is out of reach");

    // (g) lift: the pelvis rises by 0.04 of its height over the ankle target; soft: the last 1 cm of reach come slowly
    const RenderRig* liftRig = index.rig("LIFT");
    require(liftRig!=nullptr,"the lifted leg rig loads");
    {
      const size_t pe = leg.find("pelvis");
      std::vector<Matrix4x4> lifted(Resources::MAX_NUM_SKELETAL_NODES);
      int soft = 0, hard = 0;
      for(int n=0; n<400; ++n) {
        const auto w = source.randomPose(70,randomObject());
        require(legRig->solve(w.data(),w.size(),out.data()) && liftRig->solve(w.data(),w.size(),lifted.data()),
                "the lifted pose is solved");
        const std::string at = ", pose "+std::to_string(n);
        const Vec3   P = position(out[pe]), Q = position(lifted[pe]);
        const double low  = std::min(double(P.y),double(apply(w[sFoot],ankle).y));
        const double rise = 0.04*(P.y-low);
        require(std::abs(Q.y-P.y-rise)<=1e-3 && std::abs(Q.x-P.x)<=1e-4 && std::abs(Q.z-P.z)<=1e-4,
                "the pelvis rises by the share of its height over the ankle"+at+": "+std::to_string(Q.y-P.y)+" not "+
                std::to_string(rise));
        const Vec3   H = position(lifted[th]), K = position(lifted[ca]), F = position(lifted[fo]);
        const Vec3   T = apply(w[sFoot],ankle);
        const double reach = distance(T,H), near = L1+L2-1.0;
        require(std::abs(distance(K,H)-L1)<=1e-3 && std::abs(distance(F,K)-L2)<=1e-3,"soft IK keeps the lengths"+at);
        if(reach<near-0.01 && reach>std::abs(L1-L2)+0.5) {
          ++hard;
          require(distance(F,T)<=0.01,"short of the soft zone the foot stands on the target"+at);
          }
        else if(reach>near+0.01) {
          ++soft;
          const double want = near + 1.0*(1.0-std::exp(-(reach-near)/1.0));
          require(std::abs(distance(F,H)-want)<=2e-3 && angle(F-H,T-H)<=0.05,
                  "in the soft zone the foot falls short along the target's line"+at+": "+std::to_string(distance(F,H))+
                  " not "+std::to_string(want));
          }
        }
      require(soft>=20 && hard>=50,"the lifted poses cover both zones: "+std::to_string(soft)+" "+std::to_string(hard));
    }

    // (d) the finger's bend over the phalanges: 60 degrees of FINGER0 against the hand -> 60, 54, 42
    const RenderRig* handRig = index.rig("HAND");
    require(handRig!=nullptr,"the hand rig loads");
    require(handRig->sourceOf(hand.find("middle_03_l"))==source.find("BIP01 L HAND"),
            "a phalanx without a source belongs to the hand's");
    for(int n=0; n<20; ++n) {
      auto turns = source.bindTurns();
      turns[source.find("BIP01 L HAND")]    = turn(randomAxis(),uniform(-90,90));
      turns[source.find("BIP01 L FINGER0")] = turn(randomAxis(),60);
      const auto w = source.pose(turns,randomObject());
      require(handRig->solve(w.data(),w.size(),out.data()),"the hand pose is solved");
      const double want[3] = {60, 54, 42};
      for(const char* f:{"index","middle"})
        for(size_t j=0; j<3; ++j) {
          const size_t c = hand.find(std::string(f)+"_0"+std::to_string(j+1)+"_l");
          const size_t p = size_t(hand.joints[c].parent);
          const double got = turnAngle(relative(out[p],out[c]),relative(hand.world[p],hand.world[c]));
          require(std::abs(got-want[j])<=0.01,std::string(f)+" phalanx "+std::to_string(j+1)+" turns "+
                  std::to_string(got)+" against its parent, not "+std::to_string(want[j]));
          }
      }

    // more finger records than one hand has: every phalanx takes the bend of its own record, whole at share 1
    {
      const std::vector<std::pair<std::string,std::string>> pairs = {
        {"BIP01 L HAND","BIP01 L FINGER0"},{"BIP01 L UPPERARM","BIP01 L HAND"},{"BIP01 SPINE","BIP01 L UPPERARM"},
        {"BIP01 L THIGH","BIP01 L CALF"},{"BIP01 L CALF","BIP01 L FOOT"},{"BIP01 L FOOT","BIP01 L TOE0"}};
      RenderRigSpec spec;
      spec.name       = "FINGERS";
      spec.skeleton   = "HAND.MDH";
      spec.source     = "SRC.MDH";
      spec.rootBone   = "hand_l";
      spec.rootSource = "BIP01 L HAND";
      spec.bones.push_back({"hand_l","BIP01 L HAND",IkMath::Quat()});
      for(size_t i=0; i<pairs.size(); ++i)
        spec.fingers.push_back({pairs[i].first,pairs[i].second,{{hand.joints[i+1].name}},{1.f}});
      const auto rig = RenderRig::build(spec,hand.hierarchy(),source.hierarchy());
      auto transposed = [](Matrix4x4 m) {
        m = linearOnly(m);
        m.transpose();
        return m;
        };
      for(int n=0; n<50; ++n) {
        const auto w = source.randomPose(80,randomObject());
        require(rig->solve(w.data(),w.size(),out.data()),"the finger records are solved");
        for(size_t i=0; i<pairs.size(); ++i) {
          const size_t h = source.find(pairs[i].first), f = source.find(pairs[i].second);
          const Matrix4x4 bend = linearOnly(w[f])*transposed(source.world[f])*linearOnly(source.world[h])*transposed(w[h]);
          const Matrix4x4 want = bend*linearOnly(out[size_t(hand.joints[i+1].parent)]*hand.local[i+1]);
          require(maxDiff(linearOnly(out[i+1]),want)<=1e-4,"finger record "+std::to_string(i)+" bends its own bone, off by "+
                  std::to_string(maxDiff(linearOnly(out[i+1]),want)));
          }
        }
    }

    // the ankle's turn about the ball step by step is the turn by each angle
    for(int n=0; n<200; ++n) {
      const Vec3  u = randomAxis(), r(uniform(-20,20),uniform(-20,20),uniform(-20,20));
      const float a = uniform(-1,1), step = uniform(-0.2f,0.2f);
      IkMath::Sweep sweep(u,r,a,step);
      for(int j=0; j<9; ++j, sweep.next())
        require(distance(sweep.now(),IkMath::mul(IkMath::axisAngle(u,a+step*float(j)),r))<=1e-4,
                "step "+std::to_string(j)+" of the sweep is the turn by its angle");
      }

    // sockets by the source node: each on its bone, the first of two on one node, none elsewhere
    {
      RenderRigSpec spec;
      spec.name       = "SOCKETS";
      spec.skeleton   = "HAND.MDH";
      spec.source     = "SRC.MDH";
      spec.rootBone   = "hand_l";
      spec.rootSource = "BIP01 L HAND";
      spec.bones.push_back({"hand_l","BIP01 L HAND",IkMath::Quat()});
      const Matrix4x4 offset2 = placed(Vec3(4,5,-6),turn(Vec3(0,1,0),70));
      spec.sockets.push_back({"ZS_LEFTHAND","index_02_l",offset});
      spec.sockets.push_back({"BIP01","middle_03_l",offset2});
      spec.sockets.push_back({"ZS_LEFTHAND","middle_01_l",offset2});
      const auto rig = RenderRig::build(spec,hand.hierarchy(),source.hierarchy());
      const auto w   = source.randomPose(80,randomObject());
      require(rig->solve(w.data(),w.size(),out.data()),"the socket rig is solved");
      for(size_t i=0; i<source.joints.size()+2; ++i) {
        const size_t node = i==source.joints.size()+1 ? size_t(-1) : i;
        const bool   zs   = node==source.find("ZS_LEFTHAND");
        const size_t b    = hand.find(zs ? "index_02_l" : "middle_03_l");
        const Matrix4x4& off = zs ? offset : offset2;
        Matrix4x4 m, bind;
        const bool has = rig->socket(node,out.data(),m), hasBind = rig->socketBind(node,bind);
        require(has==(zs || node==0) && hasBind==has,"a source node has a socket only if the rig gives it one: "+std::to_string(i));
        if(has)
          require(maxDiff(m,out[b]*off)<=1e-4 && maxDiff(bind,hand.world[b]*off)<=1e-4,
                  "the socket sits on its bone, the first one of the node wins: "+std::to_string(i));
        }
    }

    // (h) twist bones and the shoulder rhythm
    {
      const RenderRig* armRig  = index.rig("ARM");
      const RenderRig* flatRig = index.rig("ARM_FLAT");
      require(armRig!=nullptr && flatRig!=nullptr,"the arm rigs load");
      const size_t ch = arm.find("chest"), cl = arm.find("clav"), up = arm.find("upper"), ut = arm.find("upper_twist"),
                   fo = arm.find("fore"), ft = arm.find("fore_twist"), ff = arm.find("fore_full"), ha = arm.find("hand");
      auto rot = [](const Matrix4x4& m) { return IkMath::rotationOf(m); };
      // the twist of `rel` (a turn in some frame) about unit `axis` of that frame, degrees; and the angle of a turn
      auto twistAbout = [](const IkMath::Mat3& rel, const Vec3& axis) {
        IkMath::Quat q = IkMath::toQuat(rel);
        if(q.w<0)
          q = {-q.w,-q.x,-q.y,-q.z};
        return 2.0*std::atan2(double(q.x*axis.x + q.y*axis.y + q.z*axis.z),double(q.w))*180.0/Pi;
        };
      auto turnOf = [](const IkMath::Mat3& r) {
        return std::acos(std::clamp((double(r.m[0][0])+r.m[1][1]+r.m[2][2]-1.0)/2.0,-1.0,1.0))*180.0/Pi;
        };
      // a bone's turn against another from the bind pose, in the other's frame
      auto against = [&](const std::vector<Matrix4x4>& o, size_t of, size_t x) {
        return IkMath::mul(IkMath::mul(IkMath::transpose(rot(o[x])),rot(o[of])),
                           IkMath::transpose(IkMath::mul(IkMath::transpose(rot(arm.world[x])),rot(arm.world[of]))));
        };
      auto axisIn = [&](size_t frame, size_t from, size_t to) {
        const Vec3 d = position(arm.world[to])-position(arm.world[from]);
        return IkMath::normalize(IkMath::mul(IkMath::transpose(rot(arm.world[frame])),d));
        };
      std::vector<Matrix4x4> o(Resources::MAX_NUM_SKELETAL_NODES), f(Resources::MAX_NUM_SKELETAL_NODES);
      require(armRig->solve(source.world.data(),source.world.size(),o.data()),"the arm's bind pose is solved");
      for(size_t i:{ut,ft,ff})
        require(maxDiff(relative(o[size_t(arm.joints[i].parent)],o[i]),linearOnly(arm.local[i]))<=1e-4,
                "in the bind pose a twist bone sits as bound: "+arm.joints[i].name);
      int raised = 0;
      for(int n=0; n<400; ++n) {
        const auto w = source.randomPose(120,randomObject());
        require(armRig->solve(w.data(),w.size(),o.data()) && flatRig->solve(w.data(),w.size(),f.data()),
                "the arm pose is solved");
        const std::string at = ", pose "+std::to_string(n);
        // a twist bone turns against its parent only about the parent's axis
        for(size_t i:{ut,ft,ff}) {
          const size_t p = size_t(arm.joints[i].parent);
          const auto   r = against(o,i,p);
          const Vec3   a = axisIn(p,p,i==ut ? fo : ha);
          require(std::abs(std::abs(twistAbout(r,a))-turnOf(r))<=0.05,"a twist bone turns about its parent's axis"+at);
          }
        // share 1: the full twist of the hand against the forearm; 0.5: half of it; -1: none of the upper arm's
        const Vec3   aFore = axisIn(fo,fo,ha);
        const double hand  = twistAbout(against(o,ha,fo),aFore);
        require(std::abs(twistAbout(against(o,ff,fo),aFore)-hand)<=0.05,"share 1 takes the hand's whole twist"+at);
        require(std::abs(twistAbout(against(o,ft,fo),aFore)-0.5*hand)<=0.05,"share 0.5 takes half of it"+at);
        const Vec3 aUpper = axisIn(cl,up,fo);
        require(std::abs(twistAbout(against(o,ut,cl),aUpper))<=0.05,
                "share -1 takes the upper arm's twist off: "+std::to_string(twistAbout(against(o,ut,cl),aUpper))+at);
        // the rhythm: the clavicle turns further towards the arm by 0.5 x (rise - 30), at most 40 degrees
        const Vec3 armDir = IkMath::normalize(position(f[fo])-position(f[up]));
        const Vec3 down   = IkMath::normalize(IkMath::mul(rot(f[ch]),IkMath::mul(IkMath::transpose(rot(arm.world[ch])),Vec3(0,-1,0))));
        const Vec3 clavF  = IkMath::normalize(position(f[up])-position(f[cl]));
        const double rise = std::acos(std::clamp(double(IkMath::dot(armDir,down)),-1.0,1.0))*180.0/Pi;
        const double gap  = std::acos(std::clamp(double(IkMath::dot(clavF,armDir)),-1.0,1.0))*180.0/Pi;
        const double want = std::min({40.0,0.5*std::max(0.0,rise-30.0),gap});
        const double got  = turnOf(IkMath::mul(rot(o[cl]),IkMath::transpose(rot(f[cl]))));
        require(std::abs(got-want)<=0.05,"the clavicle turns by the rhythm: "+std::to_string(got)+" not "+
                std::to_string(want)+at);
        const Vec3 clavO = IkMath::normalize(position(o[up])-position(o[cl]));
        if(want>0.5) {
          ++raised;
          require(IkMath::dot(clavO,armDir)>IkMath::dot(clavF,armDir),"the clavicle turns towards the arm"+at);
          }
        require(maxDiff(linearOnly(o[up]),linearOnly(f[up]))<=1e-4,"the arm keeps its own turn"+at);
        require(distance(position(o[up]),apply(o[cl],position(arm.local[up])))<=1e-3,"the arm hangs on the clavicle"+at);
        }
      require(raised>=50,"the poses raise the arm: "+std::to_string(raised));
    }

    // (i) knees: the knees bend as Gothic's, a foot on the ground keeps its ball on Gothic's, one in the air takes
    // Gothic's turns, legs that do not carry leave the pelvis where it was
    {
      const RenderRig* kneesRig = index.rig("KNEES");
      const RenderRig* plainRig = index.rig("PLAIN2");
      require(kneesRig!=nullptr && plainRig!=nullptr,"the knee rigs load");
      std::vector<Matrix4x4> o(Resources::MAX_NUM_SKELETAL_NODES), p(Resources::MAX_NUM_SKELETAL_NODES);
      const Vec3 X(1,0,0);
      struct LegIds { size_t th, ca, fo, ba, sTh, sCa, sFo; };
      const LegIds legsIds[2] = {
        {body.find("thigh_l"),body.find("calf_l"),body.find("foot_l"),body.find("ball_l"),
         source2.find("BIP01 L THIGH"),source2.find("BIP01 L CALF"),source2.find("BIP01 L FOOT")},
        {body.find("thigh_r"),body.find("calf_r"),body.find("foot_r"),body.find("ball_r"),
         source2.find("BIP01 R THIGH"),source2.find("BIP01 R CALF"),source2.find("BIP01 R FOOT")}};
      auto relRot = [&](const std::vector<Matrix4x4>& w, size_t s) {
        return linearOnly(w[s])*inverse(linearOnly(source2.world[s]));
        };
      // our knee's flex with Gothic's turns (align 1) and as solved, degrees
      auto fkFlex = [&](const std::vector<Matrix4x4>& w, const LegIds& l) {
        const Vec3 a1 = apply(relRot(w,l.sTh),position(body.world[l.ca])-position(body.world[l.th]));
        const Vec3 a2 = apply(relRot(w,l.sCa),position(body.world[l.fo])-position(body.world[l.ca]));
        return angle(a1,a2);
        };
      auto flex = [&](const LegIds& l) {
        return angle(position(o[l.ca])-position(o[l.th]),position(o[l.fo])-position(o[l.ca]));
        };
      auto gothicBall = [&](const std::vector<Matrix4x4>& w, const LegIds& l) {
        return apply(w[l.sFo],apply(inverse(source2.world[l.sFo]),position(body.world[l.ba])));
        };
      auto check = [&](const std::vector<Matrix4x4>& w, const std::string& what, bool lAir, bool rAir) {
        require(kneesRig->solve(w.data(),w.size(),o.data()) && plainRig->solve(w.data(),w.size(),p.data()),what+" is solved");
        for(size_t n=0; n<2; ++n) {
          const auto& l = legsIds[n];
          const std::string side = n==0 ? " (left)" : " (right)";
          require(std::abs(flex(l)-fkFlex(w,l))<=0.2,what+": the knee bends as Gothic's"+side+": "+std::to_string(flex(l))+
                  " not "+std::to_string(fkFlex(w,l)));
          if(!(n==0 ? lAir : rAir))
            require(distance(position(o[l.ba]),gothicBall(w,l))<=0.05,what+": the ball stays on Gothic's"+side+": "+
                    std::to_string(distance(position(o[l.ba]),gothicBall(w,l))));
          else
            require(maxDiff(linearOnly(o[l.fo]),linearOnly(p[l.fo]))<=1e-4,what+": the foot in the air keeps Gothic's turn"+side);
          }
        const Vec3 a = position(o[body.find("pelvis")]), b = position(p[body.find("pelvis")]);
        require(std::abs(a.x-b.x)<=1e-3 && std::abs(a.z-b.z)<=1e-3 && std::abs(a.y-b.y)<=10.01,
                what+": the pelvis moves only up or down, by 10 cm at most");
        };
      const auto bindW = source2.pose(source2.bindTurns(),Matrix4x4::mkIdentity());
      // standing
      check(bindW,"standing",false,false);
      // a squat: the knees forward, the shins back, the feet flat again
      for(float deep:{20.f,45.f,70.f}) {
        auto w = bindW;
        for(const auto& l:legsIds) {
          bend(source2,w,l.sTh,X,-deep);
          bend(source2,w,l.sCa,X,2.f*deep);
          bend(source2,w,l.sFo,X,-deep);
          }
        check(w,"a squat of "+std::to_string(int(deep)),false,false);
        }
      // toe-off: the left heel up about the ball, the knee a little bent
      for(float heel:{10.f,25.f,40.f}) {
        auto w = bindW;
        const auto& l = legsIds[0];
        bend(source2,w,l.sTh,X,-10);
        bend(source2,w,l.sCa,X,15);
        const Vec3 ball = gothicBall(w,l);
        float sign = 1;
        {
          auto t = w;
          bendAbout(source2,t,l.sFo,ball,X,heel);
          sign = position(t[l.sFo]).y>position(w[l.sFo]).y ? 1.f : -1.f;
        }
        bendAbout(source2,w,l.sFo,ball,X,sign*heel);
        check(w,"toe-off, the heel up "+std::to_string(int(heel)),false,false);
        }
      // a step: the right leg up in the air, the left one standing
      {
        auto w = bindW;
        const auto& r = legsIds[1];
        bend(source2,w,r.sTh,X,-60);
        bend(source2,w,r.sCa,X,70);
        require(gothicBall(w,r).y-gothicBall(w,legsIds[0]).y>8.5f,"the step lifts the foot off the ground");
        check(w,"a step",false,true);
      }
      // lying: no leg carries, the pelvis stays where the plain rig puts it
      {
        const auto w = source2.pose(source2.bindTurns(),turn(X,-90));
        require(kneesRig->solve(w.data(),w.size(),o.data()) && plainRig->solve(w.data(),w.size(),p.data()),"lying is solved");
        require(distance(position(o[body.find("pelvis")]),position(p[body.find("pelvis")]))<=1e-3,
                "lying, the legs do not move the pelvis");
      }
      // any pose: finite, the legs keep their lengths
      for(int n=0; n<300; ++n) {
        const auto w = source2.randomPose(60,randomObject());
        require(kneesRig->solve(w.data(),w.size(),o.data()),"a random pose is solved");
        for(size_t i=0; i<body.joints.size(); ++i)
          require(finite(o[i]),"no NaN with knees, pose "+std::to_string(n));
        for(const auto& l:legsIds)
          require(std::abs(distance(position(o[l.ca]),position(o[l.th]))-distance(body.joints[l.ca].at,body.joints[l.th].at))<=1e-3 &&
                  std::abs(distance(position(o[l.fo]),position(o[l.ca]))-distance(body.joints[l.fo].at,body.joints[l.ca].at))<=1e-3,
                  "with knees the legs keep their lengths, pose "+std::to_string(n));
        }
    }

    // (k) heel: a leg that stands is heel on heel with Gothic's, rolls over its own ball, leaves the ground with a
    // high heel and is never straighter than Gothic's knee; the root's lift is kept between solves
    {
      const RenderRig* heelRig  = index.rig("HEEL");
      const RenderRig* plainRig = index.rig("PLAIN3");
      require(heelRig!=nullptr && plainRig!=nullptr,"the heel rigs load");
      std::vector<Matrix4x4> o(Resources::MAX_NUM_SKELETAL_NODES), p(Resources::MAX_NUM_SKELETAL_NODES);
      const Vec3 X(1,0,0);
      struct LegIds { size_t th, ca, fo, ba, sTh, sCa, sFo; };
      const LegIds legsIds[2] = {
        {body3.find("thigh_l"),body3.find("calf_l"),body3.find("foot_l"),body3.find("ball_l"),
         source2.find("BIP01 L THIGH"),source2.find("BIP01 L CALF"),source2.find("BIP01 L FOOT")},
        {body3.find("thigh_r"),body3.find("calf_r"),body3.find("foot_r"),body3.find("ball_r"),
         source2.find("BIP01 R THIGH"),source2.find("BIP01 R CALF"),source2.find("BIP01 R FOOT")}};
      const size_t pelvis = body3.find("pelvis");
      auto relRot = [&](const std::vector<Matrix4x4>& w, size_t s) {
        return linearOnly(w[s])*inverse(linearOnly(source2.world[s]));
        };
      auto fkFlex = [&](const std::vector<Matrix4x4>& w, const LegIds& l) {
        const Vec3 a1 = apply(relRot(w,l.sTh),position(body3.world[l.ca])-position(body3.world[l.th]));
        const Vec3 a2 = apply(relRot(w,l.sCa),position(body3.world[l.fo])-position(body3.world[l.ca]));
        return angle(a1,a2);
        };
      auto flex = [&](const LegIds& l) {
        return angle(position(o[l.ca])-position(o[l.th]),position(o[l.fo])-position(o[l.ca]));
        };
      // a bind point of ours carried by Gothic's foot
      auto carried = [&](const std::vector<Matrix4x4>& w, const LegIds& l, const Vec3& bindPoint) {
        return apply(w[l.sFo],apply(inverse(source2.world[l.sFo]),bindPoint));
        };
      const float back = position(body3.world[legsIds[0].fo]).z - position(source2.world[legsIds[0].sFo]).z;
      require(std::abs(back-4.f)<1e-4,"the short foot's ankle is 4 cm ahead of Gothic's");
      // our ankle and ball heel on heel with Gothic's foot as it is turned
      auto heelAnkle = [&](const std::vector<Matrix4x4>& w, const LegIds& l) {
        return carried(w,l,position(body3.world[l.fo])-Vec3(0,0,back));
        };
      auto heelBall = [&](const std::vector<Matrix4x4>& w, const LegIds& l) {
        return carried(w,l,position(body3.world[l.ba])-Vec3(0,0,back));
        };
      auto knees = [&](const std::vector<Matrix4x4>& w, const std::string& what) {
        for(const auto& l:legsIds)
          require(std::abs(flex(l)-fkFlex(w,l))<=0.2,what+": the knee bends as Gothic's: "+std::to_string(flex(l))+
                  " not "+std::to_string(fkFlex(w,l)));
        };
      // the foot's turn about its side axis, the sign that lifts the heel about the ball
      auto heelSign = [&](const std::vector<Matrix4x4>& w, const LegIds& l) {
        auto t = w;
        bendAbout(source2,t,l.sFo,carried(w,l,position(body3.world[l.ba])),X,5);
        return position(t[l.sFo]).y>position(w[l.sFo]).y ? 1.f : -1.f;
        };
      const auto bindW = source2.pose(source2.bindTurns(),Matrix4x4::mkIdentity());

      // standing: the ankle over Gothic's, the ball 4 cm short of where Gothic carries it
      require(heelRig->solve(bindW.data(),bindW.size(),o.data()),"standing on the heel is solved");
      knees(bindW,"standing on the heel");
      for(const auto& l:legsIds) {
        require(distance(position(o[l.fo]),heelAnkle(bindW,l))<=0.05,"standing: the ankle stands on Gothic's: "+
                std::to_string(distance(position(o[l.fo]),heelAnkle(bindW,l))));
        require(distance(position(o[l.ba]),heelBall(bindW,l))<=0.05,"standing: the ball is the foot's length from the heel");
        }
      const float standLift = position(o[pelvis]).y;

      // the toes up by 30 degrees on both feet: the foot turns about Gothic's ankle and takes no heel lift of its own
      {
        auto w = bindW;
        for(const auto& l:legsIds)
          bend(source2,w,l.sFo,X,-heelSign(bindW,l)*30);
        require(heelRig->solve(w.data(),w.size(),o.data()) && plainRig->solve(w.data(),w.size(),p.data()),"toes up is solved");
        knees(w,"toes up");
        for(const auto& l:legsIds) {
          require(distance(position(o[l.fo]),heelAnkle(w,l))<=0.05,"toes up: the ankle stays on Gothic's: "+
                  std::to_string(distance(position(o[l.fo]),heelAnkle(w,l))));
          require(maxDiff(linearOnly(o[l.fo]),linearOnly(p[l.fo]))<=1e-4,"toes up: the foot keeps Gothic's turn");
          }
      }
      // the heel up by 15 degrees about the ball on both feet: our ball stays where it stood, the foot turns further
      {
        auto w = bindW;
        for(const auto& l:legsIds)
          bendAbout(source2,w,l.sFo,carried(bindW,l,position(body3.world[l.ba])),X,heelSign(bindW,l)*15);
        require(heelRig->solve(w.data(),w.size(),o.data()) && plainRig->solve(w.data(),w.size(),p.data()),"heel up is solved");
        knees(w,"heel up");
        for(const auto& l:legsIds) {
          require(distance(position(o[l.ba]),heelBall(bindW,l))<=0.1,"heel up: the ball stays where it stood: "+
                  std::to_string(distance(position(o[l.ba]),heelBall(bindW,l))));
          const double lever = distance(position(w[l.sFo]),carried(w,l,position(body3.world[l.ba])))/
                               distance(position(body3.world[l.fo]),position(body3.world[l.ba]));
          const double want  = std::asin(lever*std::sin(15.0*Pi/180.0))*180.0/Pi - 15.0;
          require(want>2.0 && std::abs(turnAngle(o[l.fo],p[l.fo])-want)<=0.3,
                  "heel up: the shorter foot turns further for the same rise: "+std::to_string(turnAngle(o[l.fo],p[l.fo]))+
                  " not "+std::to_string(want));
          }
      }
      // the heel up by 60 degrees: the foot has left the ground, the leg takes Gothic's turns
      std::vector<Matrix4x4> highHeels;
      {
        auto w = bindW;
        for(const auto& l:legsIds)
          bendAbout(source2,w,l.sFo,carried(bindW,l,position(body3.world[l.ba])),X,heelSign(bindW,l)*60);
        highHeels = w;
        require(heelRig->solve(w.data(),w.size(),o.data()) && plainRig->solve(w.data(),w.size(),p.data()),"a high heel is solved");
        knees(w,"a high heel");
        for(const auto& l:legsIds)
          require(maxDiff(linearOnly(o[l.fo]),linearOnly(p[l.fo]))<=1e-4,"a high heel: the foot keeps Gothic's turn");
        require(std::abs(position(o[pelvis]).y-position(p[pelvis]).y)<=1e-3,"a high heel alone: no leg lifts the pelvis");
      }
      // a seat: with the thighs level the pelvis is held by something else - ball on ball, as without heel
      {
        auto w = bindW;
        for(const auto& l:legsIds) {
          bend(source2,w,l.sTh,X,-80);
          bend(source2,w,l.sCa,X,160);
          bend(source2,w,l.sFo,X,-80);
          }
        require(heelRig->solve(w.data(),w.size(),o.data()),"a seat is solved");
        knees(w,"a seat");
        for(const auto& l:legsIds)
          require(distance(position(o[l.ba]),carried(w,l,position(body3.world[l.ba])))<=0.05,
                  "a seat: the ball stays on Gothic's: "+
                  std::to_string(distance(position(o[l.ba]),carried(w,l,position(body3.world[l.ba])))));
      }
      // the memory: a solve without it and the first one with it are the same
      {
        RenderRig::Gait gait;
        require(heelRig->solve(bindW.data(),bindW.size(),o.data()) &&
                heelRig->solve(bindW.data(),bindW.size(),p.data(),RenderRig::Hands(),&gait,0.033f),"the first solve with a memory");
        for(size_t i=0; i<body3.joints.size(); ++i)
          require(maxDiff(o[i],p[i])<=1e-5,"the first solve with a memory is the solve without it");
        require(gait.valid && std::abs(gait.lift-(standLift-93.f))<=1e-3 && gait.plant[0]==1.f && gait.plant[1]==1.f,
                "the memory keeps the lift and the legs' shares: "+std::to_string(gait.lift));
        const float stand = gait.lift;
        // a lift above the legs' wish comes down over LiftTau; meanwhile the heels come up about the balls and the
        // knees are no straighter than Gothic's
        gait.lift = stand+6;
        require(heelRig->solve(bindW.data(),bindW.size(),o.data(),RenderRig::Hands(),&gait,0.08f),"a lift too high is solved");
        require(std::abs(gait.lift-(stand+6.f/std::exp(1.f)))<=0.05,"the lift follows over its time: "+std::to_string(gait.lift-stand));
        for(const auto& l:legsIds) {
          require(flex(l)>=fkFlex(bindW,l)-0.2,"a lift too high: the knee is no straighter than Gothic's: "+
                  std::to_string(flex(l))+" under "+std::to_string(fkFlex(bindW,l)));
          require(position(o[l.fo]).y-heelAnkle(bindW,l).y>1.0 && position(o[l.ba]).y-heelBall(bindW,l).y>-0.05,
                  "a lift too high: the heel comes up, the ball does not go under the ground");
          }
        // a lift under the legs' wish does not wait: a pelvis too low would bend the knees
        gait.lift = stand-6;
        require(heelRig->solve(bindW.data(),bindW.size(),o.data(),RenderRig::Hands(),&gait,0.001f),"a lift too low is solved");
        require(std::abs(gait.lift-stand)<=0.05,"a lift under what the standing legs need comes up at once: "+std::to_string(gait.lift-stand));
        // in the air with the legs down the lift holds; lying it goes to none
        gait.lift = stand+2;
        require(heelRig->solve(highHeels.data(),highHeels.size(),o.data(),RenderRig::Hands(),&gait,0.5f),"a flight is solved");
        require(std::abs(gait.lift-(stand+2))<=1e-3,"no foot on the ground, the legs down: the lift holds: "+std::to_string(gait.lift-stand));
        const auto lying = source2.pose(source2.bindTurns(),turn(X,-90));
        for(int n=0; n<30; ++n)
          require(heelRig->solve(lying.data(),lying.size(),o.data(),RenderRig::Hands(),&gait,0.033f),"lying is solved");
        require(std::abs(gait.lift)<=0.01,"lying, the lift goes to none: "+std::to_string(gait.lift));
        // a leg in the air keeps its share of the heel, one on the ground lets it go as the pose does
        require(gait.plant[0]<0.1f && gait.plant[1]<0.1f,"lying, the legs stop standing on their heels");
        // any pose: finite, the legs keep their lengths
        for(int n=0; n<300; ++n) {
          const auto w = source2.randomPose(60,randomObject());
          require(heelRig->solve(w.data(),w.size(),o.data(),RenderRig::Hands(),&gait,0.033f),"a random pose is solved");
          require(std::isfinite(gait.lift) && std::abs(gait.lift)<=10.01f,"the lift stays within 10 cm, pose "+std::to_string(n));
          for(size_t i=0; i<body3.joints.size(); ++i)
            require(finite(o[i]),"no NaN with the heel, pose "+std::to_string(n));
          for(const auto& l:legsIds)
            require(std::abs(distance(position(o[l.ca]),position(o[l.th]))-distance(body3.joints[l.ca].at,body3.joints[l.th].at))<=1e-3 &&
                    std::abs(distance(position(o[l.fo]),position(o[l.ca]))-distance(body3.joints[l.fo].at,body3.joints[l.ca].at))<=1e-3,
                    "with the heel the legs keep their lengths, pose "+std::to_string(n));
          }
      }
    }

    // (j) arms: without hands they are FK; `world` puts the wrists on Gothic's, `hold` the left one where Gothic holds
    // it against the right hand
    {
      const RenderRig* armsRig  = index.rig("ARMS2");
      const RenderRig* plainRig = index.rig("PLAIN2");
      require(armsRig!=nullptr,"the arms rig loads");
      std::vector<Matrix4x4> o(Resources::MAX_NUM_SKELETAL_NODES), p(Resources::MAX_NUM_SKELETAL_NODES);
      const size_t ul = body.find("upper_l"), ll = body.find("lower_l"), hl = body.find("hand_l"), fl = body.find("finger_l");
      const size_t ur = body.find("upper_r"), lr = body.find("lower_r"), hr = body.find("hand_r");
      const size_t gL = source2.find("BIP01 L HAND"), gR = source2.find("BIP01 R HAND");
      const double l1 = distance(body.joints[ll].at,body.joints[ul].at), l2 = distance(body.joints[hl].at,body.joints[ll].at);
      int worldReached = 0, held = 0;
      for(int n=0; n<300; ++n) {
        const auto w = source2.randomPose(50,randomObject());
        const std::string at = ", pose "+std::to_string(n);
        require(armsRig->solve(w.data(),w.size(),o.data()) && plainRig->solve(w.data(),w.size(),p.data()),"arms are solved"+at);
        for(size_t i=0; i<body.joints.size(); ++i)
          require(maxDiff(o[i],p[i])<=1e-4,"without hands the arms are as the other bones"+at);

        require(armsRig->solve(w.data(),w.size(),o.data(),RenderRig::Hands{0,{1,1}}),"world hands are solved"+at);
        for(const auto& [u,lo,h,g]:std::vector<std::array<size_t,4>>{{ul,ll,hl,gL},{ur,lr,hr,gR}}) {
          require(std::abs(distance(position(o[lo]),position(o[u]))-l1)<=1e-3 &&
                  std::abs(distance(position(o[h]),position(o[lo]))-l2)<=1e-3,"the arm keeps its lengths"+at);
          if(distance(position(w[g]),position(o[u]))<l1+l2-0.5) {
            ++worldReached;
            require(distance(position(o[h]),position(w[g]))<=0.01,"world: the wrist on Gothic's"+at);
            }
          require(maxDiff(linearOnly(o[h]),linearOnly(p[h]))<=1e-4,"the hand keeps its turn"+at);
          }
        require(distance(position(o[fl]),apply(o[hl],position(body.local[fl])))<=1e-3,"the finger follows the solved hand"+at);
        // per-arm world IK: left arm only leaves right arm on FK; right arm only leaves left arm on FK
        require(armsRig->solve(w.data(),w.size(),o.data(),RenderRig::Hands{0,{1,0}}),"left-only world hand is solved"+at);
        for(size_t i:{ur,lr,hr})
          require(maxDiff(o[i],p[i])<=1e-4,"world[0]=1,world[1]=0: right arm stays FK"+at);
        if(distance(position(w[gL]),position(o[ul]))<l1+l2-0.5)
          require(distance(position(o[hl]),position(w[gL]))<=0.01,"world[0]=1: left wrist on Gothic's"+at);
        require(armsRig->solve(w.data(),w.size(),o.data(),RenderRig::Hands{0,{0,1}}),"right-only world hand is solved"+at);
        for(size_t i:{ul,ll,hl})
          require(maxDiff(o[i],p[i])<=1e-4,"world[0]=0,world[1]=1: left arm stays FK"+at);
        if(distance(position(w[gR]),position(o[ur]))<l1+l2-0.5)
          require(distance(position(o[hr]),position(w[gR]))<=0.01,"world[1]=1: right wrist on Gothic's"+at);
        // a palm laid flat (Hands::openLeft): the finger lies in the hand as in the bind pose, whatever its source does
        // (through a quaternion in floats: a fifth of a degree of room);
        // the right hand's weight does not open the left one
        require(armsRig->solve(w.data(),w.size(),o.data(),RenderRig::Hands{0,{1,1},1,0}),"an open hand is solved"+at);
        const double openTurn = turnAngle(relative(o[hl],o[fl]),relative(body.world[hl],body.world[fl]));
        require(openTurn<=0.2,"open: the finger as in the bind pose's hand"+at+": "+std::to_string(openTurn));
        require(armsRig->solve(w.data(),w.size(),o.data(),RenderRig::Hands{0,{1,1},0,1}) &&
                plainRig->solve(w.data(),w.size(),p.data()),"the other hand's weight is solved"+at);
        require(maxDiff(linearOnly(o[fl]),linearOnly(p[fl]))<=1e-4,"open right: the left finger as the other bones"+at);

        require(armsRig->solve(w.data(),w.size(),o.data(),RenderRig::Hands{1,{0,0}}),"held hands are solved"+at);
        for(size_t i:{ur,lr,hr})
          require(maxDiff(o[i],p[i])<=1e-4,"hold: the right arm as the other bones"+at);
        // the left wrist in the right hand's frame, ours turned back to Gothic's axes, against Gothic's
        const Matrix4x4 frame = linearOnly(o[hr])*inverse(linearOnly(body.world[hr]))*linearOnly(source2.world[gR]);
        const Vec3 ours   = apply(inverse(frame),position(o[hl])-position(o[hr]));
        const Vec3 gothic = apply(inverse(linearOnly(w[gR])),position(w[gL])-position(w[gR]));
        const Vec3 want   = position(o[hr]) + apply(frame,gothic);
        if(distance(want,position(o[ul]))<l1+l2-0.5) {
          ++held;
          require(distance(ours,gothic)<=0.01,"hold: the left wrist where Gothic holds it"+at+": "+std::to_string(distance(ours,gothic)));
          }
        }
      require(worldReached>=200 && held>=100,"the arm poses reach: "+std::to_string(worldReached)+" "+std::to_string(held));
    }

    // (f) each broken rig is left out with its reason, once
    const std::map<std::string,std::string> broken = {
      {"BAD_BONE",   "bone \"knee_l\" is not in skeleton \"LEG.MDH\""},
      {"BAD_SOURCE", "source \"BIP01 R THIGH\" is not in skeleton \"SRC.MDH\""},
      {"BAD_BIG",    std::to_string(Resources::MAX_NUM_SKELETAL_NODES+1)+" bones in \"BIG.MDH\", more than "+
                     std::to_string(Resources::MAX_NUM_SKELETAL_NODES)},
      {"BAD_RECORD", "no skeleton record \"NONE.MDH\""},
      {"BAD_TWIST",  "the twist bone \"fore\" has children"},
      {"BAD_RHYTHM", "the arm \"upper\" has no source"},
      {"BAD_KNEES",  "legs[0]: knees need the thigh \"thigh_l\" right under the root bone"},
      {"BAD_HOLDS",  "arms: \"finger_l\" is not the hand of an arm that holds nothing"},
      };
    for(const auto& [rig,why]:broken) {
      messages.clear();
      require(index.rig(rig)==nullptr && index.rig(rig)==nullptr,rig+" is refused");
      require(messages.size()==1 && contains(messages[0],"render rig "+rig+": ") && contains(messages[0],why),
              rig+" gives one message with its reason: "+(messages.empty() ? "none" : messages[0]));
      }
    require(index.rig("LEG")==legRig,"the good rigs stay");

    const std::map<std::string,std::string> files = {
      {R"({"format": "gothic-models", "version": 1, "rigs": {}})",          "render rigs: format must be \"gothic-render-rigs\""},
      {R"({"format": "gothic-render-rigs", "version": 2, "rigs": {}})",     "render rigs: version must be 1"},
      {R"({"format": "gothic-render-rigs", "version": 1, "rigs": {)",       "render rigs: invalid JSON"},
      {R"({"format": "gothic-render-rigs", "version": 1, "rigs": {"R": {"skeleton": "LEG.MDH", "source": "SRC.MDH",
           "bones": [{"name": "pelvis", "turn": [1,0,0,0]}], "root": {"bone": "pelvis", "source": "BIP01 PELVIS"}}}})",
                                                                            "render rig R: bones[0]: unknown field \"turn\""},
      {R"({"format": "gothic-render-rigs", "version": 1, "rigs": {"R": {"skeleton": "LEG.MDH", "source": "SRC.MDH",
           "bones": [{"name": "pelvis"}], "root": {"bone": "pelvis", "source": "BIP01 PELVIS"},
           "twists": [{"bone": "calf_l", "of": "foot_l", "against": "thigh_l", "axis": "foot_l", "share": 3}]}}})",
                                                                            "render rig R: twists[0]: share must be a number from -2 to 2"},
      {R"({"format": "gothic-render-rigs", "version": 1, "rigs": {"R": {"skeleton": "LEG.MDH", "source": "SRC.MDH",
           "bones": [{"name": "pelvis"}], "root": {"bone": "pelvis", "source": "BIP01 PELVIS"},
           "shoulders": [{"clavicle": "thigh_l", "arm": "calf_l", "elbow": "foot_l", "chest": "pelvis", "max": 100}]}}})",
                                                                            "render rig R: shoulders[0]: max must be a number from 0 to 90"},
      {R"({"format": "gothic-render-rigs", "version": 1, "rigs": {"R": {"skeleton": "LEG.MDH", "source": "SRC.MDH",
           "bones": [{"name": "pelvis"}], "root": {"bone": "pelvis", "source": "BIP01 PELVIS", "lift": 2}}}})",
                                                                            "render rig R: root: lift must be a number from 0 to 0.5"},
      {R"({"format": "gothic-render-rigs", "version": 1, "rigs": {"R": {"skeleton": "LEG.MDH", "source": "SRC.MDH",
           "bones": [{"name": "pelvis"}], "root": {"bone": "pelvis", "source": "BIP01 PELVIS"},
           "legs": [{"thigh": "thigh_l", "calf": "calf_l", "foot": "foot_l", "ball": "ball_l", "source_foot": "BIP01 L FOOT",
                     "source_knee": "BIP01 L CALF", "ankle": [0,0,0], "soft": -1}]}}})",
                                                                            "render rig R: legs[0]: soft must be a number from 0 to 20"},
      {R"({"format": "gothic-render-rigs", "version": 1, "rigs": {"R": {"skeleton": "LEG.MDH", "source": "SRC.MDH",
           "bones": [{"name": "pelvis"}], "root": {"bone": "pelvis", "source": "BIP01 PELVIS", "lift": 0.04, "knees": true}}}})",
                                                                            "render rig R: root: lift and knees exclude each other"},
      {R"({"format": "gothic-render-rigs", "version": 1, "rigs": {"R": {"skeleton": "LEG.MDH", "source": "SRC.MDH",
           "bones": [{"name": "pelvis"}], "root": {"bone": "pelvis", "source": "BIP01 PELVIS", "knees": 1}}}})",
                                                                            "render rig R: root: knees must be true or false"},
      {R"({"format": "gothic-render-rigs", "version": 1, "rigs": {"R": {"skeleton": "LEG.MDH", "source": "SRC.MDH",
           "bones": [{"name": "pelvis"}], "root": {"bone": "pelvis", "source": "BIP01 PELVIS", "knees": true, "heel": 1}}}})",
                                                                            "render rig R: root: heel must be true or false"},
      {R"({"format": "gothic-render-rigs", "version": 1, "rigs": {"R": {"skeleton": "LEG.MDH", "source": "SRC.MDH",
           "bones": [{"name": "pelvis"}], "root": {"bone": "pelvis", "source": "BIP01 PELVIS", "heel": true}}}})",
                                                                            "render rig R: root: heel needs knees"},
      {R"({"format": "gothic-render-rigs", "version": 1, "rigs": {"R": {"skeleton": "LEG.MDH", "source": "SRC.MDH",
           "bones": [{"name": "pelvis"}], "root": {"bone": "pelvis", "source": "BIP01 PELVIS"},
           "arms": [{"upper": "thigh_l", "lower": "calf_l", "hand": "foot_l", "source_hand": "BIP01 L FOOT", "soft": 30}]}}})",
                                                                            "render rig R: arms[0]: soft must be a number from 0 to 20"},
      };
    for(const auto& [text,why]:files) {
      messages.clear();
      index.parse(text);
      require(messages.size()==1 && contains(messages[0],why),"a broken file is refused: "+why+" / "+
              (messages.empty() ? "none" : messages[0]));
      require(index.size()==0 && index.rig("LEG")==nullptr,"a broken file loads no rig: "+why);
      }

    // without the file - as before
    messages.clear();
    index.read(std::filesystem::temp_directory_path()/"gothic-render-rig-test-none"/"render-rigs.json");
    require(messages.empty() && index.size()==0 && index.rig("LEG")==nullptr,"no file - no rigs and no messages");

    // (g) full 255-bone skeleton (UE5 Manny + twists + sockets + cape) builds and solves cleanly
    static_assert(Resources::MAX_NUM_SKELETAL_NODES == 255);
    {
      std::vector<Joint> maxJoints;
      maxJoints.reserve(Resources::MAX_NUM_SKELETAL_NODES);
      maxJoints.push_back({"pelvis", -1, {0, 100, 0}});
      for(int i=1; i<int(Resources::MAX_NUM_SKELETAL_NODES); ++i)
        maxJoints.push_back({"b"+std::to_string(i), i-1, {0, 100.f+float(i), 0}});
      const Skel maxSkel(maxJoints);

      RenderRigSpec maxSpec;
      maxSpec.name       = "MAX_255";
      maxSpec.skeleton   = "MAX_255.MDH";
      maxSpec.source     = "SRC.MDH";
      maxSpec.rootBone   = "pelvis";
      maxSpec.rootSource = "BIP01 PELVIS";
      maxSpec.bones.push_back({"pelvis", "BIP01 PELVIS", IkMath::Quat()});
      for(int i=1; i<int(Resources::MAX_NUM_SKELETAL_NODES); ++i)
        maxSpec.bones.push_back({"b"+std::to_string(i), "", IkMath::Quat()});
      auto maxRig = RenderRig::build(maxSpec, maxSkel.hierarchy(), source.hierarchy());
      require(maxRig!=nullptr && maxRig->bones()==Resources::MAX_NUM_SKELETAL_NODES,
              "255-bone rig must build cleanly");

      std::vector<Matrix4x4> outMax(Resources::MAX_NUM_SKELETAL_NODES);
      require(maxRig->solve(source.world.data(), source.world.size(), outMax.data()),
              "255-bone rig must solve");
      const Vec3 tip = position(outMax[Resources::MAX_NUM_SKELETAL_NODES - 1]);
      require(distance(tip, Vec3(0.f, 100.f + float(Resources::MAX_NUM_SKELETAL_NODES - 1), 0.f)) <= 1e-2,
              "255-bone rig last bone position matches bind chain");
    }

    // (h) dual-quaternion skinning palette encoding & exact GLSL vertex-origin-shifted DQS math
    {
      auto mulMat4x3 = [](const Matrix4x4& m, const Vec3& p) -> Vec3 {
        return {
          m.at(0,0)*p.x + m.at(1,0)*p.y + m.at(2,0)*p.z + m.at(3,0),
          m.at(0,1)*p.x + m.at(1,1)*p.y + m.at(2,1)*p.z + m.at(3,1),
          m.at(0,2)*p.x + m.at(1,2)*p.y + m.at(2,2)*p.z + m.at(3,2),
          };
        };
      struct Q4 { float x, y, z, w; };
      auto dqsDual = [](const Vec3& v, const Q4& q) -> Q4 {
        return {
          0.5f*(v.x*q.w + v.y*q.z - v.z*q.y),
          0.5f*(v.y*q.w + v.z*q.x - v.x*q.z),
          0.5f*(v.z*q.w + v.x*q.y - v.y*q.x),
          -0.5f*(v.x*q.x + v.y*q.y + v.z*q.z),
          };
        };
      auto dqsRotate = [](const Q4& q, const Vec3& v) -> Vec3 {
        const Vec3 qv(q.x, q.y, q.z);
        const Vec3 t = IkMath::cross(qv, v) + v*q.w;
        return v + IkMath::cross(qv, t)*2.f;
        };
      auto evalDqs = [&](const Matrix4x4 m[4], const Vec3 posLocal[4], const float w[4],
                         const Vec3& restNormal, Vec3& outNormal, bool& outUsedDqs) -> Vec3 {
        Vec3 t[4];
        for(int k=0; k<4; ++k)
          t[k] = mulMat4x3(m[k], posLocal[k]);
        const Q4 r0 = {m[0].at(0,3), m[0].at(1,3), m[0].at(2,3), m[0].at(3,3)};
        const float r0Len2 = r0.x*r0.x + r0.y*r0.y + r0.z*r0.z + r0.w*r0.w;
        if(r0Len2 <= 2.5f) {
          outUsedDqs = false;
          outNormal  = restNormal;
          return t[0]*w[0] + t[1]*w[1] + t[2]*w[2] + t[3]*w[3];
          }
        outUsedDqs = true;
        Q4 q[4];
        for(int k=0; k<4; ++k)
          q[k] = {0.5f*m[k].at(0,3), 0.5f*m[k].at(1,3), 0.5f*m[k].at(2,3), 0.5f*m[k].at(3,3)};
        if(w[0] >= 0.9999f) {
          outNormal = dqsRotate(q[0], restNormal);
          return t[0];
          }
        float ws[4] = {w[0], w[1], w[2], w[3]};
        for(int k=1; k<4; ++k)
          if(q[0].x*q[k].x + q[0].y*q[k].y + q[0].z*q[k].z + q[0].w*q[k].w < 0.f)
            ws[k] = -ws[k];
        Q4 qr = {0,0,0,0}, qd = {0,0,0,0};
        for(int k=0; k<4; ++k) {
          qr.x += q[k].x*ws[k]; qr.y += q[k].y*ws[k]; qr.z += q[k].z*ws[k]; qr.w += q[k].w*ws[k];
          if(k>0) {
            const Q4 dk = dqsDual(t[k]-t[0], q[k]);
            qd.x += dk.x*ws[k]; qd.y += dk.y*ws[k]; qd.z += dk.z*ws[k]; qd.w += dk.w*ws[k];
            }
          }
        const float qLen2 = qr.x*qr.x + qr.y*qr.y + qr.z*qr.z + qr.w*qr.w;
        const float invL2 = 1.f/qLen2;
        const float invL  = std::sqrt(invL2);
        const Q4 qNorm = {qr.x*invL, qr.y*invL, qr.z*invL, qr.w*invL};
        outNormal = dqsRotate(qNorm, restNormal);
        const Vec3 qrv(qr.x, qr.y, qr.z), qdv(qd.x, qd.y, qd.z);
        const Vec3 off = (qdv*qr.w - qrv*qd.w + IkMath::cross(qrv, qdv))*(2.f*invL2);
        return t[0] + off;
        };

      // Two-bone cylinder along +Y with random turned bind frames (assigned by Skel)
      const std::vector<Joint> dqsJoints = {
        {"base", -1, {0,  0, 0}},
        {"tip",   0, {0, 30, 0}},
        };
      const Skel dqsSkel(dqsJoints);
      RenderRigSpec dqsSpec;
      dqsSpec.name       = "DQS_TEST";
      dqsSpec.skeleton   = "DQS.MDH";
      dqsSpec.source     = "SRC.MDH";
      dqsSpec.rootBone   = "base";
      dqsSpec.rootSource = "BIP01 PELVIS";
      dqsSpec.bones.push_back({"base", "BIP01 PELVIS", IkMath::Quat()});
      dqsSpec.bones.push_back({"tip",  "",             IkMath::Quat()});
      auto dqsRig = RenderRig::build(dqsSpec, dqsSkel.hierarchy(), source.hierarchy());
      require(dqsRig!=nullptr, "DQS test rig builds");

      // 1) Pure 150-deg twist about +Y at 10 km from world origin: DQS preserves exact cylinder radius (10.0 cm),
      //    whereas LBS collapses to 10 * cos(75 deg) = 2.59 cm (74% candy-wrapper shrinkage!).
      const Vec3 worldFar(1000000.f, 50000.f, -800000.f);
      const Vec3 pRest(10.f, 15.f, 0.f);
      const Vec3 nRest(1.f, 0.f, 0.f);
      const Matrix4x4 invBind0 = inverse(dqsSkel.world[0]);
      const Matrix4x4 invBind1 = inverse(dqsSkel.world[1]);
      const Vec3 pLocal[4] = {apply(invBind0, pRest), apply(invBind1, pRest), Vec3(), Vec3()};
      const float w50[4] = {0.5f, 0.5f, 0.f, 0.f};

      Matrix4x4 pose[2], gpu[2];
      pose[0] = placed(worldFar + position(dqsSkel.world[0]), dqsSkel.world[0]);
      pose[1] = placed(worldFar + position(dqsSkel.world[1]), turn({0,1,0}, 150.f) * dqsSkel.world[1]);
      dqsRig->encodeDqsPalette(pose, 2, gpu);

      // Verify sentinel row-3 norm == 4.0 and clean affine fallback when row 3 == (0,0,0,1)
      for(int i=0; i<2; ++i) {
        const float r2 = gpu[i].at(0,3)*gpu[i].at(0,3) + gpu[i].at(1,3)*gpu[i].at(1,3) +
                         gpu[i].at(2,3)*gpu[i].at(2,3) + gpu[i].at(3,3)*gpu[i].at(3,3);
        require(std::abs(r2 - 4.f) < 1e-4f, "encoded DQS row3 has squared norm 4");
        }
      Matrix4x4 m4[4] = {gpu[0], gpu[1], gpu[0], gpu[0]};
      Vec3 nOut;
      bool usedDqs = false;
      const Vec3 pOut = evalDqs(m4, pLocal, w50, nRest, nOut, usedDqs);
      require(usedDqs, "encoded palette triggers DQS path");
      const Vec3 rel = pOut - worldFar;
      const double radius = std::sqrt(double(rel.x)*rel.x + double(rel.z)*rel.z);
      require(std::abs(radius - 10.0) < 0.25,
              "DQS preserves radius at 150-deg twist 10 km from origin (got r=" + std::to_string(radius) +
              ", rel=(" + std::to_string(rel.x) + "," + std::to_string(rel.y) + "," + std::to_string(rel.z) + "))");
      require(std::abs(rel.y - 15.0) < 0.25,
              "DQS preserves axial height during pure twist (got y=" + std::to_string(rel.y) + ")");

      // High-precision check at 500 m (typical Khorinis world range): < 0.1 mm error
      const Vec3 worldMid(50000.f, 2000.f, -40000.f);
      Matrix4x4 poseMid[2], gpuMid[2];
      poseMid[0] = placed(worldMid + position(dqsSkel.world[0]), dqsSkel.world[0]);
      poseMid[1] = placed(worldMid + position(dqsSkel.world[1]), turn({0,1,0}, 150.f) * dqsSkel.world[1]);
      dqsRig->encodeDqsPalette(poseMid, 2, gpuMid);
      Matrix4x4 m4Mid[4] = {gpuMid[0], gpuMid[1], gpuMid[0], gpuMid[0]};
      Vec3 nMid;
      bool usedMid = false;
      const Vec3 pMid = evalDqs(m4Mid, pLocal, w50, nRest, nMid, usedMid);
      const Vec3 relMid = pMid - worldMid;
      const double radMid = std::sqrt(double(relMid.x)*relMid.x + double(relMid.z)*relMid.z);
      require(usedMid && std::abs(radMid - 10.0) < 1e-2 && std::abs(relMid.y - 15.0) < 1e-2,
              "DQS preserves exact radius at 150-deg twist at 500 m (got r=" + std::to_string(radMid) + ")");
      const Vec3 expectedN = apply(turn({0,1,0}, 75.f), nRest);
      require(distance(nMid, expectedN) < 1e-3,
              "DQS rotates normal by half the twist angle (got (" + std::to_string(nMid.x) + "," +
              std::to_string(nMid.y) + "," + std::to_string(nMid.z) + "), expected (" +
              std::to_string(expectedN.x) + "," + std::to_string(expectedN.y) + "," +
              std::to_string(expectedN.z) + "))");

      // 2) Antipodal quaternion continuity: flipping row 3 sign of bone 1 must give the exact same position & normal
      Matrix4x4 gpuFlipped = gpu[1];
      for(int c=0; c<4; ++c)
        gpuFlipped.set(c, 3, -gpuFlipped.at(c, 3));
      Matrix4x4 m4Flip[4] = {gpu[0], gpuFlipped, gpu[0], gpu[0]};
      Vec3 nOutFlip;
      bool usedFlip = false;
      const Vec3 pOutFlip = evalDqs(m4Flip, pLocal, w50, nRest, nOutFlip, usedFlip);
      require(usedFlip && distance(pOutFlip, pOut) < 1e-3 && distance(nOutFlip, nOut) < 1e-4,
              "DQS antipodal sign flip produces identical position and normal");

      // 3) Unencoded affine palette (row 3 = 0,0,0,1) falls back cleanly to classic LBS
      Matrix4x4 m4Lbs[4] = {pose[0], pose[1], pose[0], pose[0]};
      Vec3 nLbs;
      bool usedLbsDqs = true;
      const Vec3 pLbs = evalDqs(m4Lbs, pLocal, w50, nRest, nLbs, usedLbsDqs);
      require(!usedLbsDqs, "unencoded affine matrices fall back to LBS");
      const Vec3 relLbs = pLbs - worldFar;
      const double radLbs = std::sqrt(double(relLbs.x)*relLbs.x + double(relLbs.z)*relLbs.z);
      require(radLbs < 3.0, "LBS fallback exhibits expected linear midpoint on 150-deg twist");

      // 4) Uniform NPC scale (1.2x) is preserved identically by vertex-origin-shifted DQS
      Matrix4x4 scaleM;
      scaleM.identity();
      scaleM.scale(1.2f, 1.2f, 1.2f);
      Matrix4x4 poseScaled[2] = {scaleM * dqsSkel.world[0], scaleM * turn({0,1,0}, 90.f) * dqsSkel.world[1]};
      Matrix4x4 gpuScaled[2];
      dqsRig->encodeDqsPalette(poseScaled, 2, gpuScaled);
      Matrix4x4 m4Scaled[4] = {gpuScaled[0], gpuScaled[1], gpuScaled[0], gpuScaled[0]};
      Vec3 nScaled;
      bool usedScaled = false;
      const Vec3 pScaled = evalDqs(m4Scaled, pLocal, w50, nRest, nScaled, usedScaled);
      const double radScaled = std::sqrt(double(pScaled.x)*pScaled.x + double(pScaled.z)*pScaled.z);
      require(usedScaled && std::abs(radScaled - 12.0) < 1e-2 && std::abs(pScaled.y - 18.0) < 1e-2,
              "DQS preserves uniform NPC scale on blended joints");

      // 5) Every matrix against the plain Gram-Schmidt: turned, scaled, skewed a little or a lot, flat
      for(int n=0; n<3000; ++n) {
        Matrix4x4 m = turn(randomAxis(),uniform(-180,180));
        if(n%3!=0) {
          const float size = n%2 ? 1.2f : 0.3f;
          m.scale(size,size,size);
          }
        if(n%5==1)
          m.scale(1.f,uniform(0.5f,2.f),1.f);
        if(n%4==1) {  // the second column leans onto the first
          const float lean = std::pow(10.f,uniform(-7.f,0.f));
          for(int r=0; r<3; ++r)
            m.set(1,r,m.at(1,r)+m.at(0,r)*lean);
          }
        const bool flat = n%50==0;  // a column lost, or a bone scaled away: no turn
        if(flat)
          for(int r=0; r<3; ++r) {
            const int lost = (n/50)%4;
            if(lost==0 || lost==2)
              m.set(0,r,0);
            if(lost==1 || lost==2)
              m.set(1,r,0);
            if(lost==3)
              for(int c=0; c<3; ++c)
                m.set(c,r,m.at(c,r)*1e-5f);
            }
        Matrix4x4 in[2] = {m,m}, enc[2];
        dqsRig->encodeDqsPalette(in,2,enc);
        for(size_t b=0; b<2; ++b) {
          IkMath::Quat want;
          if(!flat) {
            const Vec3 c0 = IkMath::normalize(Vec3(m.at(0,0),m.at(0,1),m.at(0,2)));
            const Vec3 r1 = Vec3(m.at(1,0),m.at(1,1),m.at(1,2));
            const Vec3 c1 = IkMath::normalize(r1-c0*IkMath::dot(c0,r1));
            want = IkMath::toQuat(IkMath::mul(IkMath::fromColumns(c0,c1,IkMath::cross(c0,c1)),
                                              IkMath::transpose(IkMath::rotationOf(dqsSkel.world[b]))));
            }
          const float sign = want.w<0 ? -2.f : 2.f;
          const float got[4] = {enc[b].at(0,3),enc[b].at(1,3),enc[b].at(2,3),enc[b].at(3,3)};
          const float ref[4] = {want.x*sign,want.y*sign,want.z*sign,want.w*sign};
          double plus = 0, minus = 0;  // near a half turn both signs are the same turn
          for(int c=0; c<4; ++c) {
            plus  = std::max(plus, std::abs(double(got[c])-ref[c]));
            minus = std::max(minus,std::abs(double(got[c])+ref[c]));
            }
          require(std::min(plus,minus)<=4e-5 && got[3]>=0,
                  "the encoded turn is the Gram-Schmidt one, matrix "+std::to_string(n)+": off by "+
                  std::to_string(std::min(plus,minus)));
          Matrix4x4 rest = enc[b];
          for(int c=0; c<4; ++c)
            rest.set(c,3,m.at(c,3));
          require(maxDiff(rest,m)==0,"the encoding leaves the matrix itself alone");
          }
        }

      // 6) In-place aliasing (out == pose) produces identical DQS palette to out-of-place
      {
        Matrix4x4 inPlace[2] = {pose[0], pose[1]};
        dqsRig->encodeDqsPalette(inPlace, 2, inPlace);
        for(size_t b=0; b<2; ++b)
          require(maxDiff(inPlace[b], gpu[b])==0, "encodeDqsPalette supports in-place aliasing");
      }

      // 7) Reflected bind frame (det < 0) falls back from bindQuatInv to Mat3 cleanly with exact parity
      {
        asset::ModelHierarchy reflH = dqsSkel.hierarchy();
        Matrix4x4 m1 = dqsSkel.local[1];
        m1.scale(-1.f, 1.f, 1.f);
        std::memcpy(static_cast<void*>(&reflH.nodes[1].transform), static_cast<const void*>(&m1), sizeof(m1));
        RenderRigSpec reflSpec = dqsSpec;
        reflSpec.name = "DQS_REFL";
        auto reflRig = RenderRig::build(reflSpec, reflH, source.hierarchy());
        require(reflRig!=nullptr, "reflected bind frame rig must build");
        Matrix4x4 encRefl[2];
        reflRig->encodeDqsPalette(pose, 2, encRefl);
        const Matrix4x4 reflWorld[2] = {dqsSkel.world[0], dqsSkel.world[0] * m1};
        for(size_t b=0; b<2; ++b) {
          const Vec3 c0 = IkMath::normalize(Vec3(pose[b].at(0,0), pose[b].at(0,1), pose[b].at(0,2)));
          const Vec3 r1(pose[b].at(1,0), pose[b].at(1,1), pose[b].at(1,2));
          const Vec3 c1 = IkMath::normalize(r1 - c0*IkMath::dot(c0, r1));
          IkMath::Quat want = IkMath::toQuat(IkMath::mul(IkMath::fromColumns(c0, c1, IkMath::cross(c0, c1)),
                                                         IkMath::transpose(IkMath::rotationOf(reflWorld[b]))));
          const float len = std::sqrt(want.w*want.w + want.x*want.x + want.y*want.y + want.z*want.z);
          if(len > IkMath::Eps) {
            const float inv = (want.w < 0.f ? -2.f : 2.f) / len;
            want = {want.w*inv, want.x*inv, want.y*inv, want.z*inv};
            } else {
            want = {2.f, 0.f, 0.f, 0.f};
            }
          const float got[4] = {encRefl[b].at(0,3), encRefl[b].at(1,3), encRefl[b].at(2,3), encRefl[b].at(3,3)};
          const float ref[4] = {want.x, want.y, want.z, want.w};
          double plus = 0, minus = 0;
          for(int c=0; c<4; ++c) {
            plus  = std::max(plus,  std::abs(double(got[c]) - ref[c]));
            minus = std::max(minus, std::abs(double(got[c]) + ref[c]));
            }
          require(std::min(plus, minus) <= 4e-5 && got[3] >= 0.f,
                  "reflected bind frame DQS fallback matches Gram-Schmidt Mat3 reference");
          }
      }

      // 8) Sheared bind frame (det > 0.5 but non-orthogonal) must also retain Mat3 fallback cleanly
      {
        asset::ModelHierarchy shearH = dqsSkel.hierarchy();
        Matrix4x4 m0 = Matrix4x4::mkIdentity();
        Matrix4x4 m1 = Matrix4x4::mkIdentity();
        m1.set(1, 0, 1.f); // linear [[1,1,0],[0,1,0],[0,0,1]], det(rotationOf) ~ 0.707
        m1.set(3, 1, 30.f);
        std::memcpy(static_cast<void*>(&shearH.nodes[0].transform), static_cast<const void*>(&m0), sizeof(m0));
        std::memcpy(static_cast<void*>(&shearH.nodes[1].transform), static_cast<const void*>(&m1), sizeof(m1));
        RenderRigSpec shearSpec = dqsSpec;
        shearSpec.name = "DQS_SHEAR";
        auto shearRig = RenderRig::build(shearSpec, shearH, source.hierarchy());
        require(shearRig!=nullptr, "sheared bind frame rig must build");
        const Matrix4x4 shearPose[2] = {turn({0,0,1}, 90.f), turn({0,0,1}, 90.f)};
        Matrix4x4 encShear[2];
        shearRig->encodeDqsPalette(shearPose, 2, encShear);
        const Matrix4x4 shearWorld[2] = {m0, m0 * m1};
        for(size_t b=0; b<2; ++b) {
          const Vec3 c0 = IkMath::normalize(Vec3(shearPose[b].at(0,0), shearPose[b].at(0,1), shearPose[b].at(0,2)));
          const Vec3 r1(shearPose[b].at(1,0), shearPose[b].at(1,1), shearPose[b].at(1,2));
          const Vec3 c1 = IkMath::normalize(r1 - c0*IkMath::dot(c0, r1));
          IkMath::Quat want = IkMath::toQuat(IkMath::mul(IkMath::fromColumns(c0, c1, IkMath::cross(c0, c1)),
                                                         IkMath::transpose(IkMath::rotationOf(shearWorld[b]))));
          const float len = std::sqrt(want.w*want.w + want.x*want.x + want.y*want.y + want.z*want.z);
          if(len > IkMath::Eps) {
            const float inv = (want.w < 0.f ? -2.f : 2.f) / len;
            want = {want.w*inv, want.x*inv, want.y*inv, want.z*inv};
            } else {
            want = {2.f, 0.f, 0.f, 0.f};
            }
          const float got[4] = {encShear[b].at(0,3), encShear[b].at(1,3), encShear[b].at(2,3), encShear[b].at(3,3)};
          const float ref[4] = {want.x, want.y, want.z, want.w};
          double plus = 0, minus = 0;
          for(int c=0; c<4; ++c) {
            plus  = std::max(plus,  std::abs(double(got[c]) - ref[c]));
            minus = std::max(minus, std::abs(double(got[c]) + ref[c]));
            }
          require(std::min(plus, minus) <= 4e-5 && got[3] >= 0.f,
                  "sheared bind frame DQS fallback matches Gram-Schmidt Mat3 reference");
          }
      }
    }

    // (i) RenderRig hot-path parity: syncSourceFromRig (unit/uniform/non-uniform scale + sockets),
    //     grouped applyTwistsOnly (shared drivers + zero-twist), and cached-hand applyOpenHandsOnly
    {
      const Skel hpSkel({
        {"root",           -1, {0,   0, 0}},
        {"pelvis",          0, {0,  94, 1}},
        {"spine",           1, {0, 106, 0}},
        {"upperarm_l",      2, {18, 140, 0}},
        {"upper_twist_1",   3, {18, 128, 0}},
        {"forearm_l",       3, {18, 114, 0}},
        {"fore_twist_1",    5, {18, 105, 0}},
        {"upper_twist_2",   3, {18, 120, 0}},
        {"fore_twist_2",    5, {18,  98, 0}},
        {"fore_twist_3",    5, {18,  92, 0}},
        {"hand_l",          5, {18,  88, 0}},
        {"idx_1",          10, {18,  84, 2}},
        {"idx_2",          11, {18,  81, 2}},
        {"idx_3",          12, {18,  78, 2}},
        {"mid_1",          10, {18,  84, 0}},
        {"mid_2",          14, {18,  81, 0}},
        {"mid_3",          15, {18,  78, 0}},
        });
      RenderRigSpec hpSpec;
      hpSpec.name       = "HOTPATH";
      hpSpec.skeleton   = "HOTPATH.MDH";
      hpSpec.source     = "SRC.MDH";
      hpSpec.rootBone   = "pelvis";
      hpSpec.rootSource = "BIP01 PELVIS";
      hpSpec.bones = {
        {"pelvis",     "BIP01 PELVIS",     IkMath::Quat()},
        {"spine",      "BIP01 SPINE",      IkMath::Quat()},
        {"upperarm_l", "BIP01 L UPPERARM", IkMath::Quat()},
        {"forearm_l",  "BIP01 L UPPERARM", IkMath::Quat()},
        {"hand_l",     "BIP01 L HAND",     IkMath::Quat()},
        };
      // Interleave forearm and upperarm twists to exercise stable_sort grouping by (of, against, parent)
      hpSpec.twists = {
        {"fore_twist_1",  "hand_l",     "forearm_l", "hand_l",    0.25f},
        {"upper_twist_1", "upperarm_l", "spine",     "forearm_l", -0.30f},
        {"fore_twist_2",  "hand_l",     "forearm_l", "hand_l",    0.50f},
        {"upper_twist_2", "upperarm_l", "spine",     "forearm_l", -0.60f},
        {"fore_twist_3",  "hand_l",     "forearm_l", "hand_l",    0.75f},
        };
      hpSpec.arms = {{"upperarm_l", "forearm_l", "hand_l", "BIP01 L HAND", "", 0.f}};
      hpSpec.fingers = {{"BIP01 L HAND", "BIP01 L FINGER0",
                         {{"idx_1", "idx_2", "idx_3"}, {"mid_1", "mid_2", "mid_3"}},
                         {1.0f, 0.9f, 0.7f}}};
      Matrix4x4 sockOff = placed({1.5f, -2.0f, 0.5f}, turn({0,1,0}, 25.f));
      hpSpec.sockets = {{"ZS_LEFTHAND", "hand_l", sockOff}};

      auto hpRig = RenderRig::build(hpSpec, hpSkel.hierarchy(), source.hierarchy());
      require(hpRig!=nullptr, "hotpath parity rig must build");
      const Skeleton srcSkel(source.hierarchy(), nullptr, "SRC.MDH");
      const size_t nRig = hpRig->bones();
      const size_t nSrc = srcSkel.nodes.size();

      // Precompute naive reference data for syncSourceFromRig
      std::vector<size_t> refRigForSrc(nSrc, size_t(-1));
      std::vector<IkMath::Mat3> refTurn(nRig);
      for(const auto& sb:hpSpec.bones) {
        const size_t ri = hpSkel.find(sb.name);
        const size_t si = source.find(sb.source);
        if(refRigForSrc[si]==size_t(-1))
          refRigForSrc[si] = ri;
        IkMath::Mat3 linRig = {};
        for(int r=0; r<3; ++r)
          for(int c=0; c<3; ++c)
            linRig.m[r][c] = hpSkel.world[ri].at(c,r);
        refTurn[ri] = IkMath::mul(IkMath::transpose(IkMath::rotationOf(source.world[si])), linRig);
        }
      const size_t rootSrcIdx = source.find("BIP01 PELVIS");
      const size_t rootRigIdx = hpSkel.find("pelvis");
      const Vec3 refRootLocal = apply(inverse(source.world[rootSrcIdx]), position(hpSkel.world[rootRigIdx]));
      const size_t sockSrcIdx = source.find("ZS_LEFTHAND");
      const size_t sockRigIdx = hpSkel.find("hand_l");

      // 1) syncSourceFromRig parity across unit, uniform (1.25x), and non-uniform (1.1, 1.0, 0.9) scales
      const Vec3 testScales[3] = {{1.f, 1.f, 1.f}, {1.25f, 1.25f, 1.25f}, {1.1f, 1.0f, 0.9f}};
      for(int sc=0; sc<3; ++sc) {
        for(int trial=0; trial<12; ++trial) {
          Matrix4x4 obj = randomObject();
          obj.scale(testScales[sc].x, testScales[sc].y, testScales[sc].z);
          const auto rigWorld = hpSkel.randomPose(35.f, obj);
          std::vector<Matrix4x4> gotSrc(nSrc), refSrc(nSrc);
          require(hpRig->syncSourceFromRig(obj, rigWorld.data(), nRig, srcSkel, gotSrc.data(), nSrc),
                  "syncSourceFromRig must succeed");
          for(size_t s=0; s<nSrc; ++s) {
            const size_t p = srcSkel.nodes[s].parent;
            Matrix4x4 m = (p<nSrc ? refSrc[p] : obj) * srcSkel.nodes[s].tr;
            const size_t r = refRigForSrc[s];
            if(r<nRig) {
              const IkMath::Mat3 rs = IkMath::mul(IkMath::rotationOf(rigWorld[r]), IkMath::transpose(refTurn[r]));
              const float sz = Vec3(rigWorld[r].at(0,0), rigWorld[r].at(0,1), rigWorld[r].at(0,2)).length();
              const Vec3 pos = position(rigWorld[r]) - (s==rootSrcIdx ? IkMath::mul(rs, refRootLocal)*sz : Vec3());
              for(int row=0; row<3; ++row)
                for(int col=0; col<3; ++col)
                  m.set(col, row, rs.m[row][col]*sz);
              m.set(3,0,pos.x); m.set(3,1,pos.y); m.set(3,2,pos.z);
              }
            refSrc[s] = m;
            }
          refSrc[sockSrcIdx] = rigWorld[sockRigIdx] * sockOff;
          for(size_t s=0; s<nSrc; ++s)
            require(maxDiff(gotSrc[s], refSrc[s]) <= 1e-3,
                    "syncSourceFromRig parity mismatch on scale case " + std::to_string(sc) +
                    " bone " + std::to_string(s) + ": " + std::to_string(maxDiff(gotSrc[s], refSrc[s])));
          }
        }

      // 2) Grouped applyTwistsOnly parity (zero-twist fast path + arbitrary twists + uniform scale)
      {
        auto refTwistOne = [&](const RenderRigSpec::Twist& tw, const std::vector<Matrix4x4>& pal) -> Matrix4x4 {
          const size_t bi = hpSkel.find(tw.bone);
          const size_t pi = size_t(hpSkel.joints[bi].parent);
          const size_t oi = hpSkel.find(tw.of);
          const size_t ai = hpSkel.find(tw.against);
          const size_t xi = hpSkel.find(tw.axis);
          const Vec3 dir = IkMath::normalize(position(hpSkel.world[xi]) - position(hpSkel.world[pi]));
          const Vec3 axA = IkMath::mul(IkMath::transpose(IkMath::rotationOf(hpSkel.world[ai])), dir);
          const Vec3 axP = IkMath::mul(IkMath::transpose(IkMath::rotationOf(hpSkel.world[pi])), dir);
          const IkMath::Mat3 bindRel = IkMath::mul(IkMath::transpose(IkMath::rotationOf(hpSkel.world[ai])),
                                                   IkMath::rotationOf(hpSkel.world[oi]));
          Matrix4x4 m = pal[pi] * hpSkel.local[bi];
          const IkMath::Mat3 rel = IkMath::mul(IkMath::mul(IkMath::transpose(IkMath::rotationOf(pal[ai])),
                                                           IkMath::rotationOf(pal[oi])),
                                               IkMath::transpose(bindRel));
          IkMath::Quat q = IkMath::toQuat(rel);
          if(q.w<0.f) q = {-q.w, -q.x, -q.y, -q.z};
          const float along = q.x*axA.x + q.y*axA.y + q.z*axA.z;
          const float ang = 2.f*std::atan2(along, q.w);
          IkMath::Mat3 linP = {};
          for(int r=0; r<3; ++r)
            for(int c=0; c<3; ++c)
              linP.m[r][c] = pal[pi].at(c,r);
          const Vec3 wAxis = IkMath::normalize(IkMath::mul(linP, axP));
          IkMath::Mat3 linM = {};
          for(int r=0; r<3; ++r)
            for(int c=0; c<3; ++c)
              linM.m[r][c] = m.at(c,r);
          const IkMath::Mat3 outL = IkMath::mul(IkMath::axisAngle(wAxis, tw.share*ang), linM);
          for(int r=0; r<3; ++r)
            for(int c=0; c<3; ++c)
              m.set(c, r, outL.m[r][c]);
          return m;
          };

        // Zero twist (bind pose under random rigid transform) -> fast path
        auto zeroPal = hpSkel.pose(hpSkel.bindTurns(), randomObject());
        auto zeroGot = zeroPal;
        hpRig->applyTwistsOnly(zeroGot.data(), zeroGot.size());
        for(const auto& tw:hpSpec.twists) {
          const size_t bi = hpSkel.find(tw.bone);
          require(maxDiff(zeroGot[bi], refTwistOne(tw, zeroPal)) <= 1e-4,
                  "applyTwistsOnly zero-twist fast path mismatch on " + tw.bone);
          }

        // Twisted poses (unit and 1.2x uniform scale)
        for(float sc:{1.f, 1.2f}) {
          Matrix4x4 obj = randomObject();
          obj.scale(sc, sc, sc);
          auto pal = hpSkel.randomPose(75.f, obj);
          auto got = pal;
          hpRig->applyTwistsOnly(got.data(), got.size());
          for(const auto& tw:hpSpec.twists) {
            const size_t bi = hpSkel.find(tw.bone);
            require(maxDiff(got[bi], refTwistOne(tw, pal)) <= 1e-3,
                    "applyTwistsOnly grouped-driver parity mismatch on " + tw.bone);
            }
          }
      }

      // 3) Cached-hand applyOpenHandsOnly parity across 2 finger chains (unit and 1.25x scale)
      {
        const size_t handIdx = hpSkel.find("hand_l");
        const size_t fingerBones[6] = {
          hpSkel.find("idx_1"), hpSkel.find("idx_2"), hpSkel.find("idx_3"),
          hpSkel.find("mid_1"), hpSkel.find("mid_2"), hpSkel.find("mid_3"),
          };
        for(float sc:{1.f, 1.25f}) {
          Matrix4x4 obj = randomObject();
          obj.scale(sc, sc, sc);
          auto basePal = hpSkel.randomPose(45.f, obj);
          auto gotPal  = basePal;
          auto refPal  = basePal;
          const float openL = 0.7f;
          hpRig->applyOpenHandsOnly(gotPal.data(), gotPal.size(), openL, 0.f);
          for(size_t fi:fingerBones) {
            const size_t pi = size_t(hpSkel.joints[fi].parent);
            const Vec3 childPos = apply(refPal[pi], position(hpSkel.local[fi]));
            refPal[fi].set(3,0,childPos.x); refPal[fi].set(3,1,childPos.y); refPal[fi].set(3,2,childPos.z);
            const IkMath::Mat3 openRel = IkMath::mul(IkMath::transpose(IkMath::rotationOf(hpSkel.world[handIdx])),
                                                     IkMath::rotationOf(hpSkel.world[fi]));
            const IkMath::Mat3 flat = IkMath::mul(IkMath::rotationOf(refPal[handIdx]), openRel);
            IkMath::Mat3 turned = IkMath::toMat3(IkMath::slerp(IkMath::toQuat(IkMath::rotationOf(refPal[fi])),
                                                               IkMath::toQuat(flat), openL));
            const float sz = Vec3(refPal[fi].at(0,0), refPal[fi].at(0,1), refPal[fi].at(0,2)).length();
            for(int r=0; r<3; ++r)
              for(int c=0; c<3; ++c)
                refPal[fi].set(c, r, turned.m[r][c]*sz);
            require(maxDiff(gotPal[fi], refPal[fi]) <= 1e-3,
                    "applyOpenHandsOnly parity mismatch on finger bone " + std::to_string(fi));
            }
          }
      }
    }

    std::cout << "render rig test: " << assertions << " assertions passed (worst repeat " << worst << ", "
              << reached << " legs reached, " << stretched << " stretched)\n";
    return 0;
    }
  catch(const std::exception& e) {
    std::cerr << "render rig test failed: " << e.what() << "\n";
    return 1;
    }
  }
