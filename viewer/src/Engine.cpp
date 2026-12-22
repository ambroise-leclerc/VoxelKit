module;
#define VK_NO_PROTOTYPES
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define VK_USE_PLATFORM_WIN32_KHR
#include <windows.h>
#endif
#include <vulkan/vulkan.h>
#include "Backend.hpp"
#include "Shaders.hpp"
module voxelkit.viewer;

import std;
import :engine;

namespace voxelkit::viewer {

#define VK_INSTANCE_FUNCTIONS(X) \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceMemoryProperties) \
    X(vkGetPhysicalDeviceFormatProperties) X(vkEnumerateDeviceExtensionProperties) X(vkCreateDevice) X(vkGetDeviceProcAddr) X(vkDestroySurfaceKHR) \
    X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) X(vkGetPhysicalDeviceSurfaceFormatsKHR)
#define VK_DEVICE_FUNCTIONS(X) \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) X(vkQueueSubmit) X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkAllocateCommandBuffers) \
    X(vkResetCommandBuffer) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkCmdPipelineBarrier) X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdPushConstants) \
    X(vkCmdDispatch) X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) X(vkCmdBlitImage) X(vkCmdClearColorImage) X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences) \
    X(vkResetFences) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkCreateImage) X(vkDestroyImage) X(vkCreateImageView) X(vkDestroyImageView) \
    X(vkCreateSampler) X(vkDestroySampler) X(vkGetImageMemoryRequirements) X(vkBindImageMemory) X(vkAllocateMemory) X(vkFreeMemory) X(vkBindBufferMemory) X(vkMapMemory) \
    X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) \
    X(vkCreateComputePipelines) X(vkDestroyPipeline) X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) X(vkResetDescriptorPool) X(vkAllocateDescriptorSets) \
    X(vkUpdateDescriptorSets) X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR)

namespace {
template <typename T>
T make(VkStructureType type) {
    T value{};
    value.sType = type;
    return value;
}
constexpr VkDeviceSize stagingBytes = VkDeviceSize{64} << 20;
constexpr std::uint32_t bindings = 10;
using Error = std::unexpected<std::string>;
}  // namespace

struct Engine::Impl {
#define X(name) PFN_##name name{nullptr};
    VK_INSTANCE_FUNCTIONS(X)
    VK_DEVICE_FUNCTIONS(X)
#undef X
#ifdef _WIN32
    PFN_vkCreateWin32SurfaceKHR createSurface{nullptr};
#endif

    struct Buffer {
        VkBuffer handle{nullptr};
        VkDeviceMemory memory{nullptr};
        VkDeviceSize size{0};
        std::uint8_t* mapped{nullptr};
    };
    struct Texture {
        VkImage handle{nullptr};
        VkDeviceMemory memory{nullptr};
        VkImageView view{nullptr};
        std::uint32_t width{0}, height{0}, depth{0};
    };

    void* library{nullptr};
    VkInstance instance{nullptr};
    VkPhysicalDevice physical{nullptr};
    VkDevice device{nullptr};
    VkQueue queue{nullptr};
    std::uint32_t family{0};
    std::string name;
    VkPhysicalDeviceMemoryProperties memory{};
    std::uint32_t largest3d{256};
    bool sixteen{false};
    VkCommandPool pool{nullptr};
    VkCommandBuffer commands{nullptr};
    VkFence fence{nullptr};
    VkSampler sampler{nullptr};
    VkDescriptorSetLayout setLayout{nullptr};
    VkPipelineLayout layout{nullptr};
    VkDescriptorPool descriptors{nullptr};
    VkPipeline volumePass{nullptr}, slabPass{nullptr}, composePass{nullptr}, paintPass{nullptr}, blurPass{nullptr}, glassPass{nullptr};

    Buffer staging, uniform;
    std::array<Texture, 2> volumes;
    bool two{false}, wide{false};
    Texture palettes, blank3d, blank16, blank8;
    // What depends on the size of the window.
    std::array<Texture, 4> views;
    Texture scene, shown;
    std::array<Texture, 4> down;
    std::array<Texture, 3> up;
    std::uint32_t width{0}, height{0};
    double took{0};

    struct Window {
        void* native{nullptr};
        VkSurfaceKHR surface{nullptr};
        VkSwapchainKHR chain{nullptr};
        VkFormat format{VK_FORMAT_B8G8R8A8_UNORM};
        std::vector<VkImage> images;
        VkExtent2D extent{};
        VkFence acquired{nullptr};
    } window;

    ~Impl() { destroy(); }

    // ---- the window

    void dropChain() {
        if (window.chain) vkDestroySwapchainKHR(device, window.chain, nullptr);
        window.chain = nullptr;
        window.images.clear();
    }
    void dropWindow() {
        if (!window.surface) return;
        vkDeviceWaitIdle(device);
        dropChain();
        vkDestroySurfaceKHR(instance, window.surface, nullptr);
        window.surface = nullptr;
        window.native = nullptr;
    }
    std::expected<void, std::string> prepareWindow([[maybe_unused]] void* native, std::uint32_t w, std::uint32_t h) {
#ifdef _WIN32
        if (native != window.native) {
            dropWindow();
            auto info = make<VkWin32SurfaceCreateInfoKHR>(VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR);
            info.hinstance = GetModuleHandleW(nullptr);
            info.hwnd = static_cast<HWND>(native);
            if (!createSurface || createSurface(instance, &info, nullptr, &window.surface) != VK_SUCCESS) return Error("the window gives no Vulkan surface");
            window.native = native;
            VkBool32 supported = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(physical, family, window.surface, &supported);
            if (!supported) return Error("the card cannot present into this window");
            std::uint32_t count = 0;
            vkGetPhysicalDeviceSurfaceFormatsKHR(physical, window.surface, &count, nullptr);
            std::vector<VkSurfaceFormatKHR> formats(count);
            vkGetPhysicalDeviceSurfaceFormatsKHR(physical, window.surface, &count, formats.data());
            if (formats.empty()) return Error("the window offers no format of image");
            window.format = formats[0].format;
            for (const auto& f : formats)
                if (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) {
                    window.format = f.format;
                    break;
                }
        }
#else
        return Error("the viewer presents into a window of Windows only, for now");
#endif
        VkSurfaceCapabilitiesKHR can{};
        if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, window.surface, &can) != VK_SUCCESS) return Error("the window says nothing of its surface");
        VkExtent2D extent = can.currentExtent;
        if (extent.width == UINT32_MAX) extent = {std::clamp(w, can.minImageExtent.width, can.maxImageExtent.width), std::clamp(h, can.minImageExtent.height, can.maxImageExtent.height)};
        if (window.chain && extent.width == window.extent.width && extent.height == window.extent.height) return {};
        vkDeviceWaitIdle(device);
        dropChain();
        if (extent.width == 0 || extent.height == 0) return {};
        auto info = make<VkSwapchainCreateInfoKHR>(VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR);
        info.surface = window.surface;
        info.minImageCount = can.maxImageCount ? std::min(can.minImageCount + 1, can.maxImageCount) : can.minImageCount + 1;
        info.imageFormat = window.format;
        info.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        info.imageExtent = extent;
        info.imageArrayLayers = 1;
        info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        info.preTransform = can.currentTransform;
        info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        info.clipped = VK_TRUE;
        if (vkCreateSwapchainKHR(device, &info, nullptr, &window.chain) != VK_SUCCESS) return Error("the window refused a swapchain");
        window.extent = extent;
        std::uint32_t count = 0;
        vkGetSwapchainImagesKHR(device, window.chain, &count, nullptr);
        window.images.resize(count);
        vkGetSwapchainImagesKHR(device, window.chain, &count, window.images.data());
        return {};
    }
    /// Copies the image to the next one of the swapchain and shows it. A swapchain out of date is dropped: the next frame makes another.
    std::expected<void, std::string> showInWindow() {
        if (!window.chain) return {};
        std::uint32_t index = 0;
        vkResetFences(device, 1, &window.acquired);
        const auto got = vkAcquireNextImageKHR(device, window.chain, 1'000'000'000ULL, nullptr, window.acquired, &index);
        if (got != VK_SUCCESS && got != VK_SUBOPTIMAL_KHR) {
            dropChain();
            return {};
        }
        vkWaitForFences(device, 1, &window.acquired, VK_TRUE, 1'000'000'000ULL);
        begin();
        barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
        const auto image = window.images[index];
        transition(image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
        VkImageBlit region{};
        region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        const auto w = static_cast<std::int32_t>(std::min(width, window.extent.width)), h = static_cast<std::int32_t>(std::min(height, window.extent.height));
        region.srcOffsets[1] = region.dstOffsets[1] = {w, h, 1};
        vkCmdBlitImage(commands, shown.handle, VK_IMAGE_LAYOUT_GENERAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region, VK_FILTER_NEAREST);
        transition(image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT, 0);
        if (!submitAndWait()) return Error("the card did not finish a frame: the device is lost");
        auto info = make<VkPresentInfoKHR>(VK_STRUCTURE_TYPE_PRESENT_INFO_KHR);
        info.swapchainCount = 1;
        info.pSwapchains = &window.chain;
        info.pImageIndices = &index;
        if (vkQueuePresentKHR(queue, &info) != VK_SUCCESS) dropChain();
        return {};
    }

    // ---- objects

    std::uint32_t memoryType(std::uint32_t bits, VkMemoryPropertyFlags wanted) const {
        for (std::uint32_t t = 0; t < memory.memoryTypeCount; ++t)
            if ((bits & (1U << t)) && (memory.memoryTypes[t].propertyFlags & wanted) == wanted) return t;
        return VK_MAX_MEMORY_TYPES;
    }
    Buffer makeBuffer(VkDeviceSize size) {
        Buffer b;
        auto info = make<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
        info.size = size;
        info.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if (vkCreateBuffer(device, &info, nullptr, &b.handle) != VK_SUCCESS) return {};
        VkMemoryRequirements needs{};
        vkGetBufferMemoryRequirements(device, b.handle, &needs);
        auto allocate = make<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        allocate.allocationSize = needs.size;
        allocate.memoryTypeIndex = memoryType(needs.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (allocate.memoryTypeIndex == VK_MAX_MEMORY_TYPES || vkAllocateMemory(device, &allocate, nullptr, &b.memory) != VK_SUCCESS) {
            vkDestroyBuffer(device, b.handle, nullptr);
            return {};
        }
        vkBindBufferMemory(device, b.handle, b.memory, 0);
        b.size = size;
        void* mapped = nullptr;
        vkMapMemory(device, b.memory, 0, VK_WHOLE_SIZE, 0, &mapped);
        b.mapped = static_cast<std::uint8_t*>(mapped);
        return b;
    }
    void destroyBuffer(Buffer& b) {
        if (b.handle) vkDestroyBuffer(device, b.handle, nullptr);
        if (b.memory) vkFreeMemory(device, b.memory, nullptr);
        b = {};
    }
    /// A texture nobody wrote yet: `settle` makes it usable.
    Texture makeTexture(std::uint32_t w, std::uint32_t h, std::uint32_t d, VkFormat format, bool written) {
        Texture t;
        t.width = w;
        t.height = h;
        t.depth = d;
        auto info = make<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
        info.imageType = d ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
        info.format = format;
        info.extent = {w, h, std::max(d, 1U)};
        info.mipLevels = 1;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | (written ? VK_IMAGE_USAGE_STORAGE_BIT : 0);
        if (vkCreateImage(device, &info, nullptr, &t.handle) != VK_SUCCESS) return {};
        VkMemoryRequirements needs{};
        vkGetImageMemoryRequirements(device, t.handle, &needs);
        auto allocate = make<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        allocate.allocationSize = needs.size;
        allocate.memoryTypeIndex = memoryType(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (allocate.memoryTypeIndex == VK_MAX_MEMORY_TYPES) allocate.memoryTypeIndex = memoryType(needs.memoryTypeBits, 0);
        if (vkAllocateMemory(device, &allocate, nullptr, &t.memory) != VK_SUCCESS) {
            vkDestroyImage(device, t.handle, nullptr);
            return {};
        }
        vkBindImageMemory(device, t.handle, t.memory, 0);
        auto view = make<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
        view.image = t.handle;
        view.viewType = d ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
        view.format = format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCreateImageView(device, &view, nullptr, &t.view);
        return t;
    }
    void destroyTexture(Texture& t) {
        if (t.view) vkDestroyImageView(device, t.view, nullptr);
        if (t.handle) vkDestroyImage(device, t.handle, nullptr);
        if (t.memory) vkFreeMemory(device, t.memory, nullptr);
        t = {};
    }
    /// Every image is kept in the general layout, black until something is written.
    bool settle(std::initializer_list<Texture*> textures) {
        begin();
        for (const auto* t : textures) {
            if (!t->handle) continue;
            transition(t->handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
            const VkClearColorValue black{};
            const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(commands, t->handle, VK_IMAGE_LAYOUT_GENERAL, &black, 1, &all);
        }
        return submitAndWait();
    }
    VkPipeline makePipeline(std::span<const std::uint32_t> code) {
        auto moduleInfo = make<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        moduleInfo.codeSize = code.size_bytes();
        moduleInfo.pCode = code.data();
        VkShaderModule shader = nullptr;
        if (vkCreateShaderModule(device, &moduleInfo, nullptr, &shader) != VK_SUCCESS) return nullptr;
        auto info = make<VkComputePipelineCreateInfo>(VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO);
        info.stage = make<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
        info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        info.stage.module = shader;
        info.stage.pName = "main";
        info.layout = layout;
        VkPipeline pipeline = nullptr;
        vkCreateComputePipelines(device, nullptr, 1, &info, nullptr, &pipeline);
        vkDestroyShaderModule(device, shader, nullptr);
        return pipeline;
    }

    std::string start() {
#ifdef _WIN32
        library = LoadLibraryA("vulkan-1.dll");
        if (!library) return "the Vulkan loader (vulkan-1.dll) is not installed: the driver of the graphics card brings it";
        const auto getProc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library), "vkGetInstanceProcAddr")));
#else
        const PFN_vkGetInstanceProcAddr getProc = nullptr;
#endif
        const auto create = getProc ? reinterpret_cast<PFN_vkCreateInstance>(getProc(nullptr, "vkCreateInstance")) : nullptr;
        if (!create) return "the Vulkan loader cannot create an instance";
        auto application = make<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
        application.pApplicationName = "VoxelKit";
        application.apiVersion = VK_API_VERSION_1_1;
        auto instanceInfo = make<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
        instanceInfo.pApplicationInfo = &application;
        const std::array<const char*, 2> windowExtensions{"VK_KHR_surface", "VK_KHR_win32_surface"};
        instanceInfo.enabledExtensionCount = static_cast<std::uint32_t>(windowExtensions.size());
        instanceInfo.ppEnabledExtensionNames = windowExtensions.data();
        if (create(&instanceInfo, nullptr, &instance) != VK_SUCCESS) return "there is no Vulkan driver that draws into a window";
#define X(function) function = reinterpret_cast<PFN_##function>(getProc(instance, #function));
        VK_INSTANCE_FUNCTIONS(X)
#undef X
#ifdef _WIN32
        createSurface = reinterpret_cast<PFN_vkCreateWin32SurfaceKHR>(getProc(instance, "vkCreateWin32SurfaceKHR"));
#endif
        std::uint32_t count = 0;
        vkEnumeratePhysicalDevices(instance, &count, nullptr);
        std::vector<VkPhysicalDevice> devices(count);
        vkEnumeratePhysicalDevices(instance, &count, devices.data());
        int best = -1;
        const char* chosen = std::getenv("VOXELKIT_GPU");
        for (const auto candidate : devices) {
            VkPhysicalDeviceProperties properties{};
            vkGetPhysicalDeviceProperties(candidate, &properties);
            if (chosen && !std::string_view(properties.deviceName).contains(chosen)) continue;
            std::uint32_t families = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(candidate, &families, nullptr);
            std::vector<VkQueueFamilyProperties> queueFamilies(families);
            vkGetPhysicalDeviceQueueFamilyProperties(candidate, &families, queueFamilies.data());
            for (std::uint32_t f = 0; f < families; ++f) {
                if (!(queueFamilies[f].queueFlags & VK_QUEUE_COMPUTE_BIT) || !(queueFamilies[f].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
                const int rank = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 : properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
                if (rank > best) best = rank, physical = candidate, family = f, name = properties.deviceName, largest3d = properties.limits.maxImageDimension3D;
                break;
            }
        }
        if (!physical) return "there is no graphics card with a Vulkan driver";
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        VkFormatProperties format{};
        vkGetPhysicalDeviceFormatProperties(physical, VK_FORMAT_R16_UNORM, &format);
        sixteen = (format.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
        std::uint32_t extensionCount = 0;
        vkEnumerateDeviceExtensionProperties(physical, nullptr, &extensionCount, nullptr);
        std::vector<VkExtensionProperties> available(extensionCount);
        vkEnumerateDeviceExtensionProperties(physical, nullptr, &extensionCount, available.data());
        if (!std::ranges::any_of(available, [](const auto& e) { return std::string_view("VK_KHR_swapchain") == e.extensionName; })) return "the card cannot present into a window";
        const std::array<const char*, 1> extensions{"VK_KHR_swapchain"};
        const float priority = 1;
        auto queueInfo = make<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
        queueInfo.queueFamilyIndex = family;
        queueInfo.queueCount = 1;
        queueInfo.pQueuePriorities = &priority;
        auto deviceInfo = make<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
        deviceInfo.queueCreateInfoCount = 1;
        deviceInfo.pQueueCreateInfos = &queueInfo;
        deviceInfo.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
        deviceInfo.ppEnabledExtensionNames = extensions.data();
        if (vkCreateDevice(physical, &deviceInfo, nullptr, &device) != VK_SUCCESS) return "the Vulkan device could not be created";
#define X(function) function = reinterpret_cast<PFN_##function>(vkGetDeviceProcAddr(device, #function));
        VK_DEVICE_FUNCTIONS(X)
#undef X
        vkGetDeviceQueue(device, family, 0, &queue);

        auto poolInfo = make<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = family;
        vkCreateCommandPool(device, &poolInfo, nullptr, &pool);
        auto commandInfo = make<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
        commandInfo.commandPool = pool;
        commandInfo.commandBufferCount = 1;
        vkAllocateCommandBuffers(device, &commandInfo, &commands);
        const auto fenceInfo = make<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
        vkCreateFence(device, &fenceInfo, nullptr, &fence);
        vkCreateFence(device, &fenceInfo, nullptr, &window.acquired);
        auto samplerInfo = make<VkSamplerCreateInfo>(VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO);
        samplerInfo.magFilter = samplerInfo.minFilter = VK_FILTER_LINEAR;
        samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        samplerInfo.addressModeU = samplerInfo.addressModeV = samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        vkCreateSampler(device, &samplerInfo, nullptr, &sampler);
        std::array<VkDescriptorSetLayoutBinding, bindings> slots{};
        for (std::uint32_t b = 0; b < bindings; ++b)
            slots[b] = {b, b == 0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : b < 8 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        auto setInfo = make<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
        setInfo.bindingCount = bindings;
        setInfo.pBindings = slots.data();
        vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &setLayout);
        const VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, 64};
        auto layoutInfo = make<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &setLayout;
        layoutInfo.pushConstantRangeCount = 1;
        layoutInfo.pPushConstantRanges = &range;
        vkCreatePipelineLayout(device, &layoutInfo, nullptr, &layout);
        const std::array sizes{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 32}, VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 32 * 7},
                               VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 32 * 2}};
        auto descriptorInfo = make<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
        descriptorInfo.maxSets = 32;
        descriptorInfo.poolSizeCount = static_cast<std::uint32_t>(sizes.size());
        descriptorInfo.pPoolSizes = sizes.data();
        vkCreateDescriptorPool(device, &descriptorInfo, nullptr, &descriptors);

        volumePass = makePipeline(shaders::volume);
        slabPass = makePipeline(shaders::slab);
        composePass = makePipeline(shaders::compose);
        paintPass = makePipeline(shaders::paint);
        blurPass = makePipeline(shaders::blur);
        glassPass = makePipeline(shaders::glass);
        if (!volumePass || !slabPass || !composePass || !paintPass || !blurPass || !glassPass) return "the driver refused a shader";

        staging = makeBuffer(stagingBytes);
        uniform = makeBuffer(sizeof(FrameData));
        blank3d = makeTexture(1, 1, 1, VK_FORMAT_R8_UNORM, false);
        blank16 = makeTexture(1, 1, 0, VK_FORMAT_R16G16B16A16_SFLOAT, true);
        blank8 = makeTexture(1, 1, 0, VK_FORMAT_R8G8B8A8_UNORM, true);
        palettes = makeTexture(256, 1, 0, VK_FORMAT_R8G8B8A8_UNORM, false);
        if (!staging.mapped || !uniform.mapped || !blank3d.handle || !blank16.handle || !blank8.handle || !palettes.handle) return "the card has no memory left";
        if (!settle({&blank3d, &blank16, &blank8, &palettes})) return "the card does not answer";
        return {};
    }

    void destroy() {
        if (device) {
            vkDeviceWaitIdle(device);
            dropWindow();
            if (window.acquired) vkDestroyFence(device, window.acquired, nullptr);
            dropSizes();
            for (auto* t : {&volumes[0], &volumes[1], &palettes, &blank3d, &blank16, &blank8}) destroyTexture(*t);
            destroyBuffer(staging);
            destroyBuffer(uniform);
            for (auto p : {volumePass, slabPass, composePass, paintPass, blurPass, glassPass})
                if (p) vkDestroyPipeline(device, p, nullptr);
            if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
            if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
            if (descriptors) vkDestroyDescriptorPool(device, descriptors, nullptr);
            if (sampler) vkDestroySampler(device, sampler, nullptr);
            if (fence) vkDestroyFence(device, fence, nullptr);
            if (pool) vkDestroyCommandPool(device, pool, nullptr);
            vkDestroyDevice(device, nullptr);
        }
        if (instance) vkDestroyInstance(instance, nullptr);
        device = nullptr;
        instance = nullptr;
    }

    void dropSizes() {
        for (auto& t : views) destroyTexture(t);
        for (auto& t : down) destroyTexture(t);
        for (auto& t : up) destroyTexture(t);
        destroyTexture(scene);
        destroyTexture(shown);
        width = height = 0;
    }
    std::expected<void, std::string> resize(std::uint32_t w, std::uint32_t h) {
        if (w == width && h == height) return {};
        vkDeviceWaitIdle(device);
        dropSizes();
        for (auto& t : views) t = makeTexture(w, h, 0, VK_FORMAT_R16G16B16A16_SFLOAT, true);
        scene = makeTexture(w, h, 0, VK_FORMAT_R8G8B8A8_UNORM, true);
        shown = makeTexture(w, h, 0, VK_FORMAT_R8G8B8A8_UNORM, true);
        for (std::uint32_t level = 0; level < down.size(); ++level) down[level] = makeTexture(std::max(1U, w >> (level + 1)), std::max(1U, h >> (level + 1)), 0, VK_FORMAT_R8G8B8A8_UNORM, true);
        for (std::uint32_t level = 0; level < up.size(); ++level) up[level] = makeTexture(down[level].width, down[level].height, 0, VK_FORMAT_R8G8B8A8_UNORM, true);
        bool made = scene.handle && shown.handle;
        for (const auto& t : views) made = made && t.handle;
        for (const auto& t : down) made = made && t.handle;
        for (const auto& t : up) made = made && t.handle;
        if (!made || !settle({&views[0], &views[1], &views[2], &views[3], &scene, &shown, &down[0], &down[1], &down[2], &down[3], &up[0], &up[1], &up[2]})) {
            dropSizes();
            return Error(std::format("the card has no memory for an image of {} x {}", w, h));
        }
        width = w;
        height = h;
        return {};
    }

    // ---- commands

    void barrier(VkPipelineStageFlags from, VkPipelineStageFlags to, VkAccessFlags wrote, VkAccessFlags reads) {
        auto b = make<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
        b.srcAccessMask = wrote;
        b.dstAccessMask = reads;
        vkCmdPipelineBarrier(commands, from, to, 0, 1, &b, 0, nullptr, 0, nullptr);
    }
    void between() {
        barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
    }
    void transition(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags before, VkAccessFlags after) {
        auto b = make<VkImageMemoryBarrier>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER);
        b.srcAccessMask = before;
        b.dstAccessMask = after;
        b.oldLayout = from;
        b.newLayout = to;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    }
    void begin() {
        vkResetCommandBuffer(commands, 0);
        auto info = make<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(commands, &info);
    }
    bool submitAndWait() {
        vkEndCommandBuffer(commands);
        vkResetFences(device, 1, &fence);
        auto info = make<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
        info.commandBufferCount = 1;
        info.pCommandBuffers = &commands;
        return vkQueueSubmit(queue, 1, &info, fence) == VK_SUCCESS && vkWaitForFences(device, 1, &fence, VK_TRUE, 20'000'000'000ULL) == VK_SUCCESS;
    }
    /// Binds a pass: what it reads, and the image it writes, of 16 bits a channel or of 8.
    void bind(VkPipeline pipeline, std::initializer_list<VkImageView> sources, VkImageView target16, VkImageView target8) {
        VkDescriptorSet set = nullptr;
        auto allocate = make<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
        allocate.descriptorPool = descriptors;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &setLayout;
        vkAllocateDescriptorSets(device, &allocate, &set);
        const VkDescriptorBufferInfo buffer{uniform.handle, 0, sizeof(FrameData)};
        std::array<VkDescriptorImageInfo, bindings> infos{};
        std::array<VkWriteDescriptorSet, bindings> writes{};
        std::array<VkImageView, 4> read{blank8.view, blank8.view, blank8.view, blank8.view};
        std::ranges::copy(sources, read.begin());
        const std::array<VkImageView, bindings> shownViews{nullptr, volumes[0].handle ? volumes[0].view : blank3d.view, volumes[1].handle ? volumes[1].view : volumes[0].handle ? volumes[0].view : blank3d.view,
                                                          palettes.view, read[0], read[1], read[2], read[3], target16 ? target16 : blank16.view, target8 ? target8 : blank8.view};
        for (std::uint32_t b = 0; b < bindings; ++b) {
            writes[b] = make<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
            writes[b].dstSet = set;
            writes[b].dstBinding = b;
            writes[b].descriptorCount = 1;
            if (b == 0) {
                writes[b].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                writes[b].pBufferInfo = &buffer;
            } else {
                infos[b] = {b < 8 ? sampler : nullptr, shownViews[b], VK_IMAGE_LAYOUT_GENERAL};
                writes[b].descriptorType = b < 8 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
                writes[b].pImageInfo = &infos[b];
            }
        }
        vkUpdateDescriptorSets(device, bindings, writes.data(), 0, nullptr);
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
    }
    void run(const std::array<Vec4f, 4>& constants, std::uint32_t w, std::uint32_t h) {
        vkCmdPushConstants(commands, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 64, constants.data());
        vkCmdDispatch(commands, (std::max(w, 1U) + 7) / 8, (std::max(h, 1U) + 7) / 8, 1);
    }

    std::expected<void, std::string> copyIn(Texture& texture, std::span<const std::byte> texels, std::size_t bytesPerTexel) {
        const std::size_t slice = static_cast<std::size_t>(texture.width) * texture.height * bytesPerTexel, depth = std::max(texture.depth, 1U);
        if (texels.size() < slice * depth) return Error("the samples do not fill the texture");
        const auto atOnce = std::max<std::size_t>(1, stagingBytes / slice);
        if (slice > stagingBytes) return Error("a slice of this volume is too large for the card");
        for (std::size_t z = 0; z < depth; z += atOnce) {
            const auto layers = std::min(atOnce, depth - z);
            std::memcpy(staging.mapped, texels.data() + z * slice, layers * slice);
            begin();
            VkBufferImageCopy region{};
            region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            region.imageOffset = {0, 0, static_cast<std::int32_t>(z)};
            region.imageExtent = {texture.width, texture.height, static_cast<std::uint32_t>(layers)};
            vkCmdCopyBufferToImage(commands, staging.handle, texture.handle, VK_IMAGE_LAYOUT_GENERAL, 1, &region);
            if (!submitAndWait()) return Error("the card did not take the samples");
        }
        return {};
    }
};

Engine::Engine() : impl(std::make_unique<Impl>()) {}
Engine::~Engine() = default;
std::string Engine::start() { return impl->start(); }
std::string Engine::deviceName() const { return impl->name; }
std::uint32_t Engine::largestSide() const { return impl->largest3d; }
bool Engine::sixteenBits() const { return impl->sixteen; }
double Engine::lastMs() const { return impl->took; }
std::uint64_t Engine::memory() const {
    VkDeviceSize most = 0;
    for (std::uint32_t h = 0; h < impl->memory.memoryHeapCount; ++h) most = std::max(most, impl->memory.memoryHeaps[h].size);
    return most;
}
void Engine::releaseWindow() {
    if (impl->device) impl->dropWindow();
}

std::expected<void, std::string> Engine::setVolume(std::array<std::uint32_t, 3> size, bool sixteen, bool two) {
    auto& v = *impl;
    v.vkDeviceWaitIdle(v.device);
    for (auto& t : v.volumes) v.destroyTexture(t);
    v.two = two;
    v.wide = sixteen;
    if (size[0] == 0) return {};
    for (int slot = 0; slot < (two ? 2 : 1); ++slot) {
        v.volumes[static_cast<std::size_t>(slot)] = v.makeTexture(size[0], size[1], size[2], sixteen ? VK_FORMAT_R16_UNORM : VK_FORMAT_R8_UNORM, false);
        if (!v.volumes[static_cast<std::size_t>(slot)].handle) {
            for (auto& t : v.volumes) v.destroyTexture(t);
            return Error(std::format("the card has no memory for a volume of {} x {} x {}", size[0], size[1], size[2]));
        }
    }
    if (!v.settle({&v.volumes[0], &v.volumes[1]})) return Error("the card does not answer");
    return {};
}

std::expected<void, std::string> Engine::upload(int slot, std::span<const std::byte> texels) {
    auto& texture = impl->volumes[static_cast<std::size_t>(slot & 1)];
    if (!texture.handle) return Error("there is no volume to fill");
    return impl->copyIn(texture, texels, impl->wide ? 2 : 1);
}

void Engine::setPalettes(std::span<const std::uint32_t> colours, std::uint32_t rows) {
    auto& v = *impl;
    v.vkDeviceWaitIdle(v.device);
    v.destroyTexture(v.palettes);
    v.palettes = v.makeTexture(256, rows, 0, VK_FORMAT_R8G8B8A8_UNORM, false);
    if (!v.palettes.handle || !v.settle({&v.palettes})) return;
    static_cast<void>(v.copyIn(v.palettes, std::as_bytes(colours), 4));
}

std::expected<void, std::string> Engine::render(const Draw& draw, std::uint32_t width, std::uint32_t height, const Present& present) {
    auto& v = *impl;
    const auto started = std::chrono::steady_clock::now();
    if (const auto ready = v.prepareWindow(present.window, width, height); !ready) return ready;
    if (const auto sized = v.resize(width, height); !sized) return sized;
    std::memcpy(v.uniform.mapped, &draw.frame, sizeof(FrameData));
    const std::array<Vec4f, 4> none{};
    v.vkResetDescriptorPool(v.device, v.descriptors, 0);
    v.begin();
    const auto count = static_cast<std::size_t>(std::clamp(draw.frame.counts[0], 0.0F, 4.0F));
    for (std::size_t i = 0; i < count; ++i) {
        if (!draw.render[i]) continue;
        const auto& view = draw.frame.views[i];
        const bool space = view.shape[1] < 0.5F;
        v.bind(space ? v.volumePass : v.slabPass, {}, v.views[i].view, nullptr);
        auto constants = none;
        constants[0][0] = static_cast<float>(i);
        const float part = space ? view.shape[2] : 1.0F;
        v.run(constants, static_cast<std::uint32_t>(std::max(1.0F, std::floor(view.rect[2] * part))), static_cast<std::uint32_t>(std::max(1.0F, std::floor(view.rect[3] * part))));
    }
    if (draw.compose) {
        v.between();
        v.bind(v.composePass, {v.views[0].view, v.views[1].view, v.views[2].view, v.views[3].view}, nullptr, v.scene.view);
        v.run(none, width, height);
        if (!draw.strokes.empty()) {
            v.bind(v.paintPass, {}, nullptr, v.scene.view);
            for (const auto& stroke : draw.strokes) {
                v.between();
                const float reach = stroke.c[1] * 0.5F + 2.0F;
                const float w = stroke.c[0] < 0.5F ? std::abs(stroke.a[2] - stroke.a[0]) + 2 * reach : 2 * (stroke.a[2] + reach);
                const float h = stroke.c[0] < 0.5F ? std::abs(stroke.a[3] - stroke.a[1]) + 2 * reach : 2 * (stroke.a[2] + reach);
                v.run({stroke.a, stroke.colour, stroke.c, stroke.clip}, static_cast<std::uint32_t>(std::min(w + 2, 16384.0F)), static_cast<std::uint32_t>(std::min(h + 2, 16384.0F)));
            }
        }
        // Smaller and softer, then larger again: what is under the glass of the page.
        const Impl::Texture* from = &v.scene;
        const auto step = [&](const Impl::Texture& to, bool larger) {
            v.between();
            v.bind(v.blurPass, {from->view}, nullptr, to.view);
            auto constants = none;
            constants[0] = {1.0F, 1.0F, 1.0F / static_cast<float>(from->width), 1.0F / static_cast<float>(from->height)};
            constants[1][0] = larger ? 1.0F : 0.0F;
            v.run(constants, to.width, to.height);
            from = &to;
        };
        for (const auto& level : v.down) step(level, false);
        for (std::size_t level = v.up.size(); level-- > 0;) step(v.up[level], true);
    }
    v.between();
    v.bind(v.glassPass, {v.scene.view, v.up[0].view}, nullptr, v.shown.view);
    auto constants = none;
    constants[0] = {1.0F, 1.0F, 1.0F, 1.0F};
    v.run(constants, width, height);
    if (!v.submitAndWait()) return Error("the card did not finish a frame: the device is lost");
    v.took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    return v.showInWindow();
}

std::vector<std::uint8_t> Engine::readImage(std::uint32_t& width, std::uint32_t& height) {
    auto& v = *impl;
    width = v.width;
    height = v.height;
    const auto bytes = static_cast<VkDeviceSize>(width) * height * 4;
    if (bytes == 0) return {};
    auto buffer = v.makeBuffer(bytes);
    if (!buffer.mapped) return {};
    v.begin();
    v.barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {width, height, 1};
    // The scene, not what the window shows: a picture has no glass on it.
    v.vkCmdCopyImageToBuffer(v.commands, v.scene.handle, VK_IMAGE_LAYOUT_GENERAL, buffer.handle, 1, &region);
    std::vector<std::uint8_t> pixels;
    if (v.submitAndWait()) pixels.assign(buffer.mapped, buffer.mapped + bytes);
    v.destroyBuffer(buffer);
    return pixels;
}

}  // namespace voxelkit::viewer
