#include "objvisual.h"
#include "resources.h"

#include <Tempest/Log>

#include "world/world.h"
#include "world/componentstream.h"
#include "world/objects/attachmentgroup.h"
#include "worldentities.h"
#include "world/records/itemrecord.h"
#include "game/serialize.h"
#include "graphics/mesh/pose.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/clothvisual.h"
#include "graphics/worldview.h"
#include "utils/fileext.h"
#include "physics/fracture.h"
#include "graphics/mesh/submesh/packedmesh.h"

#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>
#include <unordered_map>

namespace {
Tempest::Matrix4x4 hiddenFractureMatrix() {
  auto matrix = Tempest::Matrix4x4::mkIdentity();
  matrix.translate(0,-10000000.f,0);
  return matrix;
  }
}

struct ObjVisual::FractureView {
  struct Geometry {
    struct Batch {
      size_t piece = 0;
      std::unique_ptr<ProtoMesh> mesh;
      };
    std::shared_ptr<const FractureMesh> source;
    std::vector<Batch> batches;
    };

  ObjVisual* owner = nullptr;
  std::shared_ptr<Geometry> geometry;
  std::vector<MeshObjects::Mesh> views;
  bool broken = false;

  static std::string materialKey(std::string_view texture) {
    std::string key(texture);
    for(auto& c:key)
      c = char(std::toupper(uint8_t(c)));
    return key;
    }

  // The intact visual's materials by texture key: a piece triangle renders
  // with the very material of the submesh it was cut from (colour, normal,
  // ORM, scale, antitile and alpha classification), not just its albedo.
  static std::unordered_map<std::string,Material> wholeMaterials(const ProtoMesh* whole) {
    std::unordered_map<std::string,Material> ret;
    if(whole==nullptr)
      return ret;
    for(const auto& attach:whole->attach)
      for(const auto& sub:attach.sub)
        if(!sub.texName.empty())
          ret.emplace(materialKey(sub.texName),sub.material);
    return ret;
    }

  // One mesh per piece, one submesh per material, packed into 64-vertex
  // meshlets by PackedMesh like any static visual. Vertices keep the cache's
  // normals and UVs; equal corners are shared so meshlets fill up.
  static std::unique_ptr<ProtoMesh> pieceMesh(const FractureMesh::Piece& piece,
                                               const std::unordered_map<std::string,Material>& whole) {
    asset::StaticMesh mesh;
    mesh.bbox = {asset::Vec3{std::numeric_limits<float>::max()},asset::Vec3{-std::numeric_limits<float>::max()}};
    std::map<std::tuple<float,float,float>,uint32_t> positions;
    std::map<std::string,size_t> subOf;
    std::vector<std::map<std::array<float,8>,uint16_t>> wedgeOf;
    for(const auto& triangle:piece.triangles) {
      auto at = subOf.find(triangle.texture);
      // MeshWedge/MeshTriangle address wedges with 16 bits: continue the
      // same material in a new submesh before the index would overflow.
      if(at!=subOf.end() && mesh.sub_meshes[at->second].wedges.size()+3>0xFFFF) {
        subOf.erase(at);
        at = subOf.end();
        }
      if(at==subOf.end()) {
        at = subOf.emplace(triangle.texture,mesh.sub_meshes.size()).first;
        asset::SubMesh sub;
        sub.mat.texture = triangle.texture;
        sub.mat.disable_collision = true; // pieces collide through their Jolt hulls only
        mesh.sub_meshes.push_back(std::move(sub));
        mesh.materials.push_back(mesh.sub_meshes.back().mat);
        wedgeOf.emplace_back();
        }
      auto& sub = mesh.sub_meshes[at->second];
      auto& wedges = wedgeOf[at->second];
      asset::MeshTriangle out = {};
      // Gothic draw meshes wind clockwise around their outward normal;
      // the cache winds outward counterclockwise for hull validation.
      const size_t corners[3] = {0,2,1};
      for(size_t c=0;c<3;++c) {
        const auto& vertex = triangle.vertices[corners[c]];
        const auto& p = vertex.position;
        auto pos = positions.find({p.x,p.y,p.z});
        if(pos==positions.end()) {
          pos = positions.emplace(std::make_tuple(p.x,p.y,p.z),uint32_t(mesh.positions.size())).first;
          mesh.positions.push_back(asset::Vec3{p.x,p.y,p.z});
          mesh.bbox.min = asset::Vec3{std::min(mesh.bbox.min.x,p.x),std::min(mesh.bbox.min.y,p.y),std::min(mesh.bbox.min.z,p.z)};
          mesh.bbox.max = asset::Vec3{std::max(mesh.bbox.max.x,p.x),std::max(mesh.bbox.max.y,p.y),std::max(mesh.bbox.max.z,p.z)};
          }
        if(pos->second>0xFFFF)
          return nullptr; // wedges address positions with 16 bits too
        const std::array<float,8> key = {p.x,p.y,p.z,vertex.normal.x,vertex.normal.y,vertex.normal.z,vertex.uv.x,vertex.uv.y};
        auto wedge = wedges.find(key);
        if(wedge==wedges.end()) {
          wedge = wedges.emplace(key,uint16_t(sub.wedges.size())).first;
          asset::MeshWedge w = {};
          w.normal  = asset::Vec3{vertex.normal.x,vertex.normal.y,vertex.normal.z};
          w.texture = asset::Vec2{vertex.uv.x,vertex.uv.y};
          w.index   = uint16_t(pos->second);
          sub.wedges.push_back(w);
          }
        out.wedges[c] = wedge->second;
        }
      sub.triangles.push_back(out);
      }
    if(mesh.positions.empty())
      return nullptr;
    PackedMesh packed(mesh,PackedMesh::PK_Visual);
    auto proto = std::make_unique<ProtoMesh>(std::move(packed),"");
    for(auto& attach:proto->attach)
      for(auto& sub:attach.sub)
        if(auto it = whole.find(materialKey(sub.texName)); it!=whole.end())
          sub.material = it->second;
    return proto;
    }

  static std::shared_ptr<Geometry> load(std::shared_ptr<const FractureMesh> mesh, const ProtoMesh* whole) {
    static std::unordered_map<const FractureMesh*,std::weak_ptr<Geometry>> cache;
    if(auto existing = cache[mesh.get()].lock())
      return existing;
    auto geometry = std::make_shared<Geometry>();
    geometry->source = std::move(mesh);
    const auto materials = wholeMaterials(whole);
    for(size_t piece=0;piece<geometry->source->pieces.size();++piece)
      if(auto proto = pieceMesh(geometry->source->pieces[piece],materials))
        geometry->batches.push_back({piece,std::move(proto)});
    cache[geometry->source.get()] = geometry;
    return geometry;
    }

  void update(bool value, const std::vector<Tempest::Matrix4x4>& matrices) {
    const bool changed = broken!=value;
    broken = value;
    if(changed)
      owner->setRenderMatrix(owner->renderMatrix);
    for(size_t i=0;i<views.size();++i) {
      const size_t piece = geometry->batches[i].piece;
      const bool visible=broken && piece<matrices.size();
      views[i].setObjMatrix(visible ? matrices[piece] : hiddenFractureMatrix());
      views[i].setTextureCategory(visible ? Resources::TextureCategory::Dynamic : Resources::TextureCategory::Static);
      if(!visible)
        views[i].setTexturePosition(Tempest::Vec3(owner->renderMatrix[3][0],owner->renderMatrix[3][1],owner->renderMatrix[3][2]));
      }
    }
  };

ObjVisual::ObjVisual() {
  }

ObjVisual::ObjVisual(ObjVisual&& other) {
  renderMatrix = other.renderMatrix;
  windMode = other.windMode;
  windStrength = other.windStrength;
  worldItem = other.worldItem;
  published = other.published;
  retained = other.retained;
  other.retained = false;
  rootSlope = other.rootSlope;
  type = other.type;
  other.type = M_None;

  switch(type) {
    case M_None:
      break;
    case M_Mdl:
      new(&mdl) Mdl(std::move(other.mdl));
      other.mdl.~Mdl();
      break;
    case M_Mesh:
      new(&mesh) Mesh(std::move(other.mesh));
      other.mesh.~Mesh();
      break;
    case M_Pfx:
      new(&pfx) std::unique_ptr<PfxEmitter>(std::move(other.pfx));
      other.pfx.~unique_ptr();
      break;
    case M_Group:
      new(&group) std::unique_ptr<AttachmentGroup>(std::move(other.group));
      other.group.~unique_ptr();
      break;
    }
  fracture = std::move(other.fracture);
  if(fracture)
    fracture->owner = this;
  cloth = std::move(other.cloth);
  if(cloth)
    cloth->setView(mesh.view);
  if(other.streamView)
    other.streamView->replaceStreamedVisual(other,*this);
  }

ObjVisual& ObjVisual::operator =(ObjVisual&& other) {
  if(this==&other)
    return *this;
  cleanup();
  renderMatrix = other.renderMatrix;
  fracture.reset();
  cloth.reset();
  windMode = other.windMode;
  windStrength = other.windStrength;
  worldItem = other.worldItem;
  published = other.published;
  retained = other.retained;
  other.retained = false;
  rootSlope = other.rootSlope;
  type = other.type;
  other.type = M_None;

  switch(type) {
    case M_None:
      break;
    case M_Mdl:
      new(&mdl) Mdl(std::move(other.mdl));
      other.mdl.~Mdl();
      break;
    case M_Mesh:
      new(&mesh) Mesh(std::move(other.mesh));
      other.mesh.~Mesh();
      break;
    case M_Pfx:
      new(&pfx) std::unique_ptr<PfxEmitter>(std::move(other.pfx));
      other.pfx.~unique_ptr();
      break;
    case M_Group:
      new(&group) std::unique_ptr<AttachmentGroup>(std::move(other.group));
      other.group.~unique_ptr();
      break;
    }
  fracture = std::move(other.fracture);
  if(fracture)
    fracture->owner = this;
  cloth = std::move(other.cloth);
  if(cloth)
    cloth->setView(mesh.view);
  if(other.streamView)
    other.streamView->replaceStreamedVisual(other,*this);
  return *this;
  }

ObjVisual::~ObjVisual() {
  cleanup();
  }

void ObjVisual::save(Serialize& fout, const Interactive& mob) const {
  if(type==M_Mdl && mdl.view)
    return mdl.view->save(fout,mob);
  }

void ObjVisual::load(Serialize& fin, Interactive& mob) {
  if(type==M_Mdl && mdl.view)
    return mdl.view->load(fin,mob);
  }

void ObjVisual::cleanup() {
  if(streamView)
    streamView->removeStreamedVisual(*this);
  entityKey={};
  cloth.reset();
  fracture.reset();
  switch(type) {
    case M_None:
      break;
    case M_Mdl:
      mdl.~Mdl();
      break;
    case M_Mesh:
      mesh.~Mesh();
      break;
    case M_Pfx:
      pfx.~unique_ptr();
      break;
    case M_Group:
      group.~unique_ptr();
      break;
    }
  type = M_None;
  windMode = asset::AnimationType::NONE;
  windStrength = 0;
  worldItem = false;
  published = false;
  retained = false;
  rootSlope = 0;
  }

void ObjVisual::setType(Type t) {
  if(t==type)
    return;
  cleanup();
  switch(t) {
    case M_None:
      break;
    case M_Mdl:
      new(&mdl) Mdl();
      mdl.view = std::make_unique<MdlVisual>();
      break;
    case M_Mesh:
      new (&mesh) Mesh();
      break;
    case M_Pfx:
      new (&pfx) std::unique_ptr<PfxEmitter>();
      break;
    case M_Group:
      new(&group) std::unique_ptr<AttachmentGroup>();
      break;
    }
  type = t;
  }

void ObjVisual::setVisual(const ItemRecord& hitem, World& world, bool staticDraw) {
  cleanup();

  if(FileExt::hasExt(hitem.visual,"ZEN")) {
    setType(M_Group);
    group=std::make_unique<AttachmentGroup>(world,hitem.visual,staticDraw);
    } else {
    setType(M_Mesh);
    worldItem = true;
    mesh.item = std::make_unique<ItemView>(world,hitem);
    }
  }

void ObjVisual::setWorldItem(const ItemRecord& item, World& world, const Tempest::Matrix4x4& matrix) {
  cleanup();
  const auto* proto=Resources::loadMesh(item.visual);
  if(proto==nullptr)
    return;
  setType(M_Mesh);
  mesh.proto=proto;
  worldItem=true;
  renderMatrix=matrix;
  const Tempest::Vec3 position(matrix[3][0],matrix[3][1],matrix[3][2]);
  // known, not made: the chunk's streaming makes the mesh and its effect (createView)
  mesh.item=std::make_unique<ItemView>(world,item,false);
  mesh.item->setObjMatrix(matrix);
  if(world.view()!=nullptr && world.chunkResidency()!=nullptr)
    world.view()->addStreamedVisual(*this,ChunkId::fromPosition(position.x,position.z));
  if(!streamView) {
    mesh.item=std::make_unique<ItemView>(world,item);
    mesh.item->setObjMatrix(matrix);
    mesh.item->setTextureOwner(position,true);
    }
  }

void ObjVisual::setVisual(const WorldEntities::SceneEntry& vob, World& world, bool staticDraw, bool enablePhysics,
                          std::string_view placement) {
  cleanup();

  const bool       enableCollision = vob.solid && enablePhysics; // collide with player
  std::string_view visName         = vob.visual->name;  // *.PFX; *.TGA; *.3DS; *.MDS; *.ASC; *.MMS
  const bool streamStatic=staticDraw &&
      (vob.role==WorldEntities::Role::Model || vob.role==WorldEntities::Role::Scenery);
  const bool streamMobsi=staticDraw && vob.interactive();

  if(visName.empty())
    return;

  // Item attachments enter through the item record overload.
  assert(!FileExt::hasExt(visName,"ZEN"));

  switch (vob.visual->type) {
    case asset::VisualType::MESH:
    case asset::VisualType::MULTI_RESOLUTION_MESH: {
      auto view = Resources::loadMesh(visName);
      if(!view)
        return;
      setType(M_Mesh);
      mesh.proto = view;
      const bool windy = (vob.wind!=asset::AnimationType::NONE && vob.strength>0);
      if(vob.visible) {
        windMode=vob.wind;
        windStrength=vob.strength;
        if((streamStatic || streamMobsi) && !ClothVisual::supports(visName) && world.view()!=nullptr && world.chunkResidency()!=nullptr) {
          entityKey=placement;
          world.view()->addStreamedVisual(*this,ChunkId::fromPosition(vob.position.x,vob.position.z));
          }
        if(!streamView) {
          mesh.view = world.addStaticView(view,staticDraw);
          mesh.view.setWind(vob.wind,vob.strength);
          cloth = ClothVisual::create(mesh.view,world,vob,enableCollision && !windy,
                                      staticDraw ? Resources::TextureCategory::Static : Resources::TextureCategory::Dynamic);
          }
        }

      if(vob.visible && enableCollision && !windy && !cloth) {
        mesh.physic = PhysicMesh(*view,*world.physic(),false);
        }
      break;
      }
    case asset::VisualType::MODEL:
    case asset::VisualType::MORPH_MESH:{
      // *.MDS; *.ASC; *.MMS
      auto visual = std::string(visName);
      FileExt::exchangeExt(visual,"ASC","MDL");

      auto view = Resources::loadMesh(visual);
      if(!view)
        return;
      // Authored cloth morph meshes have no skeleton. Keep their normal mesh
      // morph animation as the distant fallback while binding nearby Jolt cloth.
      if(vob.visual->type==asset::VisualType::MORPH_MESH && ClothVisual::supports(visName)) {
        setType(M_Mesh);
        mesh.proto = view;
        if(vob.visible) {
          mesh.view = world.addStaticView(view,staticDraw);
          mesh.view.setWind(vob.wind,vob.strength);
          cloth = ClothVisual::create(mesh.view,world,vob,enableCollision,
                                      staticDraw ? Resources::TextureCategory::Static : Resources::TextureCategory::Dynamic);
          // If a resource fails to bind, retain the native complete collider.
          if(!cloth && enableCollision)
            mesh.physic = PhysicMesh(*view,*world.physic(),true);
          }
        break;
        }
      setType(M_Mdl);
      mdl.proto = view;
      mdl.view->setYTranslationEnable(false);
      mdl.view->setVisual(view->skeleton.get());
      mdl.staticBody=(view->skeleton==nullptr || view->skeleton->animation()==nullptr) && enableCollision;

      if(vob.visible) {
        if(streamMobsi && world.view()!=nullptr && world.chunkResidency()!=nullptr) {
          entityKey=placement;
          mdl.view->setTextureOwner({vob.position.x,vob.position.y,vob.position.z},true);
          mdl.view->clearVisualBody();
          world.view()->addStreamedVisual(*this,ChunkId::fromPosition(vob.position.x,vob.position.z));
          }
        if(!streamView) {
          MeshObjects::Mesh visual;
          if(mdl.staticBody)
            visual=world.addStaticView(view,true); else
            visual=world.addView(view);
          visual.setTextureCategory(staticDraw ? Resources::TextureCategory::Static : Resources::TextureCategory::Dynamic);
          mdl.view->setVisualBody(world,std::move(visual));
          }
        }

      if(vob.visible && enableCollision) {
        mdl.physic = PhysicMesh(*view,*world.physic(),true);
        mdl.physic.setSkeleton(view->skeleton.get());
        }
      break;
      }
    case asset::VisualType::DECAL: {
      // *.TGA
      if(vob.facing!=asset::SpriteAlignment::NONE) {
        setType(M_Pfx);
        pfx = std::make_unique<PfxEmitter>(world,vob);
        pfx->setActive(true);
        pfx->setLooped(true);
        }
      else if(auto decal = dynamic_cast<const asset::VisualDecal*>(vob.visual.get())) {
        setType(M_Mesh);
        if(streamStatic && world.view()!=nullptr && world.chunkResidency()!=nullptr) {
          mesh.proto=Resources::decalMesh(*decal);
          if(mesh.proto)
            world.view()->addStreamedVisual(*this,ChunkId::fromPosition(vob.position.x,vob.position.z));
          }
        if(!streamView)
          mesh.view = world.addDecalView(*decal);
        }
      break;
      }
    case asset::VisualType::PARTICLE_EFFECT: {
      // *.PFX
      setType(M_Pfx);
      pfx = std::make_unique<PfxEmitter>(world,vob);
      pfx->setActive(true);
      pfx->setLooped(true);
      break;
      }
    case asset::VisualType::AI_CAMERA:
    case asset::VisualType::UNKNOWN:
      break;
    }
  }

void ObjVisual::setObjMatrix(const Tempest::Matrix4x4& obj) {
  setRenderMatrix(obj);
  setCollisionMatrix(obj);
  }

void ObjVisual::setCollisionMatrix(const Tempest::Matrix4x4& obj) {
  if(type==M_Mdl)
    mdl.physic.setObjMatrix(obj);
  if(type==M_Mesh) {
    mesh.physic.setObjMatrix(obj);
    if(cloth)
      cloth->setMatrix(obj);
    }
  }

void ObjVisual::setRenderMatrix(const Tempest::Matrix4x4& obj) {
  renderMatrix = obj;
  if(streamView) {
    const auto cell=ChunkId::fromPosition(obj[3][0],obj[3][2]);
    if(cell!=streamCell)
      streamView->moveStreamedVisual(*this,cell);
    }
  switch(type) {
    case M_None:
      break;
    case M_Mdl:
      if(streamView)
        mdl.view->setTextureOwner({obj[3][0],obj[3][1],obj[3][2]},true);
      mdl.view->setObjMatrix(obj,true);
      break;
    case M_Mesh:
      if(worldItem && mesh.item) {
        mesh.item->setObjMatrix(obj);
        mesh.item->view().setTexturePosition(Tempest::Vec3(obj[3][0],obj[3][1],obj[3][2]));
        }
      else {
        mesh.view.setObjMatrix(fracture && fracture->broken ? hiddenFractureMatrix() : obj);
        mesh.view.setTexturePosition(Tempest::Vec3(obj[3][0],obj[3][1],obj[3][2]));
        }
      if(fracture && !fracture->broken)
        for(auto& view:fracture->views)
          view.setTexturePosition(Tempest::Vec3(obj[3][0],obj[3][1],obj[3][2]));
      break;
    case M_Pfx:
      if(pfx)
        pfx->setObjMatrix(obj);
      break;
    case M_Group:
      group->setObjMatrix(obj);
      break;
    }
  }

void ObjVisual::setComponent(WorldView& view, const WorldEntities::Key& key, const WorldEntities::Model& model,
                             const Tempest::Matrix4x4& transform, WorldEntities::ComponentStream* stream) {
  cleanup();
  setType(M_Mesh);
  renderMatrix=transform;
  entityKey=key.path;
  if(model.decal) {
    asset::VisualDecal decal;
    decal.name=model.asset;
    decal.dimension={model.width,model.height};
    decal.offset={model.offsetX,model.offsetY};
    decal.texture_anim_fps=model.fps;
    decal.alpha_func=asset::AlphaFunction(model.alpha);
    decal.alpha_weight=model.weight;
    decal.two_sided=model.twoSided;
    decal.ignore_daylight=model.ignoreDaylight;
    mesh.proto=Resources::decalMesh(decal);
    }
  else if(stream) {
    mesh.stream=stream;
    mesh.component=&model;
    }
  else mesh.proto=Resources::loadStaticVisual(model.asset);
  if(!mesh.proto && !mesh.component)
    throw std::runtime_error(std::string(entityKey)+": missing model "+model.asset);
  windMode=asset::AnimationType(model.wind);
  windStrength=model.strength;
  view.addStreamedVisual(*this,ChunkId::fromPosition(transform[3][0],transform[3][2]));
  if(!streamView) {
    if(mesh.component) throw std::logic_error("static model requires a streaming view");
    mesh.view=view.addStaticView(mesh.proto,true);
    mesh.view.setWind(windMode,windStrength);
    mesh.view.setObjMatrix(transform);
    }
  }

std::string_view ObjVisual::coldModel() const {
  if(type==M_Mesh && mesh.component && !mesh.proto) return mesh.component->asset;
  return {};
  }

void ObjVisual::setRootSlope(Tempest::Vec2 slope) {
  if(type!=M_Mesh || (slope.x==0 && slope.y==0))
    return;
  const auto pack = [](float f) { return uint32_t(std::lround(f*2047.f)+2048); };
  rootSlope = (pack(slope.x) | (pack(slope.y)<<12)) & 0x00ffffffu;
  mesh.view.setRootSlope(rootSlope);
  }

bool ObjVisual::createView(bool required) {
  if(type==M_Mdl) {
    auto body=mdl.staticBody ? streamView->addStaticView(mdl.proto,true) : streamView->addView(mdl.proto);
    body.setTextureCategory(Resources::TextureCategory::Static);
    mdl.view->setVisualBody(*streamView,std::move(body));
    published=!isViewMissing();
    return true;
    }
  const Tempest::Vec3 position(renderMatrix[3][0],renderMatrix[3][1],renderMatrix[3][2]);
  if(worldItem && mesh.item) {
    // the item's mesh and its effect come back together
    mesh.item->setObjMatrix(renderMatrix);
    mesh.item->restore(*streamView);
    mesh.item->setTextureOwner(position,true);
    published=!isViewMissing();
    return true;
    }
  if(retained) {
    mesh.stream->resumeModel(mesh.component->asset);
    retained=false;
    }
  if(mesh.component && !mesh.proto) {
    mesh.proto=mesh.stream->acquireModel(mesh.component->asset,required);
    if(!mesh.proto) return false;
    }
  try {
    if(mesh.component && !mesh.view.isEmpty() && mesh.view.setStaticActive(true)) {
      published=true;
      return true;
      }
    const auto* placement=mesh.component && !fracture ? &renderMatrix : nullptr;
    mesh.view=streamView->addStaticView(mesh.proto,true,placement);
    mesh.view.setWind(windMode,windStrength);
    mesh.view.setRootSlope(rootSlope);
    if(!placement) {
      mesh.view.setObjMatrix(fracture && fracture->broken ? hiddenFractureMatrix() : renderMatrix);
      mesh.view.setTexturePosition(position);
      }
    if(mesh.component && !mesh.proto->submeshId.empty() && mesh.view.isEmpty())
      throw std::runtime_error(std::string(entityKey)+": unable to publish "+mesh.component->asset);
    published=mesh.component || !isViewMissing();
    }
  catch(...) {
    releaseView(false);
    throw;
    }
  return true;
  }

void ObjVisual::releaseView(bool keepModel) {
  if(type==M_Mdl) {
    mdl.view->clearVisualBody();
    published=false;
    }
  else {
    if(mesh.component && mesh.proto) {
      if(retained && !keepModel) {
        mesh.stream->resumeModel(mesh.component->asset);
        retained=false;
        }
      if(keepModel && !retained)
        retained=mesh.stream->retainModel(mesh.component->asset);
      }
    if(retained && published && !fracture && mesh.view.setStaticActive(false)) {
      published=false;
      return;
      }
    // a lying item's effect goes with its mesh, no particles without it
    mesh.view={};
    if(mesh.component && mesh.proto && !retained) {
      mesh.proto=nullptr;
      if(auto retired=mesh.stream->releaseModel(mesh.component->asset))
        streamView->retireStatic(std::move(retired));
      }
    if(mesh.item)
      mesh.item->release();
    published=false;
    }
  }

bool ObjVisual::isViewPublished() const {
  return published;
  }

bool ObjVisual::isViewMissing() const {
  if(type==M_Mesh && mesh.component) return !published;
  const auto* proto=protoMesh();
  return (!proto->submeshId.empty() || proto->skinedNodesCount()!=0) && viewNodesCount()==0;
  }

size_t ObjVisual::viewNodesCount() const {
  return type==M_Mdl ? mdl.view->bodyNodesCount() : mesh.view.nodesCount()+(mesh.item ? mesh.item->nodesCount() : 0u);
  }

void ObjVisual::setupFracture(World& world, DynamicWorldTypes::Item& body) {
  auto source = body.fractureMesh();
  if(source==nullptr || type!=M_Mesh)
    return;
  fracture = std::make_shared<FractureView>();
  fracture->owner = this;
  fracture->geometry = FractureView::load(std::move(source),mesh.proto);
  for(const auto& batch:fracture->geometry->batches) {
    fracture->views.push_back(world.addView(batch.mesh.get()));
    fracture->views.back().setObjMatrix(hiddenFractureMatrix());
    fracture->views.back().setTextureCategory(Resources::TextureCategory::Static);
    fracture->views.back().setTexturePosition(Tempest::Vec3(renderMatrix[3][0],renderMatrix[3][1],renderMatrix[3][2]));
    }
  body.setFractureCallback([view=std::weak_ptr<FractureView>(fracture)](bool broken, const std::vector<Tempest::Matrix4x4>& matrices) {
    if(auto locked = view.lock())
      locked->update(broken,matrices);
    });
  }

float ObjVisual::setTextureOwner(const Tempest::Vec3& position, bool spatial) {
  if(type==M_Mesh)
    return (worldItem && mesh.item) ? mesh.item->setTextureOwner(position,spatial) : mesh.view.setTextureOwner(position,spatial);
  if(type==M_Mdl)
    return mdl.view->setTextureOwner(position,spatial);
  return std::numeric_limits<float>::infinity();
  }

bool ObjVisual::renderPosition(Tempest::Vec3& out) const {
  if(fracture && fracture->broken)
    return false;
  if(type==M_Pfx)
    return pfx && pfx->renderPosition(out);
  const auto& view = (type==M_Mesh && worldItem && mesh.item) ? mesh.item->view() : mesh.view;
  if(type==M_Mesh && !view.isEmpty()) {
    const auto m = view.node(0).position();
    out = Tempest::Vec3(m.at(3,0),m.at(3,1),m.at(3,2));
    return true;
    }
  return false;
  }

void ObjVisual::setSlotItem(ItemView&& itm, std::string_view slot) {
  if(type==M_Mdl)
    mdl.view->setSlotItem(std::move(itm), slot);
  }

void ObjVisual::setInteractive(Interactive* it) {
  switch(type) {
    case M_None:
    case M_Pfx:
      break;
    case M_Mdl:
      mdl.physic.setInteractive(it);
      break;
    case M_Mesh:
      mesh.physic.setInteractive(it);
      break;
    case M_Group:
      break;
    }
  }

const Animation::Sequence* ObjVisual::startAnimAndGet(std::string_view name, uint64_t tickCount, bool force) {
  if(type==M_Mdl) {
    return mdl.view->startAnimAndGet(name,tickCount,force);
    }
  return nullptr;
  }

bool ObjVisual::hasAnim(std::string_view name) const {
  if(type==M_Mdl)
    return mdl.view->hasAnim(name);
  return false;
  }

bool ObjVisual::updateAnimation(Npc* npc, Interactive* mobsi, World& world, uint64_t dt, bool force) {
  if(type==M_Mdl) {
    bool ret = mdl.view->updateAnimation(npc,mobsi,world,dt,force);
    if(ret)
      mdl.view->syncAttaches();
    return ret;
    }
  return false;
  }

void ObjVisual::stopLoopedEffects() {
  if(type==M_Mdl)
    mdl.view->stopLoopedEffects();
  }

void ObjVisual::processLayers(World& world) {
  if(type==M_Mdl) {
    mdl.view->processLayers(world);
    }
  }

bool ObjVisual::isAnimIdle() const {
  return type!=M_Mdl || !mdl.view->pose().hasLayerTransitions();
  }

bool ObjVisual::needsPoseUpdate() const {
  return type==M_Mdl && mdl.view->needsPoseUpdate();
  }

bool ObjVisual::isStaticIdle() const {
  return type!=M_Mdl || mdl.view->isStaticIdle();
  }

void ObjVisual::syncPhysics() {
  if(type==M_Mdl)
    mdl.physic.setPose(mdl.view->pose());
  if(type==M_Mesh)
    ;//mesh.physic.setObjMatrix(mesh.view.);
  }

const ProtoMesh* ObjVisual::protoMesh() const {
  if(type==M_Mdl)
    return mdl.proto;
  if(type==M_Mesh)
    return mesh.proto;
  return nullptr;
  }

std::string ObjVisual::animNames() const {
  return type==M_Mdl ? mdl.view->pose().animNames() : std::string();
  }

const Tempest::Matrix4x4& ObjVisual::bone(size_t i) const {
  if(type==M_Mdl)
    return mdl.view->pose().bone(i);
  static const Tempest::Matrix4x4 m;
  return m;
  }


size_t ObjVisual::probePhysicsBytes() const {
  if(type==M_Mdl) return mdl.physic.probeCpuBytes();
  if(type==M_Mesh) return mesh.physic.probeCpuBytes();
  return 0;
  }
