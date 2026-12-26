// The Vulkan 1.0 renderer.
//
// Every window is drawn into an image of 4 samples a pixel, which resolves into one of 1;
// that is copied to the window's swapchain. So the pipeline does not depend on a window's
// format, and what was drawn can be read back.
#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define VK_USE_PLATFORM_WIN32_KHR
#else
#include <dlfcn.h>
#endif

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <cstddef>
#include <cstring>
#include <iterator>

#include "renderer_common.hpp"
#include "vulkan_shaders.hpp"
#if !defined(_WIN32)
#include "wayland.hpp"
#endif

namespace finlet::render {

namespace {

#if defined(_WIN32)
#define FINLET_VK_SURFACE(X) X(CreateWin32SurfaceKHR)
#else
/* VK_KHR_xlib_surface and VK_KHR_wayland_surface, declared here: Vulkan's own headers for them need
   X11's and Wayland's. */
struct XlibSurfaceInfo {
    VkStructureType type;
    const void *next;
    VkFlags flags;
    void *display;
    unsigned long window;
};
struct WaylandSurfaceInfo {
    VkStructureType type;
    const void *next;
    VkFlags flags;
    void *display, *surface;
};
constexpr auto xlib_surface_info = static_cast<VkStructureType>(1000004000);
constexpr auto wayland_surface_info = static_cast<VkStructureType>(1000006000);
template <class Info>
using CreateSurface = VkResult(VKAPI_PTR *)(VkInstance, const Info *, const VkAllocationCallbacks *, VkSurfaceKHR *);
#define FINLET_VK_SURFACE(X)    // (found when a surface is made: there is one of the two)
#endif

#define FINLET_VK_INSTANCE(X)                                                                                  \
    FINLET_VK_SURFACE(X) X(CreateDevice) X(DestroyInstance) X(DestroySurfaceKHR)                           \
    X(EnumerateDeviceExtensionProperties) X(EnumeratePhysicalDevices) X(GetDeviceProcAddr)                     \
    X(GetPhysicalDeviceMemoryProperties) X(GetPhysicalDeviceProperties)                                        \
    X(GetPhysicalDeviceQueueFamilyProperties) X(GetPhysicalDeviceSurfaceCapabilitiesKHR)                       \
    X(GetPhysicalDeviceSurfaceFormatsKHR) X(GetPhysicalDeviceSurfacePresentModesKHR)                           \
    X(GetPhysicalDeviceSurfaceSupportKHR)

#define FINLET_VK_DEVICE(X)                                                                                    \
    X(AcquireNextImageKHR) X(AllocateCommandBuffers) X(AllocateDescriptorSets) X(AllocateMemory)               \
    X(BeginCommandBuffer) X(BindBufferMemory) X(BindImageMemory) X(CmdBeginRenderPass)                         \
    X(CmdBindDescriptorSets) X(CmdBindIndexBuffer) X(CmdBindPipeline) X(CmdBindVertexBuffers)                  \
    X(CmdBlitImage) X(CmdCopyBufferToImage) X(CmdCopyImageToBuffer) X(CmdDrawIndexed) X(CmdEndRenderPass)      \
    X(CmdPipelineBarrier) X(CmdPushConstants) X(CmdSetScissor) X(CmdSetViewport) X(CreateBuffer)               \
    X(CreateCommandPool) X(CreateDescriptorPool) X(CreateDescriptorSetLayout) X(CreateFence)                   \
    X(CreateFramebuffer) X(CreateGraphicsPipelines) X(CreateImage) X(CreateImageView) X(CreatePipelineLayout)  \
    X(CreateRenderPass) X(CreateSampler) X(CreateSemaphore) X(CreateShaderModule) X(CreateSwapchainKHR)        \
    X(DestroyBuffer) X(DestroyCommandPool) X(DestroyDescriptorPool) X(DestroyDescriptorSetLayout)              \
    X(DestroyDevice) X(DestroyFence) X(DestroyFramebuffer) X(DestroyImage) X(DestroyImageView)                 \
    X(DestroyPipeline) X(DestroyPipelineLayout) X(DestroyRenderPass) X(DestroySampler) X(DestroySemaphore)     \
    X(DestroyShaderModule) X(DestroySwapchainKHR) X(DeviceWaitIdle) X(EndCommandBuffer) X(FreeMemory)          \
    X(GetBufferMemoryRequirements) X(GetDeviceQueue) X(GetImageMemoryRequirements) X(GetSwapchainImagesKHR)    \
    X(MapMemory) X(QueuePresentKHR) X(QueueSubmit) X(ResetCommandPool) X(ResetDescriptorPool) X(ResetFences)   \
    X(UpdateDescriptorSets) X(WaitForFences)

struct Functions {
#define X(name) PFN_vk##name name = nullptr;
    FINLET_VK_INSTANCE(X)
    FINLET_VK_DEVICE(X)
#undef X
};

constexpr VkFormat color_format = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkSampleCountFlagBits sample_count = VK_SAMPLE_COUNT_4_BIT;    // every device has it
constexpr std::uint32_t frames_ahead = 2, sets_in_pool = 64;

constexpr VkImageSubresourceRange whole{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
constexpr VkImageSubresourceLayers layer{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};

/* A Vulkan structure of a type, all else zero. */
template <class T>
T make(VkStructureType type) {
    T t{};
    t.sType = type;
    return t;
}

class Vulkan final : public WindowRenderer {
public:
    explicit Vulkan(WindowSystem &system) : system_(system) {}
    ~Vulkan() override;
    bool start();

    RendererKind kind() const noexcept override { return RendererKind::vulkan; }
    const char *device_name() const noexcept override { return about_.deviceName; }
    void render(const Frame &frame) override;
    void forget_window(WindowId window) override;
    bool lost() const noexcept override { return lost_; }
    bool capture(WindowId window, Vector<std::uint8_t> &pixels, std::uint32_t &width, std::uint32_t &height) override;
    void *native_device() const noexcept override { return device_; }

private:
    struct Image {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
    };
    struct Buffer {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        std::byte *data = nullptr;    // mapped as long as it lives
        VkDeviceSize size = 0;
    };
    struct Texture {
        Image image;
        TextureFormat format = TextureFormat::rgba8;
        TextureFilter filter = TextureFilter::linear;
        std::uint32_t width = 0, height = 0;
    };
    struct SwapImage {
        VkImage image = VK_NULL_HANDLE;
        VkSemaphore drawn = VK_NULL_HANDLE;    // signalled when it may be shown
    };
    struct Target {
        VkSurfaceKHR surface = VK_NULL_HANDLE;
        VkSwapchainKHR chain = VK_NULL_HANDLE;
        Vector<SwapImage> images;
        VkSemaphore acquired[frames_ahead] = {};
        Image samples, color;
        VkFramebuffer framebuffer = VK_NULL_HANDLE;
        std::uint32_t width = 0, height = 0;
        bool vsync = true;
        bool stale = false;          // to be made again
        bool no_surface = false;     // its surface too
        bool drawn = false;
        std::uint32_t current = 0;   // the image being drawn
        bool in_frame = false;
    };
    /* What one frame uses until the card is done with it. */
    struct Flight {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer commands = VK_NULL_HANDLE;
        VkFence done = VK_NULL_HANDLE;
        Buffer vertices, indices, pixels;
        Vector<Buffer> old_buffers;
        Vector<Image> old_images;
        Vector<VkDescriptorPool> set_pools;
        std::uint32_t sets = 0;
        Map<std::uint64_t, VkDescriptorSet> set_of;    // by image view, for this frame
    };

    bool check(VkResult r, Target *t = nullptr) {
        if (r == VK_ERROR_DEVICE_LOST) lost_ = true;
        if (r == VK_ERROR_SURFACE_LOST_KHR && t) t->stale = t->no_surface = true;
        return r >= VK_SUCCESS;
    }
    bool make_instance();
    bool make_device(VkSurfaceKHR surface);
    bool make_pipeline();
    bool make_flights();

    std::uint32_t memory_type(std::uint32_t allowed, VkMemoryPropertyFlags need) const;
    bool make_buffer(VkDeviceSize size, VkBufferUsageFlags usage, Buffer &out);
    bool make_image(std::uint32_t width, std::uint32_t height, VkFormat format, VkSampleCountFlagBits samples,
                    VkImageUsageFlags usage, bool one_channel, Image &out);
    void destroy(Buffer &b);
    void destroy(Image &i);
    /* A frame's buffer with room for `need` bytes; its contents are lost when it grows. */
    bool room(Buffer &b, VkDeviceSize need, VkBufferUsageFlags usage);

    VkSurfaceKHR make_surface(WindowId window);
    Target *target(WindowId window);
    bool make_chain(WindowId window, Target &t);
    void destroy_chain(Target &t);
    bool acquire(WindowId window, Target &t);

    void barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags after,
                 VkPipelineStageFlags before, VkAccessFlags wrote, VkAccessFlags uses);
    void apply(const Vector<TextureRequest> &requests);
    VkDescriptorSet set_for(VkImageView view, bool nearest);
    void draw(const DrawData &d, Target &t, std::uint32_t &index, std::int32_t &vertex);

    bool on_wayland() const { return system_.native(0).kind == NativeWindow::Kind::wayland; }

    WindowSystem &system_;
#if !defined(_WIN32)
    wayland::Pace pace_;
#endif
    Functions vk;
    void *library_ = nullptr;
    PFN_vkGetInstanceProcAddr find_ = nullptr;
    bool lost_ = false;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkPhysicalDevice card_ = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties about_{};
    VkPhysicalDeviceMemoryProperties memory_{};
    VkDevice device_ = VK_NULL_HANDLE;
    std::uint32_t family_ = 0;
    VkQueue queue_ = VK_NULL_HANDLE;
    VkRenderPass pass_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    VkSampler linear_ = VK_NULL_HANDLE, nearest_ = VK_NULL_HANDLE;
    Flight flights_[frames_ahead];
    std::uint32_t frame_ = 0;
    Flight *now_ = nullptr;
    Map<std::uint64_t, Texture> textures_;
    Image white_;
    bool white_ready_ = false;
    Map<WindowId, Target> targets_;
};

// ---- the device ----

bool Vulkan::make_instance() {
    constexpr const char *entry = "vkGetInstanceProcAddr";
#if defined(_WIN32)
    library_ = LoadLibraryExW(L"vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library_) return false;
    void *found = reinterpret_cast<void *>(GetProcAddress(static_cast<HMODULE>(library_), entry));
#else
    library_ = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!library_) return false;
    void *found = dlsym(library_, entry);
#endif
    find_ = reinterpret_cast<PFN_vkGetInstanceProcAddr>(found);
    if (!find_) return false;
    auto create = reinterpret_cast<PFN_vkCreateInstance>(find_(nullptr, "vkCreateInstance"));
    if (!create) return false;
    auto app = make<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);
    app.pEngineName = "Finlet";
    app.apiVersion = VK_API_VERSION_1_0;
#if defined(_WIN32)
    const char *surface_extension = VK_KHR_WIN32_SURFACE_EXTENSION_NAME;
#else
    const char *surface_extension = on_wayland() ? "VK_KHR_wayland_surface" : "VK_KHR_xlib_surface";
#endif
    const char *extensions[] = {VK_KHR_SURFACE_EXTENSION_NAME, surface_extension};
    auto info = make<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = static_cast<std::uint32_t>(std::size(extensions));
    info.ppEnabledExtensionNames = extensions;
    if (create(&info, nullptr, &instance_) != VK_SUCCESS) {
        instance_ = VK_NULL_HANDLE;
        return false;
    }
    bool all = true;
#define X(name)                                                                  \
    vk.name = reinterpret_cast<PFN_vk##name>(find_(instance_, "vk" #name));      \
    all = all && vk.name;
    FINLET_VK_INSTANCE(X)
#undef X
    return all;
}

/* The card that can show on the surface: one of its own memory before one in the processor,
   before a software one. */
bool Vulkan::make_device(VkSurfaceKHR surface) {
    std::uint32_t count = 0;
    vk.EnumeratePhysicalDevices(instance_, &count, nullptr);
    Vector<VkPhysicalDevice> cards(count);
    if (count == 0 || vk.EnumeratePhysicalDevices(instance_, &count, cards.data()) < VK_SUCCESS) return false;
    int best = -1;
    for (std::uint32_t c = 0; c < count; ++c) {
        std::uint32_t n = 0;
        vk.EnumerateDeviceExtensionProperties(cards[c], nullptr, &n, nullptr);
        Vector<VkExtensionProperties> extensions(n);
        vk.EnumerateDeviceExtensionProperties(cards[c], nullptr, &n, extensions.data());
        if (std::none_of(extensions.begin(), extensions.end(), [](const VkExtensionProperties &e) {
                return std::strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0;
            }))
            continue;
        vk.GetPhysicalDeviceQueueFamilyProperties(cards[c], &n, nullptr);
        Vector<VkQueueFamilyProperties> families(n);
        vk.GetPhysicalDeviceQueueFamilyProperties(cards[c], &n, families.data());
        for (std::uint32_t f = 0; f < n; ++f) {
            VkBool32 shows = VK_FALSE;
            vk.GetPhysicalDeviceSurfaceSupportKHR(cards[c], f, surface, &shows);
            if (!shows || !(families[f].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
            VkPhysicalDeviceProperties about;
            vk.GetPhysicalDeviceProperties(cards[c], &about);
            int score = about.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? 3
                        : about.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                        : about.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU            ? 0
                                                                                     : 1;
            if (score > best) {
                best = score;
                card_ = cards[c];
                about_ = about;
                family_ = f;
            }
            break;
        }
    }
    if (best < 0) return false;
    vk.GetPhysicalDeviceMemoryProperties(card_, &memory_);
    const float priority = 1.0f;
    auto queue = make<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    queue.queueFamilyIndex = family_;
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;
    const char *extension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    auto info = make<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue;
    info.enabledExtensionCount = 1;
    info.ppEnabledExtensionNames = &extension;
    if (vk.CreateDevice(card_, &info, nullptr, &device_) != VK_SUCCESS) {
        device_ = VK_NULL_HANDLE;
        return false;
    }
    bool all = true;
#define X(name)                                                                                 \
    vk.name = reinterpret_cast<PFN_vk##name>(vk.GetDeviceProcAddr(device_, "vk" #name));        \
    all = all && vk.name;
    FINLET_VK_DEVICE(X)
#undef X
    if (all) vk.GetDeviceQueue(device_, family_, 0, &queue_);
    return all;
}

bool Vulkan::make_pipeline() {
    // Drawn with 4 samples, resolved into 1.
    VkAttachmentDescription attachments[2]{};
    attachments[0].format = color_format;
    attachments[0].samples = sample_count;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachments[1] = attachments[0];
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    VkAttachmentReference color{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference resolve{1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color;
    subpass.pResolveAttachments = &resolve;
    // The images are the last frame's too: it wrote them and copied from them.
    VkSubpassDependency dependencies[2]{};
    dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[0].dstSubpass = 0;
    dependencies[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
    dependencies[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;
    dependencies[1].srcSubpass = 0;
    dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[1].dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT;
    dependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dependencies[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    auto pass = make<VkRenderPassCreateInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO);
    pass.attachmentCount = 2;
    pass.pAttachments = attachments;
    pass.subpassCount = 1;
    pass.pSubpasses = &subpass;
    pass.dependencyCount = 2;
    pass.pDependencies = dependencies;
    if (vk.CreateRenderPass(device_, &pass, nullptr, &pass_) != VK_SUCCESS) return false;

    auto sampler = make<VkSamplerCreateInfo>(VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO);
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vk.CreateSampler(device_, &sampler, nullptr, &linear_) != VK_SUCCESS) return false;
    sampler.magFilter = VK_FILTER_NEAREST;
    if (vk.CreateSampler(device_, &sampler, nullptr, &nearest_) != VK_SUCCESS) return false;

    VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT,
                                         nullptr};
    auto set = make<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    set.bindingCount = 1;
    set.pBindings = &binding;
    if (vk.CreateDescriptorSetLayout(device_, &set, nullptr, &set_layout_) != VK_SUCCESS) return false;
    VkPushConstantRange constants{VK_SHADER_STAGE_VERTEX_BIT, 0, 2 * sizeof(float)};
    auto layout = make<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &set_layout_;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &constants;
    if (vk.CreatePipelineLayout(device_, &layout, nullptr, &layout_) != VK_SUCCESS) return false;

    auto module = [this](const std::uint32_t *code, std::size_t bytes) {
        auto info = make<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        info.codeSize = bytes;
        info.pCode = code;
        VkShaderModule m = VK_NULL_HANDLE;
        return vk.CreateShaderModule(device_, &info, nullptr, &m) == VK_SUCCESS ? m : VK_NULL_HANDLE;
    };
    VkShaderModule vertex = module(vertex_spirv, sizeof vertex_spirv);
    VkShaderModule fragment = module(fragment_spirv, sizeof fragment_spirv);
    VkPipelineShaderStageCreateInfo stages[2] = {
        make<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO),
        make<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO)};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment;
    stages[1].pName = "main";
    VkVertexInputBindingDescription from{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attributes[] = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, pos)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv)},
        {2, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(Vertex, color)}};
    auto input = make<VkPipelineVertexInputStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
    input.vertexBindingDescriptionCount = 1;
    input.pVertexBindingDescriptions = &from;
    input.vertexAttributeDescriptionCount = 3;
    input.pVertexAttributeDescriptions = attributes;
    auto assembly =
        make<VkPipelineInputAssemblyStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    auto view = make<VkPipelineViewportStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
    view.viewportCount = view.scissorCount = 1;
    auto raster = make<VkPipelineRasterizationStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.lineWidth = 1.0f;
    auto multisample = make<VkPipelineMultisampleStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
    multisample.rasterizationSamples = sample_count;
    VkPipelineColorBlendAttachmentState over{VK_TRUE,
                                             VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD,
                                             VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD,
                                             0xF};
    auto blend = make<VkPipelineColorBlendStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
    blend.attachmentCount = 1;
    blend.pAttachments = &over;
    const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    auto dynamic = make<VkPipelineDynamicStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO);
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = states;
    auto info = make<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &view;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = layout_;
    info.renderPass = pass_;
    bool ok = vertex && fragment &&
              vk.CreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline_) == VK_SUCCESS;
    vk.DestroyShaderModule(device_, vertex, nullptr);
    vk.DestroyShaderModule(device_, fragment, nullptr);
    return ok;
}

bool Vulkan::make_flights() {
    for (Flight &f : flights_) {
        auto pool = make<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
        pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pool.queueFamilyIndex = family_;
        if (vk.CreateCommandPool(device_, &pool, nullptr, &f.pool) != VK_SUCCESS) return false;
        auto commands = make<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
        commands.commandPool = f.pool;
        commands.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        commands.commandBufferCount = 1;
        if (vk.AllocateCommandBuffers(device_, &commands, &f.commands) != VK_SUCCESS) return false;
        auto fence = make<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
        fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        if (vk.CreateFence(device_, &fence, nullptr, &f.done) != VK_SUCCESS) return false;
    }
    return make_image(1, 1, color_format, VK_SAMPLE_COUNT_1_BIT,
                      VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, false, white_);
}

bool Vulkan::start() {
    if (!make_instance()) return false;
#if !defined(_WIN32)
    if (on_wayland() && !pace_.start(system_.native(0).display)) return false;
#endif
    Target main;
    main.surface = make_surface(0);
    if (!main.surface) return false;
    // (In the map first, so that it is given back whatever fails.)
    VkSurfaceKHR surface = main.surface;
    targets_.emplace(0, std::move(main));
    if (!make_device(surface) || !make_pipeline() || !make_flights()) return false;
    WindowSystem::Pixels size = system_.framebuffer_size(0);
    return size.width == 0 || size.height == 0 || target(0) != nullptr;
}

Vulkan::~Vulkan() {
    bool device = device_ && vk.DeviceWaitIdle && vk.DestroyDevice;
    if (device) {
        vk.DeviceWaitIdle(device_);
        for (auto &[id, t] : targets_) destroy_chain(t);
        for (auto &[id, t] : textures_) destroy(t.image);
        destroy(white_);
        for (Flight &f : flights_) {
            for (Buffer *b : {&f.vertices, &f.indices, &f.pixels}) destroy(*b);
            for (Buffer &b : f.old_buffers) destroy(b);
            for (Image &i : f.old_images) destroy(i);
            for (VkDescriptorPool p : f.set_pools) vk.DestroyDescriptorPool(device_, p, nullptr);
            vk.DestroyFence(device_, f.done, nullptr);
            vk.DestroyCommandPool(device_, f.pool, nullptr);
        }
        vk.DestroyPipeline(device_, pipeline_, nullptr);
        vk.DestroyPipelineLayout(device_, layout_, nullptr);
        vk.DestroyDescriptorSetLayout(device_, set_layout_, nullptr);
        vk.DestroySampler(device_, linear_, nullptr);
        vk.DestroySampler(device_, nearest_, nullptr);
        vk.DestroyRenderPass(device_, pass_, nullptr);
        vk.DestroyDevice(device_, nullptr);
    }
    if (instance_ && vk.DestroySurfaceKHR)
        for (auto &[id, t] : targets_) vk.DestroySurfaceKHR(instance_, t.surface, nullptr);
    if (instance_ && vk.DestroyInstance) vk.DestroyInstance(instance_, nullptr);
#if defined(_WIN32)
    if (library_) FreeLibrary(static_cast<HMODULE>(library_));
#else
    if (library_) dlclose(library_);
#endif
}

// ---- memory ----

std::uint32_t Vulkan::memory_type(std::uint32_t allowed, VkMemoryPropertyFlags need) const {
    for (std::uint32_t i = 0; i < memory_.memoryTypeCount; ++i)
        if ((allowed >> i & 1) && (memory_.memoryTypes[i].propertyFlags & need) == need) return i;
    return UINT32_MAX;
}

bool Vulkan::make_buffer(VkDeviceSize size, VkBufferUsageFlags usage, Buffer &out) {
    auto info = make<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    info.size = size;
    info.usage = usage;
    if (!check(vk.CreateBuffer(device_, &info, nullptr, &out.buffer))) return false;
    VkMemoryRequirements need;
    vk.GetBufferMemoryRequirements(device_, out.buffer, &need);
    auto memory = make<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    memory.allocationSize = need.size;
    memory.memoryTypeIndex = memory_type(need.memoryTypeBits,
                                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    void *data = nullptr;
    if (memory.memoryTypeIndex == UINT32_MAX || !check(vk.AllocateMemory(device_, &memory, nullptr, &out.memory)) ||
        !check(vk.BindBufferMemory(device_, out.buffer, out.memory, 0)) ||
        !check(vk.MapMemory(device_, out.memory, 0, VK_WHOLE_SIZE, 0, &data))) {
        destroy(out);
        return false;
    }
    out.data = static_cast<std::byte *>(data);
    out.size = size;
    return true;
}

void Vulkan::destroy(Buffer &b) {
    if (b.buffer) vk.DestroyBuffer(device_, b.buffer, nullptr);
    if (b.memory) vk.FreeMemory(device_, b.memory, nullptr);
    b = {};
}

bool Vulkan::make_image(std::uint32_t width, std::uint32_t height, VkFormat format, VkSampleCountFlagBits samples,
                        VkImageUsageFlags usage, bool one_channel, Image &out) {
    auto info = make<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {width, height, 1};
    info.mipLevels = info.arrayLayers = 1;
    info.samples = samples;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    if (width == 0 || height == 0 || width > about_.limits.maxImageDimension2D ||
        height > about_.limits.maxImageDimension2D || !check(vk.CreateImage(device_, &info, nullptr, &out.image)))
        return false;
    VkMemoryRequirements need;
    vk.GetImageMemoryRequirements(device_, out.image, &need);
    auto memory = make<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    memory.allocationSize = need.size;
    memory.memoryTypeIndex = memory_type(need.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    auto view = make<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
    view.image = out.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = format;
    // One channel is read as (a, a, a, a).
    if (one_channel)
        view.components = {VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_R};
    view.subresourceRange = whole;
    if (memory.memoryTypeIndex == UINT32_MAX || !check(vk.AllocateMemory(device_, &memory, nullptr, &out.memory)) ||
        !check(vk.BindImageMemory(device_, out.image, out.memory, 0)) ||
        !check(vk.CreateImageView(device_, &view, nullptr, &out.view))) {
        destroy(out);
        return false;
    }
    return true;
}

void Vulkan::destroy(Image &i) {
    if (i.view) vk.DestroyImageView(device_, i.view, nullptr);
    if (i.image) vk.DestroyImage(device_, i.image, nullptr);
    if (i.memory) vk.FreeMemory(device_, i.memory, nullptr);
    i = {};
}

bool Vulkan::room(Buffer &b, VkDeviceSize need, VkBufferUsageFlags usage) {
    if (b.buffer && b.size >= need) return true;
    if (b.buffer) now_->old_buffers.push_back(b);
    b = {};
    return make_buffer(std::max<VkDeviceSize>(need + need / 2, 65536), usage, b);
}

// ---- windows ----

VkSurfaceKHR Vulkan::make_surface(WindowId window) {
    NativeWindow native = system_.native(window);
    if (!native.window) return VK_NULL_HANDLE;
    VkSurfaceKHR s = VK_NULL_HANDLE;
#if defined(_WIN32)
    if (native.kind != NativeWindow::Kind::win32) return VK_NULL_HANDLE;
    auto info = make<VkWin32SurfaceCreateInfoKHR>(VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR);
    info.hinstance = static_cast<HINSTANCE>(native.display);
    info.hwnd = static_cast<HWND>(native.window);
    const VkResult r = vk.CreateWin32SurfaceKHR(instance_, &info, nullptr, &s);
#else
    VkResult r = VK_ERROR_EXTENSION_NOT_PRESENT;
    if (native.kind == NativeWindow::Kind::wayland) {
        const WaylandSurfaceInfo info{wayland_surface_info, nullptr, 0, native.display, native.window};
        auto create = reinterpret_cast<CreateSurface<WaylandSurfaceInfo>>(find_(instance_, "vkCreateWaylandSurfaceKHR"));
        if (create) r = create(instance_, &info, nullptr, &s);
    } else if (native.kind == NativeWindow::Kind::x11) {
        const XlibSurfaceInfo info{xlib_surface_info, nullptr, 0, native.display,
                                   static_cast<unsigned long>(reinterpret_cast<std::uintptr_t>(native.window))};
        auto create = reinterpret_cast<CreateSurface<XlibSurfaceInfo>>(find_(instance_, "vkCreateXlibSurfaceKHR"));
        if (create) r = create(instance_, &info, nullptr, &s);
    }
#endif
    return r == VK_SUCCESS ? s : VK_NULL_HANDLE;
}

Vulkan::Target *Vulkan::target(WindowId window) {
    auto it = targets_.find(window);
    if (it == targets_.end()) {
        Target made;
        made.surface = make_surface(window);
        if (!made.surface) return nullptr;
        VkBool32 shows = VK_FALSE;
        vk.GetPhysicalDeviceSurfaceSupportKHR(card_, family_, made.surface, &shows);
        if (!shows) {
            vk.DestroySurfaceKHR(instance_, made.surface, nullptr);
            return nullptr;
        }
        it = targets_.emplace(window, std::move(made)).first;
    }
    Target &t = it->second;
    WindowSystem::Pixels size = system_.framebuffer_size(window);
    if (size.width == 0 || size.height == 0) return nullptr;
    if (!t.chain || t.stale || t.width != size.width || t.height != size.height || t.vsync != options.vsync)
        if (!make_chain(window, t)) return nullptr;
    return &t;
}

void Vulkan::destroy_chain(Target &t) {
    if (t.framebuffer) vk.DestroyFramebuffer(device_, t.framebuffer, nullptr);
    t.framebuffer = VK_NULL_HANDLE;
    destroy(t.samples);
    destroy(t.color);
    for (SwapImage &i : t.images) vk.DestroySemaphore(device_, i.drawn, nullptr);
    t.images.clear();
    for (VkSemaphore &s : t.acquired) {
        vk.DestroySemaphore(device_, s, nullptr);
        s = VK_NULL_HANDLE;
    }
    if (t.chain) vk.DestroySwapchainKHR(device_, t.chain, nullptr);
    t.chain = VK_NULL_HANDLE;
    t.width = t.height = 0;
    t.drawn = false;
}

bool Vulkan::make_chain(WindowId window, Target &t) {
    vk.DeviceWaitIdle(device_);
    if (t.no_surface) {
        destroy_chain(t);
        vk.DestroySurfaceKHR(instance_, t.surface, nullptr);
        t.surface = make_surface(window);
        if (!t.surface) return false;
        t.no_surface = false;
    }
    VkSurfaceCapabilitiesKHR can;
    if (!check(vk.GetPhysicalDeviceSurfaceCapabilitiesKHR(card_, t.surface, &can), &t)) return false;
    VkExtent2D size = can.currentExtent;
    if (size.width == UINT32_MAX) {    // it is as large as what is shown on it (Wayland)
        const WindowSystem::Pixels wanted = system_.framebuffer_size(window);
        size = {std::min(wanted.width, can.maxImageExtent.width), std::min(wanted.height, can.maxImageExtent.height)};
    }
    if (size.width == 0 || size.height == 0 ||
        !(can.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
        return false;
    std::uint32_t count = 0;
    vk.GetPhysicalDeviceSurfaceFormatsKHR(card_, t.surface, &count, nullptr);
    Vector<VkSurfaceFormatKHR> formats(count);
    vk.GetPhysicalDeviceSurfaceFormatsKHR(card_, t.surface, &count, formats.data());
    if (formats.empty()) return false;
    // Colours are in sRGB's encoding already: a format that would encode them again is wrong.
    VkSurfaceFormatKHR format{VK_FORMAT_UNDEFINED, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    for (const VkSurfaceFormatKHR &f : formats)
        if (f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR &&
            (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM)) {
            format = f;
            break;
        }
    if (format.format == VK_FORMAT_UNDEFINED) return false;
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;    // the one there always is
    // (On Wayland waiting for the screen may take for ever, so `pace_` does it.)
    if (!options.vsync || on_wayland()) {
        vk.GetPhysicalDeviceSurfacePresentModesKHR(card_, t.surface, &count, nullptr);
        Vector<VkPresentModeKHR> modes(count);
        vk.GetPhysicalDeviceSurfacePresentModesKHR(card_, t.surface, &count, modes.data());
        for (VkPresentModeKHR wanted : {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR})
            if (std::find(modes.begin(), modes.end(), wanted) != modes.end() &&
                !(options.vsync && wanted == VK_PRESENT_MODE_IMMEDIATE_KHR))
                mode = wanted;
    }
    auto info = make<VkSwapchainCreateInfoKHR>(VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR);
    info.surface = t.surface;
    info.minImageCount = can.minImageCount + 1;
    if (can.maxImageCount != 0) info.minImageCount = std::min(info.minImageCount, can.maxImageCount);
    info.imageFormat = format.format;
    info.imageColorSpace = format.colorSpace;
    info.imageExtent = size;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    info.preTransform = can.currentTransform;
    info.compositeAlpha = (can.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                              ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                              : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    info.presentMode = mode;
    info.clipped = VK_TRUE;
    VkSwapchainKHR chain = VK_NULL_HANDLE;
    VkSwapchainKHR old = t.chain;
    info.oldSwapchain = old;
    bool made = check(vk.CreateSwapchainKHR(device_, &info, nullptr, &chain), &t);
    destroy_chain(t);    // (the old one, which is of no use either way now)
    if (!made) return false;
    t.chain = chain;
    t.vsync = options.vsync;
    vk.GetSwapchainImagesKHR(device_, chain, &count, nullptr);
    Vector<VkImage> images(count);
    vk.GetSwapchainImagesKHR(device_, chain, &count, images.data());
    auto semaphore = make<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
    bool ok = true;
    for (VkImage i : images) {
        SwapImage s{i, VK_NULL_HANDLE};
        ok = ok && check(vk.CreateSemaphore(device_, &semaphore, nullptr, &s.drawn));
        t.images.push_back(s);
    }
    for (VkSemaphore &s : t.acquired) ok = ok && check(vk.CreateSemaphore(device_, &semaphore, nullptr, &s));
    ok = ok &&
         make_image(size.width, size.height, color_format, sample_count,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, false, t.samples) &&
         make_image(size.width, size.height, color_format, VK_SAMPLE_COUNT_1_BIT,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, false, t.color);
    if (ok) {
        const VkImageView views[] = {t.samples.view, t.color.view};
        auto framebuffer = make<VkFramebufferCreateInfo>(VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO);
        framebuffer.renderPass = pass_;
        framebuffer.attachmentCount = 2;
        framebuffer.pAttachments = views;
        framebuffer.width = size.width;
        framebuffer.height = size.height;
        framebuffer.layers = 1;
        ok = check(vk.CreateFramebuffer(device_, &framebuffer, nullptr, &t.framebuffer));
    }
    if (!ok) {
        destroy_chain(t);
        return false;
    }
    t.width = size.width;
    t.height = size.height;
    t.stale = false;
    return true;
}

bool Vulkan::acquire(WindowId window, Target &t) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        VkResult r = vk.AcquireNextImageKHR(device_, t.chain, UINT64_MAX, t.acquired[frame_], VK_NULL_HANDLE, &t.current);
        if (r == VK_SUCCESS) return true;
        if (r == VK_SUBOPTIMAL_KHR) {
            t.stale = true;    // good for this frame
            return true;
        }
        check(r, &t);
        if ((r != VK_ERROR_OUT_OF_DATE_KHR && !t.no_surface) || !make_chain(window, t)) return false;
    }
    return false;
}

void Vulkan::forget_window(WindowId window) {
#if !defined(_WIN32)
    if (on_wayland()) pace_.forget(system_.native(window).window);
#endif
    auto it = targets_.find(window);
    if (it == targets_.end()) return;
    vk.DeviceWaitIdle(device_);
    destroy_chain(it->second);
    vk.DestroySurfaceKHR(instance_, it->second.surface, nullptr);
    targets_.erase(it);
}

// ---- a frame ----

void Vulkan::barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags after,
                     VkPipelineStageFlags before, VkAccessFlags wrote, VkAccessFlags uses) {
    auto b = make<VkImageMemoryBarrier>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER);
    b.srcAccessMask = wrote;
    b.dstAccessMask = uses;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = whole;
    vk.CmdPipelineBarrier(now_->commands, after, before, 0, 0, nullptr, 0, nullptr, 1, &b);
}

void Vulkan::apply(const Vector<TextureRequest> &requests) {
    // Room for all the pixels first: they lie in one buffer, which must not move.
    auto bytes_of = [](const TextureRequest &r) {
        return (VkDeviceSize{r.width} * r.height * pixel_bytes(r.format) + 3) & ~VkDeviceSize{3};
    };
    VkDeviceSize need = 4;
    for (const TextureRequest &r : requests)
        if (r.kind != TextureRequest::Kind::destroy) need += bytes_of(r);
    if (need == 4 && white_ready_ && requests.empty()) return;
    if (!room(now_->pixels, need, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) return;
    VkDeviceSize at = 0;
    auto copy = [&](const TextureRequest &r, VkImage image, bool fresh) {
        std::size_t row = std::size_t{r.width} * pixel_bytes(r.format);
        for (std::uint32_t y = 0; y < r.height; ++y) {
            std::byte *to = now_->pixels.data + at + y * row;
            // (Without pixels a new texture is clear.)
            if (r.pixels) std::memcpy(to, r.pixels + std::size_t{y} * r.row_bytes, row);
            else std::memset(to, 0, row);
        }
        barrier(image, fresh ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                fresh ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
        VkBufferImageCopy region{};
        region.bufferOffset = at;
        region.imageSubresource = layer;
        region.imageOffset = {static_cast<std::int32_t>(r.x), static_cast<std::int32_t>(r.y), 0};
        region.imageExtent = {r.width, r.height, 1};
        vk.CmdCopyBufferToImage(now_->commands, now_->pixels.buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        barrier(image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_ACCESS_SHADER_READ_BIT);
        at += bytes_of(r);
    };
    if (!white_ready_) {
        const std::uint8_t white[4] = {255, 255, 255, 255};
        TextureRequest r;
        r.width = r.height = 1;
        r.pixels = white;
        r.row_bytes = 4;
        copy(r, white_.image, true);
        white_ready_ = true;
    }
    for (const TextureRequest &r : requests) {
        if (r.id.owner != TextureId::Owner::finlet) continue;
        auto it = textures_.find(r.id.value);
        if (r.kind == TextureRequest::Kind::update) {
            if (it != textures_.end() && r.pixels && it->second.format == r.format &&
                fits(r, it->second.width, it->second.height))
                copy(r, it->second.image.image, false);
            continue;
        }
        if (it != textures_.end()) {
            now_->old_images.push_back(it->second.image);    // a frame before may still draw it
            textures_.erase(it);
        }
        if (r.kind == TextureRequest::Kind::destroy) continue;
        Texture t{{}, r.format, r.filter, r.width, r.height};
        bool one = r.format == TextureFormat::a8;
        if (!make_image(r.width, r.height, one ? VK_FORMAT_R8_UNORM : color_format, VK_SAMPLE_COUNT_1_BIT,
                        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, one, t.image))
            continue;
        TextureRequest all = r;
        all.x = all.y = 0;
        copy(all, t.image.image, true);
        textures_.emplace(r.id.value, t);
    }
}

VkDescriptorSet Vulkan::set_for(VkImageView view, bool nearest) {
    auto key = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(view));
    if (auto it = now_->set_of.find(key); it != now_->set_of.end()) return it->second;
    if (now_->sets == now_->set_pools.size() * sets_in_pool) {
        VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sets_in_pool};
        auto info = make<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
        info.maxSets = sets_in_pool;
        info.poolSizeCount = 1;
        info.pPoolSizes = &size;
        VkDescriptorPool p = VK_NULL_HANDLE;
        if (!check(vk.CreateDescriptorPool(device_, &info, nullptr, &p))) return VK_NULL_HANDLE;
        now_->set_pools.push_back(p);
    }
    auto info = make<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
    info.descriptorPool = now_->set_pools[now_->sets / sets_in_pool];
    info.descriptorSetCount = 1;
    info.pSetLayouts = &set_layout_;
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (!check(vk.AllocateDescriptorSets(device_, &info, &set))) return VK_NULL_HANDLE;
    ++now_->sets;
    VkDescriptorImageInfo image{nearest ? nearest_ : linear_, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    auto write = make<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
    write.dstSet = set;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image;
    vk.UpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    now_->set_of.emplace(key, set);
    return set;
}

void Vulkan::draw(const DrawData &d, Target &t, std::uint32_t &index, std::int32_t &vertex) {
    VkCommandBuffer c = now_->commands;
    const float *clear = options.clear_color;
    VkClearValue clears[2]{};
    for (int i = 0; i < 3; ++i) clears[0].color.float32[i] = clear[i] * clear[3];
    clears[0].color.float32[3] = clear[3];
    auto pass = make<VkRenderPassBeginInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO);
    pass.renderPass = pass_;
    pass.framebuffer = t.framebuffer;
    pass.renderArea.extent = {t.width, t.height};
    pass.clearValueCount = 2;
    pass.pClearValues = clears;
    vk.CmdBeginRenderPass(c, &pass, VK_SUBPASS_CONTENTS_INLINE);
    vk.CmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    VkViewport view{0, 0, static_cast<float>(t.width), static_cast<float>(t.height), 0, 1};
    vk.CmdSetViewport(c, 0, 1, &view);
    basic::Vec2 scale = projection(d, t.width, t.height);
    const float constants[2] = {scale.x, scale.y};
    vk.CmdPushConstants(c, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof constants, constants);
    float pixels = d.scale > 0.0f ? d.scale : 1.0f;
    VkDescriptorSet bound = VK_NULL_HANDLE;
    for (const DrawList *list : d.lists) {
        if (!list) continue;
        for (const DrawCmd &cmd : list->commands()) {
            Scissor s = scissor(cmd.clip, pixels, t.width, t.height);
            if (cmd.index_count == 0 || s.empty()) continue;
            VkImageView image = white_.view;
            bool nearest = false;
            if (cmd.texture.owner == TextureId::Owner::program) {
                image = reinterpret_cast<VkImageView>(static_cast<std::uintptr_t>(cmd.texture.value));
            } else if (cmd.texture.owner == TextureId::Owner::finlet) {
                auto it = textures_.find(cmd.texture.value);
                if (it == textures_.end()) continue;
                image = it->second.image.view;
                nearest = it->second.filter == TextureFilter::nearest;
            }
            VkDescriptorSet set = image ? set_for(image, nearest) : VK_NULL_HANDLE;
            if (!set) continue;
            if (set != bound) vk.CmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &set, 0, nullptr);
            bound = set;
            VkRect2D clip{{s.x, s.y}, {static_cast<std::uint32_t>(s.width), static_cast<std::uint32_t>(s.height)}};
            vk.CmdSetScissor(c, 0, 1, &clip);
            vk.CmdDrawIndexed(c, cmd.index_count, 1, index + cmd.index_offset, vertex, 0);
        }
        index += static_cast<std::uint32_t>(list->indices().size());
        vertex += static_cast<std::int32_t>(list->vertices().size());
    }
    vk.CmdEndRenderPass(c);

    VkImage shown = t.images[t.current].image;
    barrier(shown, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkImageBlit blit{};
    blit.srcSubresource = blit.dstSubresource = layer;
    blit.srcOffsets[1] = blit.dstOffsets[1] = {static_cast<std::int32_t>(t.width), static_cast<std::int32_t>(t.height), 1};
    vk.CmdBlitImage(c, t.color.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, shown, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                    &blit, VK_FILTER_NEAREST);
    barrier(shown, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, 0);
}

void Vulkan::render(const Frame &frame) {
    if (lost_) return;
    Flight &f = flights_[frame_];
    now_ = &f;
    if (!check(vk.WaitForFences(device_, 1, &f.done, VK_TRUE, UINT64_MAX))) return;
    for (Buffer &b : f.old_buffers) destroy(b);
    f.old_buffers.clear();
    for (Image &i : f.old_images) destroy(i);
    f.old_images.clear();
    for (VkDescriptorPool p : f.set_pools) vk.ResetDescriptorPool(device_, p, 0);
    f.sets = 0;
    f.set_of.clear();
    vk.ResetCommandPool(device_, f.pool, 0);

    // The windows' images first: that may wait, and may make a window's swapchain again.
    Vector<std::pair<const DrawData *, Target *>> drawn;
    for (auto &[id, t] : targets_) t.in_frame = false;
    for (const DrawData &d : frame.windows) {
        Target *t = target(d.window);
        if (!t || t->in_frame || !acquire(d.window, *t)) continue;
        t->in_frame = true;
        drawn.emplace_back(&d, nullptr);
    }
    if (lost_) return;
    // (The map may have moved them while it grew.)
    for (auto &[d, t] : drawn) t = &targets_.find(d->window)->second;

    auto begin = make<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (!check(vk.BeginCommandBuffer(f.commands, &begin))) return;
    apply(frame.textures);

    VkDeviceSize vertices = 0, indices = 0;
    for (auto &[d, t] : drawn)
        for (const DrawList *list : d->lists)
            if (list) {
                vertices += list->vertices().size_bytes();
                indices += list->indices().size_bytes();
            }
    bool have = room(f.vertices, std::max<VkDeviceSize>(vertices, 1), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) &&
                room(f.indices, std::max<VkDeviceSize>(indices, 1), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    if (have) {
        std::byte *v = f.vertices.data, *i = f.indices.data;
        for (auto &[d, t] : drawn)
            for (const DrawList *list : d->lists) {
                if (!list || list->indices().empty()) continue;
                std::memcpy(v, list->vertices().data(), list->vertices().size_bytes());
                std::memcpy(i, list->indices().data(), list->indices().size_bytes());
                v += list->vertices().size_bytes();
                i += list->indices().size_bytes();
            }
        VkDeviceSize zero = 0;
        vk.CmdBindVertexBuffers(f.commands, 0, 1, &f.vertices.buffer, &zero);
        vk.CmdBindIndexBuffer(f.commands, f.indices.buffer, 0, VK_INDEX_TYPE_UINT32);
    }
    std::uint32_t index = 0;
    std::int32_t vertex = 0;
    const DrawData nothing;
    for (auto &[d, t] : drawn) draw(have ? *d : nothing, *t, index, vertex);
    if (!check(vk.EndCommandBuffer(f.commands))) return;

    Vector<VkSemaphore> wait, signal;
    Vector<VkPipelineStageFlags> stages;
    for (auto &[d, t] : drawn) {
        wait.push_back(t->acquired[frame_]);
        stages.push_back(VK_PIPELINE_STAGE_TRANSFER_BIT);    // only the copy to the window needs its image
        signal.push_back(t->images[t->current].drawn);
    }
    auto submit = make<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
    submit.waitSemaphoreCount = static_cast<std::uint32_t>(wait.size());
    submit.pWaitSemaphores = wait.data();
    submit.pWaitDstStageMask = stages.data();
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &f.commands;
    submit.signalSemaphoreCount = static_cast<std::uint32_t>(signal.size());
    submit.pSignalSemaphores = signal.data();
    vk.ResetFences(device_, 1, &f.done);
    if (!check(vk.QueueSubmit(queue_, 1, &submit, f.done))) {
        lost_ = true;    // the fence would never come
        return;
    }
    frame_ = (frame_ + 1) % frames_ahead;
    for (auto &[d, t] : drawn) {
        t->drawn = true;
#if !defined(_WIN32)
        if (options.vsync && on_wayland() && t == drawn.back().second) pace_.frame(system_.native(d->window).window);
#endif
        auto present = make<VkPresentInfoKHR>(VK_STRUCTURE_TYPE_PRESENT_INFO_KHR);
        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &t->images[t->current].drawn;
        present.swapchainCount = 1;
        present.pSwapchains = &t->chain;
        present.pImageIndices = &t->current;
        VkResult r = vk.QueuePresentKHR(queue_, &present);
        if (r != VK_SUCCESS) t->stale = true;
        check(r, t);
    }
}

bool Vulkan::capture(WindowId window, Vector<std::uint8_t> &pixels, std::uint32_t &width, std::uint32_t &height) {
    auto it = targets_.find(window);
    if (lost_ || it == targets_.end() || !it->second.drawn) return false;
    const Target &t = it->second;
    vk.DeviceWaitIdle(device_);
    Buffer buffer;
    VkDeviceSize bytes = VkDeviceSize{t.width} * t.height * 4;
    if (!make_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, buffer)) return false;
    Flight &f = flights_[frame_];
    vk.ResetCommandPool(device_, f.pool, 0);
    auto begin = make<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vk.BeginCommandBuffer(f.commands, &begin);
    VkBufferImageCopy region{};
    region.imageSubresource = layer;
    region.imageExtent = {t.width, t.height, 1};
    vk.CmdCopyImageToBuffer(f.commands, t.color.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer.buffer, 1, &region);
    auto read = make<VkMemoryBarrier>(VK_STRUCTURE_TYPE_MEMORY_BARRIER);
    read.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    read.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vk.CmdPipelineBarrier(f.commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &read, 0, nullptr, 0,
                          nullptr);
    vk.EndCommandBuffer(f.commands);
    auto submit = make<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &f.commands;
    bool ok = check(vk.QueueSubmit(queue_, 1, &submit, VK_NULL_HANDLE)) && check(vk.DeviceWaitIdle(device_));
    if (ok) {
        width = t.width;
        height = t.height;
        pixels.resize(static_cast<std::size_t>(bytes));
        std::memcpy(pixels.data(), buffer.data, pixels.size());
    }
    destroy(buffer);
    return ok;
}

}  // namespace

std::unique_ptr<WindowRenderer> make_vulkan(WindowSystem &system, const RendererOptions &options) {
    auto r = std::make_unique<Vulkan>(system);
    r->options = options;
    if (!r->start()) return nullptr;
    return r;
}

}  // namespace finlet::render
