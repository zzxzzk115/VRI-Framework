/*
 * imgui_backend.hpp - Dear ImGui rendering for host-owned frame loops.
 *
 * RenderModule embeds ImGui in its own default pass. An application that drives its frames directly
 * (frame graph, XR) uses this class instead; it owns the VriImgui renderer and flattens ImDrawData
 * into VRI's neutral draw data.
 *
 * Per frame: after ImGui::Render(), call Upload(GetDrawData(), extent) before recording, then
 * CmdDraw(cmd) inside the final color pass (dynamic rendering open). Window::InitImGui and
 * NewImGuiFrame still provide the platform side.
 *
 * Only available with vrf_with_imgui (VRF_WITH_IMGUI).
 */
#pragma once

#if defined(VRF_WITH_IMGUI)

#include <cstdint>
#include <vector>

#include <vri/ext/vri_ext_imgui.h>
#include <vri/vri.h>

#include "vrf/core/math.hpp"
#include "vrf/core/result.hpp"
#include "vrf/platform/window.hpp"

struct ImDrawData; // Dear ImGui (global namespace)

struct ImGuiViewport;
struct ImVec2;

namespace vrf
{
    class RenderDevice;

    class ImGuiBackend
    {
    public:
        ImGuiBackend() = default;
        ~ImGuiBackend();

        ImGuiBackend(const ImGuiBackend&)            = delete;
        ImGuiBackend& operator=(const ImGuiBackend&) = delete;
        ImGuiBackend(ImGuiBackend&& other) noexcept;
        ImGuiBackend& operator=(ImGuiBackend&& other) noexcept;

        // fontPixels is the RGBA8 atlas from io.Fonts->GetTexDataAsRGBA32. Returns the font texture
        // view to install as ImGui's default texture id.
        [[nodiscard]] static Expected<ImGuiBackend> Create(RenderDevice&,
                                                           VriFormat   colorFormat,
                                                           VriFormat   depthFormat,
                                                           const void* fontPixels,
                                                           uint32_t    fontWidth,
                                                           uint32_t    fontHeight);

        [[nodiscard]] VriDescriptor* FontView() const noexcept { return m_fontView; }

        // Flatten and stage this frame's geometry. Call after ImGui::Render() and before the
        // frame's command buffer is submitted; recording may overlap.
        void Upload(ImDrawData* drawData, Extent2D framebufferExtent);

        // Record the copy of the staged geometry to device buffers. Must be recorded outside any
        // render pass and before CmdDraw; without it the draw has no geometry.
        void CmdCopy(VriCommandBuffer* cmd);

        // Record the UI draws inside an open color pass matching colorFormat.
        void CmdDraw(VriCommandBuffer* cmd);

        // Evict a texture view from the renderer's per-view descriptor set cache. Required before
        // destroying any view that has been used as an ImTextureID: the cache is keyed by pointer,
        // so a later texture whose descriptor reuses the freed address would otherwise bind the
        // stale set, which references a destroyed image view.
        void FreeTexture(VriDescriptor* textureView);

        // Render ImGui's detached OS windows. ImGui's platform backend creates the windows; this
        // gives each one a swapchain and the command machinery to draw into it, through the
        // Renderer_* hooks of ImGuiPlatformIO that RenderPlatformWindowsDefault() drives.
        //
        // Without it, ImGuiConfigFlags_ViewportsEnable produces OS windows that nothing renders to.
        // Call once after the flag is set, then call UpdatePlatformWindows() and
        // RenderPlatformWindowsDefault() once per frame after the main window's present.
        //
        // `backend` must match the window backend that ImGui's platform layer drives, because the
        // content of ImGuiViewport::PlatformHandle differs between SDL3 and GLFW.
        [[nodiscard]] Expected<void> EnableViewports(WindowBackend backend, VriFormat swapchainFormat);

        // Undoes EnableViewports: waits for the device to idle and destroys every secondary
        // viewport. The destructor calls it, so an explicit call is needed only to disable
        // viewports while running.
        void DisableViewports() noexcept;

    private:
        void Reset() noexcept;

        // ImGuiPlatformIO's Renderer_* hooks. They have free-function signatures and reach the
        // backend through s_viewportOwner.
        static void ViewportCreate(ImGuiViewport*);
        static void ViewportDestroy(ImGuiViewport*);
        static void ViewportSetSize(ImGuiViewport*, ImVec2);
        static void ViewportRender(ImGuiViewport*, void*);
        static void ViewportSwap(ImGuiViewport*, void*);

        RenderDevice*     m_device = nullptr;
        VriImguiInterface m_api {};
        VriImgui*         m_gui      = nullptr;
        VriDescriptor*    m_fontView = nullptr;

        // Non-null only while viewports are enabled. The Renderer_* callbacks reach the backend
        // through this pointer.
        static ImGuiBackend* s_viewportOwner;
        WindowBackend        m_viewportBackend {};
        VriFormat            m_viewportFormat {VriFormat_Unknown};
        bool                 m_viewportsEnabled = false;

        bool                             m_hasData = false;
        std::vector<VriImguiVertex>      m_vertices;
        std::vector<uint16_t>            m_indices;
        std::vector<VriImguiDrawCommand> m_commands;
        VriImguiDrawData                 m_data {};
    };
} // namespace vrf

#endif // VRF_WITH_IMGUI
