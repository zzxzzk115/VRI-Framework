/*
 * transient_resources.hpp - pooled allocator for frame graph textures/buffers.
 *
 * Resources are keyed by their Desc hash and recycled across frames; entries
 * idle for kMaxIdleFrames are destroyed by update(). With N frames in flight a
 * released host-visible resource may still be read by the GPU, so entries only
 * become reusable framesInFlight-1 frames after release.
 */
#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "vrf/fg/buffer.hpp"
#include "vrf/fg/texture.hpp"

namespace vrf
{
    class RenderDevice;
}

namespace vrf::fg
{
    class TransientResources
    {
    public:
        explicit TransientResources(RenderDevice&, uint32_t framesInFlight = 1);
        TransientResources(const TransientResources&)     = delete;
        TransientResources(TransientResources&&) noexcept = delete;
        ~TransientResources()                             = default;

        TransientResources& operator=(const TransientResources&)     = delete;
        TransientResources& operator=(TransientResources&&) noexcept = delete;

        struct MemoryStats
        {
            uint64_t textures {0}; // approximate bytes of everything the pool holds
            uint64_t buffers {0};
            // Bytes alive at the same time. acquire and release bracket the frame graph's first
            // and last use of a resource, so the running sum between them is the peak concurrent
            // working set and needs no lifetime analysis. The difference between this figure and
            // the pool total above bounds what aliasing could save: pooling already recycles a
            // desc across passes, so only resources with different descs can overlap.
            uint64_t texturesPeak {0}; // max concurrent, previous complete frame
            uint64_t buffersPeak {0};
            uint64_t texturesLive {0}; // currently acquired
            uint64_t buffersLive {0};
        };
        [[nodiscard]] MemoryStats getStats() const;

        // Advance one frame: age pooled entries, evict stale ones.
        void update();

        // Destroy every idle pooled resource immediately instead of letting update() age it
        // out. Intended for a wholesale change of the working set, such as a render-resolution
        // or mode switch, where the stale-extent set would otherwise coexist with its
        // replacement for kMaxIdleFrames (doubling the memory peak) and then be destroyed in
        // a single frame (a visible stall). The caller must have drained the device, so that
        // no pooled resource is still referenced by an in-flight frame.
        void purge();

        [[nodiscard]] Texture* acquireTexture(const Texture::Desc&);
        void                   releaseTexture(const Texture::Desc&, Texture*);

        [[nodiscard]] Buffer* acquireBuffer(const Buffer::Desc&);
        void                  releaseBuffer(const Buffer::Desc&, Buffer*);

    private:
        RenderDevice& m_device;
        uint32_t      m_framesInFlight;
        uint64_t      m_frame {0};

        // Bytes currently acquired, the running max within the frame being recorded, and the
        // completed frame's max. Approximate in the same way as approximateSize().
        uint64_t m_liveTextures {0}, m_peakTextures {0}, m_lastPeakTextures {0};
        uint64_t m_liveBuffers {0}, m_peakBuffers {0}, m_lastPeakBuffers {0};

        template<class T>
        struct Pool
        {
            struct Entry
            {
                T*       resource {nullptr};
                uint64_t releasedAt {0}; // frame index at release
            };
            std::vector<std::unique_ptr<T>>                     resources;
            std::unordered_map<std::size_t, std::vector<Entry>> entryGroups;
        };
        Pool<Texture> m_textures;
        Pool<Buffer>  m_buffers;
    };
} // namespace vrf::fg
