/*
 * render_device.hpp - RAII owner of a VriDevice plus its cached interface tables.
 *
 * The C++ layer that VRI's own vri.hpp leaves to the client. It runs the device creation sequence
 * (vriCreateDevice, vriGetInterface for the core and swapchain tables, GetDeviceDesc, GetQueue),
 * caches the core and swapchain function tables, and passes them to the swapchain, frame and
 * builder helpers.
 */
#pragma once

#include <cstdint>

#include <vri/vri.h>

#include "vrf/core/result.hpp"

namespace vrf
{
    enum class GraphicsApi
    {
        Auto, // VRI selects the best available backend
        Vulkan,
        WebGPU,
        OpenGL,
        D3D12,
        Metal
    };

    struct RenderDeviceDesc
    {
        GraphicsApi api             = GraphicsApi::Auto;
        bool        validation      = true;
        uint64_t    enabledFeatures = 0;       // bitset of VriFeatureBits (best-effort)
        const void* nativeDisplay   = nullptr; // from Window::NativeDisplay(); needed by native GLES on Wayland
        // Native creation hooks (VriVulkanCreateHooks*) for OpenXR's XR_KHR_vulkan_enable2, which
        // must interpose vkCreateInstance and vkCreateDevice. Set from
        // vrf::xr::XrSystem::VulkanCreateHooks(); the pointee must outlive Create().
        const void* nativeCreateInfo = nullptr;
    };

    class RenderDevice
    {
    public:
        RenderDevice() = default;
        ~RenderDevice();

        RenderDevice(const RenderDevice&)            = delete;
        RenderDevice& operator=(const RenderDevice&) = delete;
        RenderDevice(RenderDevice&& other) noexcept;
        RenderDevice& operator=(RenderDevice&& other) noexcept;

        [[nodiscard]] static Expected<RenderDevice> Create(const RenderDeviceDesc& desc);

        [[nodiscard]] VriDevice*                   Handle() const noexcept { return m_device; }
        [[nodiscard]] const VriCoreInterface&      Core() const noexcept { return m_core; }
        [[nodiscard]] const VriSwapChainInterface& Swap() const noexcept { return m_swap; }
        [[nodiscard]] VriQueue*                    GraphicsQueue() const noexcept { return m_graphicsQueue; }
        // The queue for a workload type. Returns the graphics queue when the backend exposes no
        // dedicated compute or transfer queue (Metal, MoltenVK), so a submission is always
        // possible.
        [[nodiscard]] VriQueue* Queue(VriQueueType type) const noexcept
        {
            switch (type)
            {
                case VriQueueType_Compute:
                    return m_computeQueue;
                case VriQueueType_Transfer:
                    return m_transferQueue;
                default:
                    return m_graphicsQueue;
            }
        }
        // Whether the backend provides a physically distinct compute queue, which permits
        // asynchronous compute and DMA transfer.
        [[nodiscard]] bool HasDedicatedComputeQueue() const noexcept { return m_computeQueue != m_graphicsQueue; }
        [[nodiscard]] bool HasDedicatedTransferQueue() const noexcept { return m_transferQueue != m_graphicsQueue; }
        [[nodiscard]] const VriDeviceDesc* Desc() const noexcept { return m_desc; }
        [[nodiscard]] VriGraphicsAPI       Api() const noexcept { return m_api; }
        [[nodiscard]] const char*          ApiName() const noexcept;

        [[nodiscard]] explicit operator bool() const noexcept { return m_device != nullptr; }

        void WaitIdle() const;

    private:
        RenderDevice(VriDevice*                   device,
                     const VriCoreInterface&      core,
                     const VriSwapChainInterface& swap,
                     VriQueue*                    graphicsQueue,
                     const VriDeviceDesc*         desc,
                     VriGraphicsAPI               api) noexcept;

        void Reset() noexcept;

        VriDevice*            m_device        = nullptr;
        VriCoreInterface      m_core          = {};
        VriSwapChainInterface m_swap          = {};
        VriQueue*             m_graphicsQueue = nullptr;
        VriQueue*             m_computeQueue  = nullptr; // == graphics when no dedicated queue
        VriQueue*             m_transferQueue = nullptr; // == graphics when no dedicated queue
        const VriDeviceDesc*  m_desc          = nullptr;
        VriGraphicsAPI        m_api           = VriGraphicsAPI_None;
    };
} // namespace vrf
