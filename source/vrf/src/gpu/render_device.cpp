#include "vrf/gpu/render_device.hpp"

#include <utility>

#include "vrf/core/log.hpp"

namespace vrf
{
    namespace
    {
        VriGraphicsAPI ToVriApi(GraphicsApi api)
        {
            switch (api)
            {
                case GraphicsApi::Vulkan:
                    return VriGraphicsAPI_Vulkan;
                case GraphicsApi::WebGPU:
                    return VriGraphicsAPI_WebGPU;
                case GraphicsApi::OpenGL:
                    return VriGraphicsAPI_OpenGL;
                case GraphicsApi::D3D12:
                    return VriGraphicsAPI_D3D12;
                case GraphicsApi::Metal:
                    return VriGraphicsAPI_Metal;
                case GraphicsApi::Auto:
                default:
                    return VriGraphicsAPI_Auto;
            }
        }

        // Single diagnostic sink for all backend and VRI validation messages. They are routed into
        // vrf::Log, so an embedding application can redirect them with SetLogSink. The callback is
        // stateless, so one static function suffices; its address must outlive the device because
        // VriDeviceCreationDesc keeps the pointer.
        void VRI_CALL MessageCallback(void* /*userArg*/, VriMessageSeverity severity, const char* message)
        {
            const LogLevel level = severity == VriMessageSeverity_Error   ? LogLevel::Error :
                                   severity == VriMessageSeverity_Warning ? LogLevel::Warning :
                                                                            LogLevel::Info;
            Log(level, message ? message : "");
        }
    } // namespace

    RenderDevice::RenderDevice(VriDevice*                   device,
                               const VriCoreInterface&      core,
                               const VriSwapChainInterface& swap,
                               VriQueue*                    graphicsQueue,
                               const VriDeviceDesc*         desc,
                               VriGraphicsAPI               api) noexcept :
        m_device(device), m_core(core), m_swap(swap), m_graphicsQueue(graphicsQueue), m_desc(desc), m_api(api)
    {}

    RenderDevice::RenderDevice(RenderDevice&& other) noexcept :
        m_device(std::exchange(other.m_device, nullptr)), m_core(other.m_core), m_swap(other.m_swap),
        m_graphicsQueue(std::exchange(other.m_graphicsQueue, nullptr)),
        m_computeQueue(std::exchange(other.m_computeQueue, nullptr)),
        m_transferQueue(std::exchange(other.m_transferQueue, nullptr)), m_desc(std::exchange(other.m_desc, nullptr)),
        m_api(std::exchange(other.m_api, VriGraphicsAPI_None))
    {}

    RenderDevice& RenderDevice::operator=(RenderDevice&& other) noexcept
    {
        if (this != &other)
        {
            Reset();
            m_device        = std::exchange(other.m_device, nullptr);
            m_core          = other.m_core;
            m_swap          = other.m_swap;
            m_graphicsQueue = std::exchange(other.m_graphicsQueue, nullptr);
            m_computeQueue  = std::exchange(other.m_computeQueue, nullptr);
            m_transferQueue = std::exchange(other.m_transferQueue, nullptr);
            m_desc          = std::exchange(other.m_desc, nullptr);
            m_api           = std::exchange(other.m_api, VriGraphicsAPI_None);
        }
        return *this;
    }

    RenderDevice::~RenderDevice() { Reset(); }

    void RenderDevice::Reset() noexcept
    {
        if (m_device)
        {
            vriDestroyDevice(m_device);
            m_device = nullptr;
        }
    }

    void RenderDevice::WaitIdle() const
    {
        if (m_device && m_core.DeviceWaitIdle)
            m_core.DeviceWaitIdle(m_device);
    }

    const char* RenderDevice::ApiName() const noexcept
    {
        switch (m_api)
        {
            case VriGraphicsAPI_Vulkan:
                return "Vulkan";
            case VriGraphicsAPI_WebGPU:
                return "WebGPU";
            case VriGraphicsAPI_OpenGL:
                return "OpenGL";
            case VriGraphicsAPI_OpenGLES:
                return "OpenGL ES";
            case VriGraphicsAPI_D3D12:
                return "D3D12";
            case VriGraphicsAPI_Metal:
                return "Metal";
            default:
                return "Unknown";
        }
    }

    Expected<RenderDevice> RenderDevice::Create(const RenderDeviceDesc& desc)
    {
        static VriCallbackInterface s_callback = [] {
            VriCallbackInterface cb {};
            cb.MessageCallback = &MessageCallback;
            return cb;
        }();

        // structSize is checked by vriCreateDevice.
        VriDeviceCreationDesc dd = vriDefaultDeviceCreationDesc();
        // vrf's shaders and projections write Y-up clip space, the convention VRI v0.1 applied on every
        // backend. From VRI v0.3 the default is Vulkan's Y-down, which flips the image and the triangle
        // winding; only the Vulkan backend reads this field.
        dd.coordinates.clipSpaceY = VriClipSpaceY_Up;
        dd.graphicsAPI            = ToVriApi(desc.api);
        dd.enableValidation       = desc.validation ? VRI_TRUE : VRI_FALSE;
        dd.bestEffort             = VRI_TRUE;
        dd.enabledFeatures        = desc.enabledFeatures;
        dd.nativeDisplay          = desc.nativeDisplay;
        dd.nativeCreateInfo       = desc.nativeCreateInfo;
        dd.callbackInterface      = &s_callback;

        VriDevice* device = nullptr;
        VriResult  r      = vriCreateDevice(&dd, &device);
        if (r != VriResult_Success)
            return MakeError(r, "RenderDevice::Create", "vriCreateDevice failed");

        VriCoreInterface core {};
        r = vriGetInterface(device, VRI_INTERFACE_CORE, sizeof(core), &core);
        if (r != VriResult_Success)
        {
            vriDestroyDevice(device);
            return MakeError(r, "RenderDevice::Create", "vriGetInterface(CORE) failed");
        }

        VriSwapChainInterface swap {};
        r = vriGetInterface(device, VRI_INTERFACE_SWAPCHAIN, sizeof(swap), &swap);
        if (r != VriResult_Success)
        {
            vriDestroyDevice(device);
            return MakeError(r, "RenderDevice::Create", "vriGetInterface(SWAPCHAIN) failed");
        }

        const VriDeviceDesc* deviceDesc = core.GetDeviceDesc(device);

        VriQueue* graphicsQueue = nullptr;
        r                       = core.GetQueue(device, VriQueueType_Graphics, 0, &graphicsQueue);
        if (r != VriResult_Success || !graphicsQueue)
        {
            vriDestroyDevice(device);
            return MakeError(r, "RenderDevice::Create", "GetQueue(Graphics) failed");
        }

        RenderDevice out(device, core, swap, graphicsQueue, deviceDesc, deviceDesc->graphicsAPI);

        // Optional dedicated queues for asynchronous compute and DMA transfer. On backends without
        // a distinct queue (Metal, MoltenVK) GetQueue fails and the graphics queue is used instead,
        // so a submission is always possible.
        VriQueue* q = nullptr;
        out.m_computeQueue =
            (core.GetQueue(device, VriQueueType_Compute, 0, &q) == VriResult_Success && q) ? q : graphicsQueue;
        q = nullptr;
        out.m_transferQueue =
            (core.GetQueue(device, VriQueueType_Transfer, 0, &q) == VriResult_Success && q) ? q : graphicsQueue;
        LogInfo("vrf: queues - graphics + {} compute + {} transfer",
                out.HasDedicatedComputeQueue() ? "dedicated" : "shared",
                out.HasDedicatedTransferQueue() ? "dedicated" : "shared");
        return out;
    }
} // namespace vrf
