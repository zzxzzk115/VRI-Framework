/*
 * resource_panel.hpp - the objects the device owns and the memory each one uses.
 *
 * The driver's budget query reports how much VRAM is in use but not which objects use it.
 * That breakdown matters when the working set is near the budget: once it is exceeded the
 * driver demotes device-local memory to host memory, and only the passes that read the
 * demoted allocation slow down. A per-zone timing table then points at the pipeline,
 * where there is no fault to find.
 *
 * Reads VriCoreInterface::EnumerateObjects, so the output is the same on every backend.
 * Names come from SetDebugName; unnamed objects group under their type.
 */
#pragma once

#if defined(VRF_WITH_IMGUI)

#include <cstdint>
#include <string>
#include <vector>

#include <vri/vri.h>

namespace vrf
{
    class RenderDevice;
}

namespace vrf::ui
{
    class ResourcePanel
    {
    public:
        // Re-reads the device's object list. A snapshot takes the device's lock and copies the
        // list, so the panel refreshes on an interval rather than every frame.
        void Update(RenderDevice& device, float deltaSeconds);

        // Draws inside the caller's window; no Begin/End of its own, like ProfilerPanel.
        void Draw();

        // Seconds between snapshots. 0 refreshes every frame.
        void SetRefreshInterval(const float seconds) noexcept { m_interval = seconds; }

    private:
        struct Row
        {
            std::string   name; // SetDebugName's label, or "<unnamed>"
            VriObjectType type {VriObjectType_Unknown};
            uint64_t      bytes {0};
            uint32_t      count {1};
            // Populated only when a group holds exactly one object, so that a single texture can
            // show its dimensions while a multi-object group shows none.
            uint32_t  width {0}, height {0}, mipNum {0}, layerNum {0};
            VriFormat format {VriFormat_Unknown};
        };

        std::vector<Row> m_rows; // grouped by (type, name), largest first
        uint64_t         m_totalBytes {0};
        uint32_t         m_totalObjects {0};
        uint64_t         m_byType[8] {}; // indexed by VriObjectType
        float            m_interval {0.5f};
        float            m_since {1e9f}; // forces a snapshot on the first Update
        bool             m_supported {true};
    };
} // namespace vrf::ui

#endif // VRF_WITH_IMGUI
