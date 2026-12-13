/*
 * ktx_loader.hpp - load DDS / KTX(v1) via the vendored single-header dds-ktx,
 * and KTX2 via libktx (opt-in: enable the vrf_loader_ktx2 xmake option).
 *
 * These are raw loaders: the file bytes become a vrf::Texture holding the format,
 * the extent and the subresource payload, compressed or not. The framework does
 * not run an asset import pipeline; uploading to the GPU is left to the caller or
 * to UploadTexture.
 */
#pragma once

#include <string_view>

#include "vrf/asset/texture.hpp"
#include "vrf/core/result.hpp"

namespace vrf
{
    // DDS or KTX(v1) container (BCn and uncompressed). Stores every layer, face and mip level.
    [[nodiscard]] Expected<void> LoadKtxDds(std::string_view path, Texture& out);

    // KTX2, including Basis-Universal, which is transcoded to RGBA8. Requires the vrf_loader_ktx2
    // option; otherwise returns an Unsupported error.
    [[nodiscard]] Expected<void> LoadKtx2(std::string_view path, Texture& out);

    // Dispatch by extension: png/jpg/hdr to stb_image, dds/ktx to dds-ktx, ktx2 to libktx.
    [[nodiscard]] Expected<void> LoadTexture(std::string_view path, Texture& out);
} // namespace vrf
