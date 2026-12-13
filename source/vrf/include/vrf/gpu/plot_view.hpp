/*
 * plot_view.hpp - a vplot figure rendered into a GPU texture, and optionally an ImGui panel.
 *
 * vplot returns either an RGBA buffer or a PNG/PDF/SVG file. PlotView wraps the buffer in the
 * framework's texture lifetime and exposes file export, so the figure shown on screen is the one
 * written to disk.
 *
 * The figure is owned but not wrapped: plotting goes through the vpl C API via figure(). That API
 * has several hundred entry points mirroring matplotlib, and a facade over it would add maintenance
 * without benefit.
 *
 * Compiled only under vrf_with_vplot.
 */
#pragma once

#ifdef VRF_WITH_VPLOT

#include <cstdint>
#include <string>
#include <vector>

#include <vpl/vpl.h>

#include "vrf/core/result.hpp"
#include "vrf/gpu/rhi.hpp"
#include "vrf/gpu/upload.hpp"

namespace vrf
{
    class RenderDevice;

    class PlotView
    {
    public:
        // Overrides the font face. vplot embeds DejaVu Sans, the face matplotlib lays out against,
        // and performs no automatic font search, because a system font would change the text
        // metrics of every figure.
        static void SetFontPath(const std::string& ttfPath);

        // The size is given in inches and dpi, as in matplotlib and therefore vplot: the size in
        // inches is what a paper submission specifies, and dpi determines the pixel count on
        // screen. The defaults are matplotlib's 6.4 x 4.8 inches at 100 dpi. No RenderDevice is
        // required, so a figure that is only saved to PDF or PNG can be exported headless; Update()
        // creates the texture lazily and takes the device.
        [[nodiscard]] static Expected<PlotView>
        Create(double widthInches = 6.4, double heightInches = 4.8, double dpi = 100.0);

        ~PlotView();
        PlotView(PlotView&&) noexcept;
        PlotView& operator=(PlotView&&) noexcept;
        PlotView(const PlotView&)            = delete;
        PlotView& operator=(const PlotView&) = delete;

        // The figure to plot into. Anything drawn through it requires MarkDirty() to reach the
        // screen: vplot has no change notification, and unconditional re-rendering would cost a
        // software rasterisation and a texture upload every frame for a static plot.
        [[nodiscard]] VplFigure* figure() const noexcept { return m_figure; }
        void                     MarkDirty() noexcept { m_dirty = true; }

        // Both preserve the existing plot: vplFigureSetSizeInches and SetDpi lay out the existing
        // artists again, so a resize does not require rebuilding the figure.
        Expected<void> SetSizeInches(double widthInches, double heightInches);
        Expected<void> SetDpi(double dpi);

        // Rasterises and uploads again if dirty; otherwise does nothing. Blocks on a staging
        // submit, so it should be called on a resize or a data change rather than every frame.
        Expected<void> Update(RenderDevice& device);

        [[nodiscard]] VriDescriptor* textureView() const noexcept { return m_gpu.view ? *m_gpu.view : nullptr; }
        [[nodiscard]] uint32_t       pixelWidth() const noexcept { return m_width; }
        [[nodiscard]] uint32_t       pixelHeight() const noexcept { return m_height; }

        // Writes the figure to disk. VplFormat_Auto infers the format from the extension. dpi
        // applies to the raster formats only; the vector formats are written at 72 dpi, one unit
        // per point.
        Expected<void> Save(const std::string& path, VplFormat format = VplFormat_Auto, double dpi = 0.0) const;

#ifdef VRF_WITH_IMGUI
        // Draws the figure at its natural pixel size. With fitToContentRegion it is first resized
        // (in inches, at the current dpi) to the space available in the surrounding window.
        void DrawImGui(RenderDevice& device, bool fitToContentRegion = true);
#endif

    private:
        PlotView() = default;

        VplFigure*           m_figure = nullptr;
        GpuTexture           m_gpu;
        std::vector<uint8_t> m_pixels;
        uint32_t             m_width  = 0;
        uint32_t             m_height = 0;
        bool                 m_dirty  = true;
    };
} // namespace vrf

#endif // VRF_WITH_VPLOT
