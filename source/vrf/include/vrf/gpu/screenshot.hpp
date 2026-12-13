/*
 * screenshot.hpp - headless texture readback to host memory or PNG.
 *
 * Reads a rendered fg::Texture back to the CPU with a one-shot GPU readback
 * (CmdReadbackTextureToBuffer through a HostReadback staging buffer). No swapchain, window or
 * compositor is involved, so it works headless and on the Metal backend, where a screen capture of
 * the CAMetalLayer of an inactive window returns black.
 *
 * Supported sources are RGBA16_SFLOAT (half floats converted to 8 bits) and 8-bit RGBA8/BGRA8. The
 * result is tightly packed 8-bit RGBA with top-left origin and opaque alpha. The source texture
 * must be created with VriTextureUsage_TransferSrc; Vulkan, OpenGL and D3D12 require it and Metal
 * accepts any usage. The call is synchronous (it submits and waits), so it is intended for
 * verification and CI rather than per-frame use.
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "vrf/core/result.hpp"

namespace vrf
{
    class RenderDevice;
    namespace fg
    {
        class Texture;
    }

    // Tightly packed 8-bit RGBA image read back from the GPU (top-left origin).
    struct HostImage
    {
        uint32_t             width  = 0;
        uint32_t             height = 0;
        std::vector<uint8_t> rgba; // width * height * 4
    };

    // Read `texture` back to host memory as 8-bit RGBA (one-shot readback and wait). The texture is
    // left in its original access and layout state. `flipY` reverses the row order: pass true for a
    // rasterized framebuffer written with an inverted-Y clip space (proj[1][1] *= -1), so that the
    // result matches the displayed image, and false for a compute target written top row first.
    [[nodiscard]] Expected<HostImage> ReadbackTexture(RenderDevice& device, fg::Texture& texture, bool flipY = false);

    // ReadbackTexture followed by encoding an 8-bit PNG to `path`.
    [[nodiscard]] Expected<void>
    SaveTextureToPng(RenderDevice& device, fg::Texture& texture, const std::string& path, bool flipY = false);
} // namespace vrf
