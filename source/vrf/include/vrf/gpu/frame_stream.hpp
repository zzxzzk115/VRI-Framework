/*
 * frame_stream.hpp - N-frames-in-flight command machinery.
 *
 * The synchronous Frame (frame.hpp) submits and waits every frame. That suits a simple present loop
 * but not a loop in which the CPU records frame N+1 while the GPU draws frame N (desktop
 * pipelining, XR frame loops paced by xrWaitFrame). FrameStream keeps one command allocator and
 * command buffer per slot and a single timeline fence: Begin() waits only for the value this slot
 * signalled on its previous use, and Submit() signals and returns without blocking.
 *
 * FrameIndex() cycles through 0..framesInFlight-1. It indexes per-frame resources (transient rings,
 * descriptor allocator pools) that must not be recycled while a submitted frame still reads them.
 */
#pragma once

#include <cstdint>
#include <vector>

#include <vri/vri.h>

#include "vrf/core/result.hpp"

namespace vrf
{
    class RenderDevice;

    class FrameStream
    {
    public:
        FrameStream() = default;
        ~FrameStream();

        FrameStream(const FrameStream&)            = delete;
        FrameStream& operator=(const FrameStream&) = delete;
        FrameStream(FrameStream&& other) noexcept;
        FrameStream& operator=(FrameStream&& other) noexcept;

        // queueType selects the queue the stream records for and submits to. The device aliases
        // compute and transfer to graphics when no dedicated queue exists, so a compute stream can
        // always be created. Cross-queue pipelining connects two streams through the wait list of
        // Submit() together with Fence() and SubmittedValue().
        [[nodiscard]] static Expected<FrameStream>
        Create(RenderDevice& device, uint32_t framesInFlight = 2, VriQueueType queueType = VriQueueType_Graphics);

        // Wait until this slot's previous submission has completed (no wait on first use), reset
        // its allocator and open its command buffer.
        [[nodiscard]] VriCommandBuffer* Begin();

        // Close and submit the current slot's command buffer, signalling the timeline, then advance
        // to the next slot without waiting. `waits` lists GPU-side timeline waits the submission
        // blocks on (another stream's Fence() at a SubmittedValue()); this is the cross-queue
        // dependency mechanism.
        void Submit(const VriFenceSubmitDesc* waits = nullptr, uint32_t waitNum = 0);

        // This stream's timeline fence and the value signalled by its most recent Submit() (0
        // before the first). Together they form the wait another stream passes to its own Submit().
        [[nodiscard]] VriFence* Fence() const noexcept { return m_fence; }
        [[nodiscard]] uint64_t  SubmittedValue() const noexcept { return m_nextValue; }

        // Block until every submitted frame has completed (shutdown, resize).
        void WaitAll();

        [[nodiscard]] uint32_t FrameIndex() const noexcept { return m_slotIndex; }
        [[nodiscard]] uint32_t FramesInFlight() const noexcept { return static_cast<uint32_t>(m_slots.size()); }
        [[nodiscard]] VriCommandBuffer* Cmd() const noexcept
        {
            return m_slots.empty() ? nullptr : m_slots[m_slotIndex].cmd;
        }

    private:
        void Reset() noexcept;

        struct Slot
        {
            VriCommandAllocator* alloc {nullptr};
            VriCommandBuffer*    cmd {nullptr};
            uint64_t             submittedValue {0}; // timeline value signalled by this slot's last submit
        };

        RenderDevice*     m_device = nullptr;
        std::vector<Slot> m_slots;
        VriFence*         m_fence     = nullptr;
        uint64_t          m_nextValue = 0;
        uint32_t          m_slotIndex = 0;
        VriQueueType      m_queueType = VriQueueType_Graphics;
    };
} // namespace vrf
