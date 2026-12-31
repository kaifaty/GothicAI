// Internal to clustervoxels.cpp. A region owns a disjoint set of source
// placements. Only its parent can combine optical depth with a sibling.
struct CrownNode {
  uint32_t group = 0;
  uint32_t branch = 0;
  size_t   first = 0, end = 0, bytes = 0;
  };

uint32_t crownBranch(const BuildOptions& config, uint32_t cluster) {
  const uint32_t id = config.shootIds[cluster];
  if(id==0 || id>config.crownSkin.size())
    throw std::invalid_argument("Missing crown placement");
  const auto& s = config.crownSkin[id-1];
  return (uint32_t(s.first)<<12) | s.second;
  }

std::vector<CrownNode> crownLeaves(const BuildOptions& config, std::span<const uint32_t> regions,
                                   uint32_t firstGroup, uint32_t count) {
  std::vector<CrownNode> leaves(count);
  for(size_t i=0; i<regions.size(); ++i) {
    auto& n = leaves.at(regions[i]);
    n.group = firstGroup+regions[i];
    n.branch = config.crownSkin[i].first;
    }
  return leaves;
  }

// Common ancestors rotate both poses equally. The distance between them
// is bounded by the sum of the chords on the two paths to the LCA.
std::vector<uint16_t> crownMotionBounds(const BuildOptions& config,
                                       float step) {
  const auto bones = config.rigBones;
  if(!ClusterPages::validateTreeRig(bones))
    throw std::invalid_argument("Invalid crown skeleton");
  std::vector<uint16_t> result(config.instances.size(),KeepBothBones);
  const float padding = step*float(1u<<(CrownLevels-1u));
  for(size_t i=0; i<result.size(); ++i) {
    const auto& skin = config.crownSkin[i];
    if(skin.first>=bones.size() || skin.second>=bones.size() || skin.first>=NoBone || skin.second>=NoBone)
      throw std::invalid_argument("Invalid crown bone");
    const auto& src = config.instances[i];
    ClusterLod::Point lo {Infinity,Infinity,Infinity}, hi {-Infinity,-Infinity,-Infinity};
    for(const auto& v : src.vertices)
      for(size_t j=0; j<3; ++j) {
        lo[j] = std::min(lo[j],v.position[j]);
        hi[j] = std::max(hi[j],v.position[j]);
        }
    double worst = 0;
    for(unsigned k=0; k<8; ++k) {
      double p[3] {};
      for(size_t a=0; a<3; ++a) {
        p[a] = src.transform[4*a+3];
        for(size_t b=0; b<3; ++b)
          p[a] += double(src.transform[4*a+b])*double(k&(1u<<b) ? hi[b] : lo[b]);
        }
      double travel = 0;
      uint32_t a = skin.first, b = skin.second;
      while(a!=b) {
        auto& idx = a>b ? a : b;
        const auto& bone = bones[idx];
        const auto& c = bone.pivot;
        const double radius = std::hypot(p[0]-c[0],p[1]-c[1],p[2]-c[2])+std::sqrt(3.)*padding;
        travel += 2.*radius*std::sin(0.5*ClusterPages::TreeWindAngleLimit.at(bone.kind));
        idx = bone.parent;
        }
      worst = std::max(worst,travel);
      }
    const double delta = double(std::min<unsigned>(skin.weight,255u-skin.weight))/255.;
    result[i] = uint16_t(std::min<double>(KeepBothBones,std::ceil(32.*delta*worst)));
    }
  return result;
  }

// Keep the centre of the actual triangle area in this cell, including
// contributions from both sides of a group merge. The sphere is clipped
// by the cell in the rasterizer. Its cross-section scales with coverage.
uint16_t crownSurface(const VoxelAccum& a, const ClusterLod::Point& origin,
                      float step, Int3 brick, uint32_t bit) {
  const int32_t p[] = {brick.x,brick.y,brick.z};
  uint32_t code = 0;
  for(uint32_t axis=0; axis<3; ++axis) {
    const int32_t cell = p[axis]*4 + int32_t((bit>>(axis*2))&3u);
    const double u = (a.moment[axis]/a.areaSum-double(origin[axis]))/double(step)-cell;
    code |= uint32_t(std::clamp(std::floor(u*16.),0.,15.))<<(4*axis);
    }
  const double radius = 0.78*std::sqrt(isotropicCov(a));
  const auto size = uint32_t(std::clamp(std::round(radius*24.),1.,16.));
  return uint16_t(code | ((size-1u)<<12));
  }

// Opposite triangle windings and flipped edges have the same outer product.
// Power iteration starts on the strongest diagonal of this symmetric tensor.
uint32_t crownAxis(const VoxelAccum& cell) {
  const auto& m = cell.axes;
  std::array<double,3> n {};
  n[size_t(std::max_element(m,m+3)-m)] = 1.;
  for(unsigned k=0; k<6; ++k) {
    const double x = n[0]*m[0]+n[1]*m[3]+n[2]*m[5];
    const double y = n[0]*m[3]+n[1]*m[1]+n[2]*m[4];
    const double z = n[0]*m[5]+n[1]*m[4]+n[2]*m[2];
    // Keep spherical coverage where no axis explains two thirds of the
    // original surface area, including end caps and other broad faces.
    if(k==5 && x*n[0]+y*n[1]+z*n[2] < (2./3.)*cell.areaSum)
      return 0u;
    const double len = std::sqrt(x*x+y*y+z*z);
    if(len==0.)
      return 0u;
    n = {x/len,y/len,z/len};
    }
  // An axis has no sign, so use the positive Z octahedral hemisphere.
  const double scale = (n[2]<0. ? -32767. : 32767.)/(std::abs(n[0])+std::abs(n[1])+std::abs(n[2]));
  const uint32_t x = uint16_t(std::lround(n[0]*scale));
  const uint32_t y = uint16_t(std::lround(n[1]*scale));
  // The opposite pole represents the same axis without using the zero sentinel.
  return x==0u && y==0u ? 0x7fff7fffu : x | (y<<16u);
  }

// One surviving sample retains its source skin. Different bindings in the
// same 4^3 block get disjoint masks, never an averaged pair of joints.
void crownBricks(const BuildOptions& config, Int3 bc, const std::array<const VoxelAccum*,64>& cells,
                 uint64_t mask, std::span<const uint16_t> errors, std::vector<BuiltBrickEntry>& out,
                 const ClusterLod::Point& origin, float step) {
  while(mask!=0) {
    const auto source = cells[size_t(std::countr_zero(mask))]->ownerHint;
    const auto skin = config.crownSkin[source];
    uint64_t same = 0;
    for(auto bits=mask; bits; bits &= bits-1) {
      const auto bit = std::countr_zero(bits);
      const auto other = cells[size_t(bit)]->ownerHint;
      if(config.crownSkin[other]==skin && errors[other]==errors[source])
        same |= uint64_t(1)<<bit;
      }
    auto& entry = out.emplace_back();
    buildBrickFromCellMap(bc,cells,same,config.baseRoughness,entry);
    auto& b = entry.brick;
    b.boneId = skin.first;
    b.secondBone = skin.second;
    b.weight = skin.weight;
    b.motionError = config.adaptiveMotion ? errors[source] : KeepBothBones;
    b.surfaces.reserve(b.voxelAttrs.size());
    if(config.orientedSurfaces)
      b.surfaceAxes.reserve(b.voxelAttrs.size());
    for(auto bits=same; bits; bits &= bits-1) {
      const auto bit = uint32_t(std::countr_zero(bits));
      b.surfaces.push_back(crownSurface(*cells[bit],origin,step,bc,bit));
      if(config.orientedSurfaces)
        b.surfaceAxes.push_back(crownAxis(*cells[bit]));
      }
    mask ^= same;
    }
  }

void combineCrownCells(VoxelAccum& a, const VoxelAccum& b) {
  a.areaSum += b.areaSum;
  for(size_t i=0; i<6; ++i)
    a.axes[i] += b.axes[i];
  a.covX = 1.-(1.-a.covX)*(1.-b.covX);
  a.covY = 1.-(1.-a.covY)*(1.-b.covY);
  a.covZ = 1.-(1.-a.covZ)*(1.-b.covZ);
  for(size_t i=0; i<3; ++i) {
    a.moment[i] += b.moment[i];
    a.albedoLin[i] += b.albedoLin[i];
    a.normalSum[i] += b.normalSum[i];
    }
  a.opennessSum += b.opennessSum;
  if(b.areaSum>a.ownerWeight) {
    a.ownerHint = b.ownerHint;
    a.ownerWeight = b.areaSum;
    }
  }

void packCrownLevel(BuildResult& result, std::vector<CrownNode>& nodes, VoxelGrid& grid,
                    std::vector<BuiltBrickEntry>& bricks, const ClusterLod::Point& origin,
                    float step, float posStep, uint32_t material, uint32_t level,
                    const ClusterLod::Point& lo, const ClusterLod::Point& hi,
                    uint32_t index, float errMult, std::span<const ClusterPages::TreeBone> bones) {
  auto& groups = result.graph.groups;
  auto& clusters = result.voxelClusters;
  const size_t first = clusters.size();
  std::vector<std::vector<BuiltBrickEntry>> parts(nodes.size());
  for(auto& b : bricks)
    parts.at(b.brickCoord.region).push_back(std::move(b));
  for(size_t i=0; i<nodes.size(); ++i) {
    auto& node = nodes[i];
    node.first = clusters.size();
    packBricksIntoClusters(parts[i],origin,step,posStep,material,level,node.group,lo,hi,clusters);
    node.end = clusters.size();
    if(node.first==node.end)
      throw std::runtime_error("Missing coarse side of a crown transition");
    auto& bounds = groups[node.group].bounds;
    for(size_t c=node.first; c<node.end; ++c) {
      // Use precisely the same wind-padded sphere as the compressed page.
      auto& vc = clusters[c];
      ClusterPages::InPageCluster header {};
      std::vector<uint32_t> body, attrs;
      encodeVoxelClusterToWords(vc,posStep,bones,0,header,body,attrs);
      vc.bounds = header.bounds;
      bounds = mergeSpheres(bounds,header.bounds);
      node.bytes += (body.size()+attrs.size())*4+sizeof(header)+sizeof(ClusterPages::InPageGroup)+4;
      }
    }
  result.levelMetrics[index].clusterCount = uint32_t(clusters.size()-first);
  const bool terminal = index+1==CrownLevels;
  std::vector<uint32_t> mortons(nodes.size());
  for(size_t i = 0u; i < nodes.size(); ++i)
    mortons[i] = morton3D(groups[nodes[i].group].bounds.center, lo, hi);
  std::vector<uint32_t> order(nodes.size()), parent(nodes.size());
  std::iota(order.begin(), order.end(), 0u);
  std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
    if(index <= 1 && nodes[a].branch != nodes[b].branch)
      return nodes[a].branch < nodes[b].branch;
    return mortons[a] < mortons[b];
    });

  // Never split the coarse side of a single replacement across parents.
  // Keep page room for the header and group directory. The terminal set
  // may span multiple pinned root pages and is always resident together.
  std::vector<CrownNode> next;
  for(size_t start=0; start<order.size();) {
    const auto branch = nodes[order[start]].branch;
    const uint32_t group = uint32_t(groups.size());
    ClusterLod::Sphere bounds {{},-1.f};
    size_t bytes = 0;
    float error = 2.f*step*errMult;
    size_t end = start;
    for(; end<order.size(); ++end) {
      const auto& n = nodes[order[end]];
      if(!terminal && end!=start &&
         (bytes+n.bytes>ClusterPages::PageSizeBytes-256 || (index==0 && branch!=n.branch) ||
          (index<3 && end-start>=8)))
        break;
      bytes += n.bytes;
      parent[order[end]] = uint32_t(next.size());
      bounds = mergeSpheres(bounds,groups[n.group].bounds);
      error = std::max(error,groups[n.group].errorCm);
      for(size_t c=n.first; c<n.end; ++c)
        clusters[c].parentGroup = group;
      }
    groups.push_back({bounds,terminal ? Infinity : error});
    next.push_back({group,branch});
    start = end;
    }
  if(terminal)
    return;
  // Pool the *continuous* source contributions first. Two children can
  // contribute to the same cell, including when one lost its binary bit.
  std::vector<Int3> keys;
  keys.reserve(grid.size());
  for(const auto& kv : grid)
    keys.push_back(kv.first);
  std::sort(keys.begin(), keys.end());

  VoxelGrid merged;
  merged.reserve(grid.size());
  for(const Int3& k : keys) {
    auto entry = grid.extract(k);
    entry.key().region = parent[k.region];
    entry.mapped().ownerWeight = entry.mapped().areaSum;
    auto res = merged.insert(std::move(entry));
    if(!res.inserted)
      combineCrownCells(res.position->second, res.node.mapped());
    }
  grid = downsampleGrid2x(merged);
  nodes = std::move(next);
  }
