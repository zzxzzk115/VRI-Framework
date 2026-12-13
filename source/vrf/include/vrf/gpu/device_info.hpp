/*
 * device_info.hpp - a human-readable dump of the render device's capabilities.
 *
 * DescribeDevice() formats the VriDeviceDesc that VRI reports for the selected backend and GPU
 * (adapter, API version, memory, queues, limits and optional features) into a multi-line string.
 * The examples print it at startup.
 */
#pragma once

#include <string>

namespace vrf
{
    class RenderDevice;

    // Multi-line, human-readable summary of the device: adapter with vendor and type, API and
    // version, video memory, queues, the main resource limits, and the supported optional VRI
    // features (ray tracing, mesh shaders, bindless, VRS, wave ops, multiview, ...).
    [[nodiscard]] std::string DescribeDevice(const RenderDevice& device);
} // namespace vrf
