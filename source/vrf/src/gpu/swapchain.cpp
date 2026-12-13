#include "vrf/gpu/swapchain.hpp"

#include <utility>

#include "vrf/gpu/render_device.hpp"

namespace vrf
{
    Swapchain::Swapchain(Swapchain&& other) noexcept :
        m_device(std::exchange(other.m_device, nullptr)), m_swapchain(std::exchange(other.m_swapchain, nullptr)),
        m_format(other.m_format), m_extent(other.m_extent), m_desc(other.m_desc),
        m_textures(std::move(other.m_textures))
    {}

    Swapchain& Swapchain::operator=(Swapchain&& other) noexcept
    {
        if (this != &other)
        {
            Reset();
            m_device    = std::exchange(other.m_device, nullptr);
            m_swapchain = std::exchange(other.m_swapchain, nullptr);
            m_format    = other.m_format;
            m_extent    = other.m_extent;
            m_desc      = other.m_desc;
            m_textures  = std::move(other.m_textures);
        }
        return *this;
    }

    Swapchain::~Swapchain() { Reset(); }

    void Swapchain::Reset() noexcept
    {
        if (m_swapchain && m_device)
            m_device->Swap().DestroySwapChain(m_swapchain);
        m_swapchain = nullptr;
        m_textures.clear();
    }

    void Swapchain::RefreshTextures()
    {
        VriTexture* textures[8] = {};
        uint32_t    count       = 8;
        m_device->Swap().GetSwapChainTextures(m_swapchain, textures, &count);
        m_textures.assign(textures, textures + count);
    }

    void Swapchain::AdoptActualExtent(const Extent2D requested)
    {
        // The window system determines the actual swapchain size (Vulkan surface currentExtent),
        // and during rapid resizes the caller's window metrics lag behind it. Extent() is used for
        // render areas and viewports, so it must reflect the actual backbuffer; a render area
        // larger than the attachment is undefined behavior.
        m_extent = requested;
        if (m_device->Swap().GetSwapChainExtent != nullptr)
        {
            uint32_t width = 0, height = 0;
            if (m_device->Swap().GetSwapChainExtent(m_swapchain, &width, &height) == VriResult_Success && width != 0 &&
                height != 0)
            {
                m_extent = {width, height};
            }
        }
    }

    Expected<Swapchain> Swapchain::Create(RenderDevice& device, const SwapchainDesc& desc)
    {
        VriSwapChainDesc scd {};
        scd.window      = desc.window;
        scd.queue       = device.GraphicsQueue();
        scd.format      = desc.format;
        scd.width       = desc.extent.width;
        scd.height      = desc.extent.height;
        scd.textureNum  = desc.textureNum;
        scd.presentMode = desc.presentMode;

        VriSwapChain*   handle = nullptr;
        const VriResult r      = device.Swap().CreateSwapChain(device.Handle(), &scd, &handle);
        if (r != VriResult_Success)
            return MakeError(r, "Swapchain::Create", "CreateSwapChain failed");

        Swapchain swapchain;
        swapchain.m_device    = &device;
        swapchain.m_swapchain = handle;
        swapchain.m_format    = desc.format;
        swapchain.m_desc      = desc;
        swapchain.AdoptActualExtent(desc.extent);
        swapchain.RefreshTextures();
        return swapchain;
    }

    AcquireResult Swapchain::Acquire()
    {
        uint32_t        index = 0;
        const VriResult r     = m_device->Swap().AcquireNextTexture(m_swapchain, nullptr, 0, &index);
        if (r == VriResult_OutOfDate)
            return {0, true};
        return {index, false};
    }

    bool Swapchain::Present() { return m_device->Swap().Present(m_swapchain, nullptr, 0) == VriResult_Success; }

    bool Swapchain::Resize(Extent2D extent)
    {
        if (extent.IsZero())
            return false;
        // The stored state is updated only when the backend has rebuilt the swapchain. On failure
        // (minimized surface, transient zero currentExtent during a resize) the backend keeps the
        // old swapchain, so the old state is kept as well.
        if (m_device->Swap().Resize(m_swapchain, extent.width, extent.height) != VriResult_Success)
            return false;
        AdoptActualExtent(extent);
        RefreshTextures();
        m_desc.extent = m_extent;
        return true;
    }

    bool Swapchain::SetPresentMode(VriPresentMode mode)
    {
        if (mode == m_desc.presentMode)
            return true;

        // No backend call changes the present mode of an existing swapchain, so the swapchain is
        // rebuilt. The caller must have idled the device: the old swapchain's textures are
        // destroyed here, and anything still holding them (borrowed frame graph textures, in-flight
        // command buffers) must be rebuilt afterwards, as for Resize.
        //
        // The old swapchain is destroyed before the replacement is created, because a surface can
        // back only one live swapchain; creating the replacement first fails with
        // VriResult_Unsupported. The failure path therefore rebuilds at the previous mode.
        const SwapchainDesc previous = m_desc;

        SwapchainDesc desc = m_desc;
        desc.presentMode   = mode;
        desc.extent        = m_extent;

        RenderDevice& device = *m_device;
        Reset();

        if (auto rebuilt = Create(device, desc))
        {
            *this = std::move(*rebuilt);
            return true;
        }

        // `mode` is unsupported on this surface. The previous mode is restored so that the
        // application keeps presenting. If that also fails there is no usable swapchain, and the
        // caller's resize and retry path takes over on the next frame.
        SwapchainDesc restore = previous;
        restore.extent        = desc.extent;
        if (auto back = Create(device, restore))
            *this = std::move(*back);
        return false;
    }

    VriTexture* Swapchain::Texture(uint32_t index) const
    {
        return index < m_textures.size() ? m_textures[index] : nullptr;
    }
} // namespace vrf
