/*
 * swapchain.hpp - RAII wrapper over a VriSwapChain (acquire / present / resize).
 */
#pragma once

#include <cstdint>
#include <vector>

#include <vri/vri.h>

#include "vrf/core/math.hpp"
#include "vrf/core/result.hpp"

namespace vrf
{
    class RenderDevice;

    struct SwapchainDesc
    {
        VriWindowHandle window {};
        Extent2D        extent {};
        VriFormat       format      = VriFormat_BGRA8_UNORM;
        uint32_t        textureNum  = 3;
        VriPresentMode  presentMode = VriPresentMode_Fifo;
    };

    struct AcquireResult
    {
        uint32_t index     = 0;
        bool     outOfDate = false; // true: the caller should Resize() and skip this frame
    };

    class Swapchain
    {
    public:
        Swapchain() = default;
        ~Swapchain();

        Swapchain(const Swapchain&)            = delete;
        Swapchain& operator=(const Swapchain&) = delete;
        Swapchain(Swapchain&& other) noexcept;
        Swapchain& operator=(Swapchain&& other) noexcept;

        [[nodiscard]] static Expected<Swapchain> Create(RenderDevice& device, const SwapchainDesc& desc);

        [[nodiscard]] AcquireResult Acquire();
        // Returns false when the backend reports the swapchain as out of date or suboptimal at
        // present time; the image may not have reached the screen. Not all drivers report this
        // condition at Acquire, so the caller must treat false like AcquireResult::outOfDate and
        // rebuild.
        bool Present();
        // Rebuild the swapchain at `extent`. Returns false when the surface cannot back a swapchain
        // at the moment (zero extent, minimized, mid-resize transition). In that case the old
        // swapchain and Extent() are left unchanged, so that a caller comparing the window size
        // with Extent() keeps retrying until a rebuild succeeds.
        bool Resize(Extent2D extent);
        // Switch the present mode (Fifo = vsync, Immediate/Mailbox = uncapped). No backend can
        // change the mode of a live swapchain, so the swapchain is rebuilt: the device must be idle
        // beforehand, and anything holding the old textures (borrowed frame graph textures) must be
        // rebuilt afterwards, as for Resize. Returns false if the rebuild failed, in which case the
        // previous swapchain stays usable and the mode is unchanged. Returns true without
        // rebuilding if `mode` is already active.
        bool SetPresentMode(VriPresentMode mode);

        [[nodiscard]] VriTexture*    Texture(uint32_t index) const;
        [[nodiscard]] uint32_t       TextureCount() const noexcept { return static_cast<uint32_t>(m_textures.size()); }
        [[nodiscard]] VriFormat      Format() const noexcept { return m_format; }
        [[nodiscard]] Extent2D       Extent() const noexcept { return m_extent; }
        [[nodiscard]] VriPresentMode PresentMode() const noexcept { return m_desc.presentMode; }
        [[nodiscard]] VriSwapChain*  Handle() const noexcept { return m_swapchain; }

    private:
        void Reset() noexcept;
        void RefreshTextures();
        // Set m_extent to the backend's actual swapchain size, which the window system may have
        // changed from the requested one. Uses `requested` on backends without GetSwapChainExtent.
        void AdoptActualExtent(Extent2D requested);

        RenderDevice* m_device    = nullptr;
        VriSwapChain* m_swapchain = nullptr;
        VriFormat     m_format    = VriFormat_Unknown;
        Extent2D      m_extent {};
        // The desc this swapchain was built from, kept so SetPresentMode can rebuild with
        // everything else (window, format, texture count) unchanged.
        SwapchainDesc            m_desc {};
        std::vector<VriTexture*> m_textures;
    };
} // namespace vrf
