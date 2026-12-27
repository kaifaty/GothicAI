#pragma once

#include <vector>
#include <cstdint>
#include <algorithm>
#include <array>
#include <memory>
#include <Tempest/Point>

#include "utils/workers.h"
#include "modkit/entityid.h"
#include <span>
#include <functional>

class PlacedObject;
class Interactive;

class BaseSpaceIndex {
  public:
    void     clear();
    size_t   size() const { return arr.size(); }
    uint64_t version() const { return ver; }
    void     invalidate();

  protected:
    BaseSpaceIndex() = default;
    void               add(PlacedObject* v);
    void               insert(PlacedObject* v);
    void               update(PlacedObject* v);
    void               del(PlacedObject* v);
    bool               hasObject(const PlacedObject* v) const;

    void               find(const Tempest::Vec3& p, float R, const void* ctx, void (*func)(const void*, PlacedObject*));
    void               findStatic(const Tempest::Vec3& p, float R, const void* ctx, void (*func)(const void*, PlacedObject*));
    template<class Func>
    void               parallelFor(Func f);
    PlacedObject**              data() { return arr.data(); }
    PlacedObject*const*         data() const { return arr.data(); }

  private:
    friend struct SpaceIndexContract;
    struct BuildProbe {
      uint64_t rebuilds = 0;
      };
    struct BuildEntry final {
      float x, y, z;
      PlacedObject*  vob;
      };
    struct PtrSlot final {
      const PlacedObject* key   = nullptr; // nullptr = empty, ptrTombstoneKey() = deleted
      uint32_t            slot  = 0;       // index in `arr` when count == 1
      uint32_t            count = 0;       // multiplicity in `arr` (>1 => duplicate pointer)
      };
    struct PtrTable final {
      std::vector<PtrSlot> slots;
      size_t               live = 0;
      size_t               tombstones = 0;
      bool                 valid = false;
      };
    static inline thread_local BuildProbe* buildProbe = nullptr;
    static constexpr size_t                TombstoneCompactionDivisor = 4;
    static constexpr size_t                PtrTableSmallThreshold = 64;

    static const PlacedObject* ptrTombstoneKey() noexcept {
      return reinterpret_cast<const PlacedObject*>(uintptr_t(1));
      }
    static size_t              hashPtr(const PlacedObject* p) noexcept;
    PtrSlot*                   findPtrSlot(const PlacedObject* p) const noexcept;
    void                       rebuildPtrTable() const;

    std::vector<PlacedObject*>  arr;
    std::vector<PlacedObject*>  index;
    std::vector<float> indexSplits;
    std::vector<PlacedObject*>  dynamic;
    size_t             tombstones = 0;
    uint64_t           ver = 1;
    bool               dirty = false;
    uint8_t            pendingStatic = 0;
    // Lazily populated by hasObject() (> PtrTableSmallThreshold); main-thread only.
    mutable std::unique_ptr<PtrTable> ptrTable;

    void               append(PlacedObject* v);
    void               resetIndex();
    void               insertMember(PlacedObject* v);
    void               removeMember(PlacedObject* v);
    void               buildIndex();
    void               buildIndex(PlacedObject** v, size_t cnt, uint8_t depth);
    void               buildIndexImpl(PlacedObject** v, float* splits, size_t cnt, uint8_t depth);
    static void        buildEntriesImpl(BuildEntry* e, float* splits, size_t cnt, uint8_t depth);
    void               partition(PlacedObject** v, size_t mid, size_t cnt, uint8_t component);
    size_t             findIndexSlot(size_t lo, size_t cnt, uint8_t depth, const PlacedObject* target, const Tempest::Vec3& targetPos) const;
    void               implFind(PlacedObject** v, size_t cnt, uint8_t depth, const Tempest::Vec3& p, float R, const void* ctx, void(*func)(const void*, PlacedObject*));
    void               implFind(PlacedObject** v, const float* splits, size_t cnt, uint8_t depth, const Tempest::Vec3& p, float R, const void* ctx, void(*func)(const void*, PlacedObject*));
  };

template<class Func>
void BaseSpaceIndex::parallelFor(Func func) {
  Workers::parallelTasks(arr,func);
  }


template<class T>
class SpaceIndex final : public BaseSpaceIndex {
  public:
    SpaceIndex()=default;

    void add(T* v) {
      BaseSpaceIndex::add(v);
      }

    void insert(T* v) {
      BaseSpaceIndex::insert(v);
      }

    void update(T* v) {
      BaseSpaceIndex::update(v);
      }

    void del(T* v) {
      BaseSpaceIndex::del(v);
      }

    bool hasObject(const T* v) const {
      return BaseSpaceIndex::hasObject(v);
      }

    T**       begin()        { return reinterpret_cast<T**>(data()); }
    T**       end()          { return begin()+size();                }

    T*const*  begin() const  { return reinterpret_cast<T*const*>(data()); }
    T*const*  end()   const  { return begin()+size();                     }

    template<class Func>
    void find(const Tempest::Vec3& p, float R, const Func& f) {
      return BaseSpaceIndex::find(p,R,&f,[](const void* ctx, PlacedObject* v){
        auto& f = *reinterpret_cast<const Func*>(ctx);
        f(*reinterpret_cast<T*>(v));
        });
      }

    template<class Func>
    void findStatic(const Tempest::Vec3& p, float R, const Func& f) {
      return BaseSpaceIndex::findStatic(p,R,&f,[](const void* ctx, PlacedObject* v){
        auto& f = *reinterpret_cast<const Func*>(ctx);
        f(*reinterpret_cast<T*>(v));
        });
      }

    template<class F>
    void parallelFor(F func) {
      BaseSpaceIndex::parallelFor([&func](PlacedObject* v){ func(*reinterpret_cast<T*>(v)); });
      }
  };


// Spatial data for interactions is independent of the lifetime of drawable
// objects and physics bodies. Resolve the ID only at the gameplay boundary.
class InteractionIndex final {
  public:
    struct Bounds {
      modkit::EntityId id;
      Tempest::Vec3 center;
      float radius;
      Interactive* target = nullptr;
      };
    struct QueryProbe {
      uint64_t nodesVisited = 0;
      uint64_t candidatesMatched = 0;
      };
    static inline thread_local QueryProbe* queryProbe = nullptr;

    void rebuild(std::vector<Bounds> entries);
    void invalidate() { ready=false; }
    bool valid() const { return ready; }

    template<class Fn>
    void find(const Tempest::Vec3& p,float radius,Fn&& visit) const {
      queryImpl(p,radius,[&visit](const Node& node) {
        visit(node.id);
        });
      }

    template<class Fn>
    void findTargets(const Tempest::Vec3& p,float radius,Fn&& visit) const {
      queryImpl(p,radius,[&visit](const Node& node) {
        if(node.target!=nullptr)
          visit(*node.target);
        });
      }

  private:
    friend struct SpaceIndexContract;
    struct Node {
      modkit::EntityId id;
      Interactive* target = nullptr;
      Tempest::Vec3 center;
      float radius = 0.f;
      double subMin[3]{};
      double subMax[3]{};
      };
    std::vector<Node> tree;
    bool ready=false;
    static void build(std::span<Node> entries,unsigned axis);

    template<class Fn>
    void queryImpl(const Tempest::Vec3& p,float radius,Fn&& onMatch) const {
      if(!ready || tree.empty() || !(radius == radius) || !(p.x == p.x) || !(p.y == p.y) || !(p.z == p.z))
        return;

      const double qMin[3] = {
        double(p.x) - double(radius),
        double(p.y) - double(radius),
        double(p.z) - double(radius)
        };
      const double qMax[3] = {
        double(p.x) + double(radius),
        double(p.y) + double(radius),
        double(p.z) + double(radius)
        };

      struct StackFrame {
        size_t offset = 0;
        size_t len    = 0;
        };
      std::array<StackFrame,64> stack;
      size_t sp = 0;
      stack[sp++] = StackFrame{0,tree.size()};

      while(sp>0) {
        const StackFrame frame = stack[--sp];
        const size_t mid = frame.len/2;
        const Node& node = tree[frame.offset+mid];

        if(queryProbe!=nullptr)
          ++queryProbe->nodesVisited;

        if(qMax[0]<node.subMin[0] || qMin[0]>node.subMax[0] ||
           qMax[1]<node.subMin[1] || qMin[1]>node.subMax[1] ||
           qMax[2]<node.subMin[2] || qMin[2]>node.subMax[2])
          continue;

        const double reach = double(radius)+double(node.radius);
        if(reach>=0.0) {
          const double dx = double(p.x)-double(node.center.x);
          const double dy = double(p.y)-double(node.center.y);
          const double dz = double(p.z)-double(node.center.z);
          const double dist2 = dx*dx+dy*dy+dz*dz;
          if(dist2<=reach*reach) {
            if(queryProbe!=nullptr)
              ++queryProbe->candidatesMatched;
            onMatch(node);
            }
          }

        if(mid+1<frame.len)
          stack[sp++] = StackFrame{frame.offset+mid+1,frame.len-mid-1};
        if(mid>0)
          stack[sp++] = StackFrame{frame.offset,mid};
        }
      }
  };
