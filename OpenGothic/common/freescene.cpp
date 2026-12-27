#include "freescene.h"
#include "resources.h"

#include "graphics/worldview.h"
#include "graphics/mesh/submesh/packedmesh.h"

#include <stdexcept>
#include <utility>

SceneLandscape::SceneLandscape(const ChunkTable& table, asset::WorldMesh mesh, std::string_view sky) {
  if(table.entries.empty() || mesh.vertices.empty())
    throw std::runtime_error("Prepared scene has no landscape");
  chunks = ChunkResidency::create(table);
  if(!chunks)
    throw std::runtime_error("Scene landscape requires chunk streaming");
  if(Resources::isHeadless())
    return;

  startup.begin();
  {
    // the ground's materials decoded before its chunks are published
    const auto map = PackedMesh::landscapeMaterialMap(mesh);
    Resources::TextureLoadScope scope(true);
    std::vector<bool> loaded(mesh.materials.size());
    for(auto id:mesh.polygons.material_indices) {
      id = map[id];
      if(!loaded[id]) {
        Resources::loadMaterial(mesh.materials[id], true);
        loaded[id] = true;
        }
      }
  }
  // WorldView of the bounds and the sky only: no World. The sky and the fog take the observer's height from the
  // lowest vertex of the ground.
  wview = std::make_unique<WorldView>(PackedMesh::landscapeBbox(mesh), sky);
  wview->setTextureResidency(chunks.get());
  wview->startLandscapeStreaming(std::move(mesh), *chunks, 0);
  }

SceneLandscape::~SceneLandscape() = default;

void SceneLandscape::update(const Camera& camera, const Tempest::Vec3& at) {
  if(!wview) {
    chunks->update(at, camera.originLwc(), camera.zFar());
    return;
    }
  Resources::setTextureView(float(camera.viewportHeight()), camera.fovY());
  wview->prepareLandscapeWork();
  chunks->setLookAhead(Resources::textureLookAhead());
  chunks->update(at, camera.originLwc(), camera.zFar());
  wview->finishLandscapeUpdate();
  if(loadingPending) {
    wview->flushTextureDemand();
    startup.end();
    Resources::finishTextureLoading();
    loadingPending = false;
    }
  else if(chunks->viewJumped() && Resources::textureScreenMips()) {
    wview->flushTextureDemand();
    Resources::completeTextureJump();
    }
  Resources::updateTextures(chunks.get());
  }

FreeScene::FreeScene(const std::filesystem::path& directory, std::string_view sky, const Tempest::Vec3& eye)
  : landscape(table, readWorldChunks(directory, {}, &table), sky) {
  cam.setPosition(eye);
  cam.setMarvinMode(Camera::M_Free);
  }

void FreeScene::tick(uint64_t dt) {
  if(dt==0)
    return;
  ticks += dt;
  timeMs += dt;
  cam.tick(dt);
  }

void FreeScene::updateLandscape() {
  landscape.update(cam, cam.originLwc());
  }

FreeScene::State FreeScene::save() const {
  return {ticks, timeMs, cam.saveState()};
  }

void FreeScene::restore(const State& state) {
  ticks = state.ticks;
  timeMs = state.timeMs;
  cam.setSaveState(state.camera);
  cam.markCut();
  }
