#pragma once

#include "probe.h"

#include <acl/core/ansi_allocator.h>
#include <acl/core/sample_rounding_policy.h>
#include <acl/core/track_writer.h>
#include <acl/compression/compress.h>
#include <acl/compression/transform_error_metrics.h>
#include <acl/decompression/decompress.h>

#include <memory>
#include <stdexcept>

// Offline comparison only. Count requested ACL bytes, including the temporary
// QVV tracks, encoder workspace and final block, excluding allocator padding.
struct AclBlock {
  struct Context {
    acl::decompression_context<acl::default_transform_decompression_settings> decoder;
    };

  explicit AclBlock(const Clip& clip) {
    if(clip.frames==0 || clip.frames>UINT32_MAX || clip.count()==0 || clip.count()>UINT32_MAX ||
       clip.parent.size()!=clip.count() || clip.samples.size()!=clip.count()*clip.frames ||
       !(clip.fps>0 && std::isfinite(clip.fps)))
      throw std::runtime_error("Invalid ACL clip dimensions in "+clip.name);
    acl::track_array_qvvf tracks(memory,uint32_t(clip.count()));
    for(uint32_t i=0;i<clip.count();++i) {
      if(clip.parent[i]<-1 || clip.parent[i]>=int(i))
        throw std::runtime_error("Expected parent-first bones in "+clip.name);
      acl::track_desc_transformf desc;
      desc.output_index=i;
      desc.parent_index=clip.parent[i]<0 ? acl::k_invalid_track_index : uint32_t(clip.parent[i]);
      desc.precision=0.01f;
      desc.shell_distance=10.f;
      auto track=acl::track_qvvf::make_reserve(desc,memory,uint32_t(clip.frames),clip.fps);
      for(uint32_t frame=0;frame<clip.frames;++frame) {
        const auto& key=clip.samples[frame*clip.count()+i];
        const auto& q=key.rotation;
        const auto& p=key.position;
        if(!(q.w*q.w+q.x*q.x+q.y*q.y+q.z*q.z>1e-12f))
          throw std::runtime_error("Invalid ACL quaternion in "+clip.name);
        auto& transform=track[frame];
        // Jivat's mulSampleDirect applies the conjugate of RTM's rotation.
        // Convert before ACL evaluates error through the parent hierarchy.
        transform.rotation=rtm::quat_normalize(rtm::quat_set(-q.x,-q.y,-q.z,q.w));
        transform.translation=rtm::vector_set(p.x,p.y,p.z,0.f);
        transform.scale=rtm::vector_set(1.f);
        if(!rtm::quat_is_finite(transform.rotation) || !rtm::vector_is_finite3(transform.translation))
          throw std::runtime_error("Non-finite ACL key in "+clip.name);
        }
      tracks[i]=std::move(track);
      }

    acl::qvvf_transform_error_metric metric;
    auto settings=acl::get_default_compression_settings();
    settings.error_metric=&metric;
    // The engine selects adjacent keys, including the loop boundary and
    // neighbours for cubic curves. Preserve the exact input time grid.
    settings.optimize_loops=false;
    settings.keyframe_stripping.strip_trivial=false;
    acl::output_stats stats;
    acl::compressed_tracks* block=nullptr;
    const auto error=acl::compress_track_list(memory,tracks,settings,block,stats);
    data.reset(block);
    if(error.any()) throw std::runtime_error(clip.name+": "+error.c_str());
    if(!data || data->is_valid(true).any() || data->get_num_samples_per_track()!=clip.frames ||
       data->get_num_tracks()!=clip.count())
      throw std::runtime_error("Invalid ACL output in "+clip.name);
    }

  size_t bytes() const { return data->get_size(); }
  float fps() const { return data->get_sample_rate(); }
  size_t peak() const { return memory.high; }

  void read(Context& context,size_t frame,Sample* out) const {
    seek(context,frame);
    Writer<false> writer;
    writer.out=out;
    context.decoder.decompress_tracks(writer);
    }

  void readOne(Context& context,size_t frame,size_t bone,Sample& out) const {
    if(bone>=data->get_num_tracks()) throw std::out_of_range("ACL bone index");
    seek(context,frame);
    Writer<true> writer;
    writer.out=&out;
    context.decoder.decompress_track(uint32_t(bone),writer);
    }

  private:
    void seek(Context& context,size_t frame) const {
      auto& decoder=context.decoder;
      if((!decoder.is_initialized() || !decoder.is_bound_to(*data)) && !decoder.initialize(*data))
        throw std::runtime_error("Cannot initialize ACL decoder");
      if(frame>=data->get_num_samples_per_track()) throw std::out_of_range("ACL frame index");
      decoder.seek(float(frame)/data->get_sample_rate(),acl::sample_rounding_policy::nearest);
      }

    template<bool single>
    struct Writer : acl::track_writer {
      Sample* out;
      static constexpr bool skip_all_scales() { return true; }
      void RTM_SIMD_CALL write_rotation(uint32_t i,rtm::quatf_arg0 rotation) {
        const auto q=rtm::quat_conjugate(rotation);
        out[single ? 0 : i].rotation={rtm::quat_get_w(q),rtm::quat_get_x(q),rtm::quat_get_y(q),rtm::quat_get_z(q)};
        }
      void RTM_SIMD_CALL write_translation(uint32_t i,rtm::vector4f_arg0 p) {
        out[single ? 0 : i].position={rtm::vector_get_x(p),rtm::vector_get_y(p),rtm::vector_get_z(p)};
        }
      };

    struct Counter : acl::ansi_allocator {
      size_t live=0,high=0;
      void* allocate(size_t size,size_t alignment) override {
        void* p=ansi_allocator::allocate(size,alignment);
        if(!p && size) throw std::bad_alloc();
        live+=size;
        high=std::max(high,live);
        return p;
        }
      void deallocate(void* p,size_t size) override {
        if(p) live-=size;
        ansi_allocator::deallocate(p,size);
        }
      } memory;

    struct Release {
      Counter& owner;
      void operator()(acl::compressed_tracks* p) const { owner.deallocate(p,p->get_size()); }
      };
    std::unique_ptr<acl::compressed_tracks,Release> data{nullptr,Release{memory}};
  };
