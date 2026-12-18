#include "VulkanDevice.h"
#include "CanvasShaders.h"
#include <algorithm>
#include <bit>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace EGE::gpu {
void check(VkResult result,const char* operation) {
    if(result!=VK_SUCCESS) throw std::runtime_error(std::string(operation)+" (VkResult "+std::to_string(result)+")");
}
Device& device() {
    static const auto shared=[] {
        auto d=std::make_unique<Device>();
        d->initialize();
        return d;
    }();
    return *shared;
}
namespace {
bool supports(VkPhysicalDevice physical,VkFormat format,VkFormatFeatureFlags required) {
    VkFormatProperties props{};
    vkGetPhysicalDeviceFormatProperties(physical,format,&props);
    return (props.optimalTilingFeatures&required)==required;
}
#ifdef _WIN32
bool extension(VkPhysicalDevice physical,std::string_view name) {
    uint32_t n=0;
    auto query=[&](VkExtensionProperties* out) {
        return physical?vkEnumerateDeviceExtensionProperties(physical,nullptr,&n,out):
                        vkEnumerateInstanceExtensionProperties(nullptr,&n,out);
    };
    check(query(nullptr),"enumerate extension count");
    std::vector<VkExtensionProperties> list(n);
    check(query(list.data()),"enumerate extensions");
    return std::ranges::any_of(list,[&](const auto& p){return name==p.extensionName;});
}
#endif
struct Shader {
    VkDevice dev;
    VkShaderModule module{};
    Shader(VkDevice d,std::span<const std::uint32_t> code):dev(d) {
        VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize=code.size_bytes();info.pCode=code.data();
        check(vkCreateShaderModule(dev,&info,nullptr,&module),"vkCreateShaderModule");
    }
    ~Shader(){vkDestroyShaderModule(dev,module,nullptr);}
};
void pipelines(Device& d) {
    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.minFilter=sampler.magFilter=VK_FILTER_NEAREST;
    sampler.addressModeU=sampler.addressModeV=sampler.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    check(vkCreateSampler(d.handle,&sampler,nullptr,&d.sampler),"vkCreateSampler");
    VkDescriptorSetLayoutBinding binding{0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,&d.sampler};
    VkDescriptorSetLayoutCreateInfo desc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    desc.bindingCount=1;desc.pBindings=&binding;
    check(vkCreateDescriptorSetLayout(d.handle,&desc,nullptr,&d.textures),"vkCreateDescriptorSetLayout");
    VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(Constants)};
    VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layout.setLayoutCount=1;layout.pSetLayouts=&d.textures;
    layout.pushConstantRangeCount=1;layout.pPushConstantRanges=&range;
    check(vkCreatePipelineLayout(d.handle,&layout,nullptr,&d.layout),"vkCreatePipelineLayout");
    VkPipelineCacheCreateInfo cache{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    check(vkCreatePipelineCache(d.handle,&cache,nullptr,&d.cache),"vkCreatePipelineCache");
    Shader vertex(d.handle,shaders::vert),fragment(d.handle,shaders::frag);
    const VkPipelineShaderStageCreateInfo stages[]={
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_VERTEX_BIT,vertex.module,"main",nullptr},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_FRAGMENT_BIT,fragment.module,"main",nullptr}};
    const VkVertexInputBindingDescription stream{0,sizeof(Vertex),VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attributes[]={
        {0,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(Vertex,x)},
        {1,0,VK_FORMAT_R32G32_SFLOAT,offsetof(Vertex,u)},
        {2,0,VK_FORMAT_R8G8B8A8_UNORM,offsetof(Vertex,color)}};
    VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    input.vertexBindingDescriptionCount=1;input.pVertexBindingDescriptions=&stream;
    input.vertexAttributeDescriptionCount=3;input.pVertexAttributeDescriptions=attributes;
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount=viewport.scissorCount=1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode=VK_POLYGON_MODE_FILL;raster.cullMode=VK_CULL_MODE_NONE;raster.lineWidth=1.f;
    VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    samples.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depth.depthCompareOp=VK_COMPARE_OP_LESS;
    VkPipelineColorBlendAttachmentState blend{};
    blend.blendEnable=VK_TRUE;blend.colorWriteMask=0xf;
    blend.srcColorBlendFactor=blend.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;
    blend.dstColorBlendFactor=blend.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.colorBlendOp=blend.alphaBlendOp=VK_BLEND_OP_ADD;
    VkPipelineColorBlendStateCreateInfo colors{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    colors.attachmentCount=1;colors.pAttachments=&blend;
    const VkDynamicState dynamicStates[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount=2;dynamic.pDynamicStates=dynamicStates;
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount=1;rendering.pColorAttachmentFormats=&ColorFormat;rendering.depthAttachmentFormat=DepthFormat;
    VkGraphicsPipelineCreateInfo pipeline{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pipeline.pNext=&rendering;pipeline.layout=d.layout;pipeline.stageCount=2;pipeline.pStages=stages;
    pipeline.pVertexInputState=&input;pipeline.pInputAssemblyState=&assembly;pipeline.pViewportState=&viewport;
    pipeline.pRasterizationState=&raster;pipeline.pMultisampleState=&samples;pipeline.pDepthStencilState=&depth;
    pipeline.pColorBlendState=&colors;pipeline.pDynamicState=&dynamic;
    check(vkCreateGraphicsPipelines(d.handle,d.cache,1,&pipeline,nullptr,&d.overlay),"create overlay pipeline");
    blend.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;
    check(vkCreateGraphicsPipelines(d.handle,d.cache,1,&pipeline,nullptr,&d.overlayAdditive),"create additive overlay pipeline");
    blend.srcColorBlendFactor=VK_BLEND_FACTOR_DST_COLOR;
    blend.dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;
    blend.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    check(vkCreateGraphicsPipelines(d.handle,d.cache,1,&pipeline,nullptr,&d.overlayMultiply),"create multiply overlay pipeline");
    blend.srcColorBlendFactor=VK_BLEND_FACTOR_ONE;
    depth.depthTestEnable=VK_TRUE;
    for(uint32_t mode=0;mode<4;++mode) {
        depth.depthWriteEnable=(mode==0 || mode==2);
        depth.depthCompareOp=mode<2?VK_COMPARE_OP_LESS:VK_COMPARE_OP_ALWAYS;
        blend.dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        check(vkCreateGraphicsPipelines(d.handle,d.cache,1,&pipeline,nullptr,&d.mesh[mode]),"create mesh depth-state pipeline");
        blend.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;
        check(vkCreateGraphicsPipelines(d.handle,d.cache,1,&pipeline,nullptr,&d.meshAdditive[mode]),"create additive mesh depth-state pipeline");
        blend.srcColorBlendFactor=VK_BLEND_FACTOR_DST_COLOR;
        blend.dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;
        blend.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        check(vkCreateGraphicsPipelines(d.handle,d.cache,1,&pipeline,nullptr,&d.meshMultiply[mode]),"create multiply mesh depth-state pipeline");
        blend.srcColorBlendFactor=VK_BLEND_FACTOR_ONE;
    }
}
}
void Device::initialize() {
    check(volkInitialize(),"Vulkan loader not available");
    const uint32_t loader=volkGetInstanceVersion();
    if(loader<VK_API_VERSION_1_3) throw std::runtime_error("Vulkan 1.3+ loader required");
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName=app.pEngineName="EasyGameEngine";
    app.apiVersion=std::min(loader,uint32_t(VK_API_VERSION_1_4));
    VkInstanceCreateInfo create{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};create.pApplicationInfo=&app;
#ifdef _WIN32
    const char* extensions[]={VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
    if(extension(nullptr,extensions[0]) && extension(nullptr,extensions[1])) {
        create.enabledExtensionCount=2;create.ppEnabledExtensionNames=extensions;
    }
#endif
    check(vkCreateInstance(&create,nullptr,&instance),"vkCreateInstance");
    volkLoadInstanceOnly(instance);
    uint32_t count=0;
    check(vkEnumeratePhysicalDevices(instance,&count,nullptr),"enumerate Vulkan adapters");
    std::vector<VkPhysicalDevice> adapters(count);
    check(vkEnumeratePhysicalDevices(instance,&count,adapters.data()),"enumerate Vulkan devices");
    int best=-1;
    for(auto adapter:adapters) {
        VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(adapter,&props);
        if(props.apiVersion<VK_API_VERSION_1_3) continue;
        VkPhysicalDeviceVulkan13Features features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceFeatures2 query{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};query.pNext=&features;
        vkGetPhysicalDeviceFeatures2(adapter,&query);
        if(!features.dynamicRendering || !features.synchronization2) continue;
        if(!supports(adapter,ColorFormat,VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT|VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT|
                     VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|VK_FORMAT_FEATURE_BLIT_SRC_BIT|VK_FORMAT_FEATURE_TRANSFER_DST_BIT|
                     VK_FORMAT_FEATURE_TRANSFER_SRC_BIT) || !supports(adapter,DepthFormat,VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) continue;
        uint32_t n=0;vkGetPhysicalDeviceQueueFamilyProperties(adapter,&n,nullptr);
        std::vector<VkQueueFamilyProperties> families(n);vkGetPhysicalDeviceQueueFamilyProperties(adapter,&n,families.data());
        for(uint32_t i=0;i<n;++i) {
            if(!families[i].queueCount || !(families[i].queueFlags&VK_QUEUE_GRAPHICS_BIT)) continue;
            bool canPresent=false;
#ifdef _WIN32
            canPresent=create.enabledExtensionCount && vkGetPhysicalDeviceWin32PresentationSupportKHR(adapter,i) &&
                       extension(adapter,VK_KHR_SWAPCHAIN_EXTENSION_NAME);
#endif
            const int score=(canPresent?100:0)+(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU?10:
                                              props.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU?5:0);
            if(score<=best) continue;
            best=score;physical=adapter;family=i;name=props.deviceName;presentation=canPresent;
            api=std::min(loader,props.apiVersion);
            maxDimension=std::min({props.limits.maxImageDimension2D,props.limits.maxFramebufferWidth,props.limits.maxFramebufferHeight});
        }
    }
    if(!physical) throw std::runtime_error("No Vulkan 1.3+ graphics device with dynamic rendering, synchronization2, BGRA8 and D32");
    vkGetPhysicalDeviceMemoryProperties(physical,&memory);
    const float priority=1;
    VkDeviceQueueCreateInfo queues{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queues.queueFamilyIndex=family;queues.queueCount=1;queues.pQueuePriorities=&priority;
    VkPhysicalDeviceVulkan13Features enabled{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    enabled.dynamicRendering=enabled.synchronization2=VK_TRUE;
    const char* swapchain=VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};info.pNext=&enabled;
    info.queueCreateInfoCount=1;info.pQueueCreateInfos=&queues;
    if(presentation) {info.enabledExtensionCount=1;info.ppEnabledExtensionNames=&swapchain;}
    check(vkCreateDevice(physical,&info,nullptr,&handle),"vkCreateDevice");
    volkLoadDevice(handle);
    vkGetDeviceQueue(handle,family,0,&queue);
    pipelines(*this);
}
Device::~Device() {
    if(handle) {
        vkDeviceWaitIdle(handle);
        for(auto pipeline:meshMultiply) vkDestroyPipeline(handle,pipeline,nullptr);
        for(auto pipeline:meshAdditive) vkDestroyPipeline(handle,pipeline,nullptr);
        for(auto pipeline:mesh) vkDestroyPipeline(handle,pipeline,nullptr);
        vkDestroyPipeline(handle,overlayMultiply,nullptr);vkDestroyPipeline(handle,overlayAdditive,nullptr);
        vkDestroyPipeline(handle,overlay,nullptr);
        vkDestroyPipelineCache(handle,cache,nullptr);vkDestroyPipelineLayout(handle,layout,nullptr);
        vkDestroyDescriptorSetLayout(handle,textures,nullptr);vkDestroySampler(handle,sampler,nullptr);
        vkDestroyDevice(handle,nullptr);
    }
    if(instance) vkDestroyInstance(instance,nullptr);
    volkFinalize();
}
void Device::idle() {
    std::scoped_lock lock(queueLock);
    check(vkQueueWaitIdle(queue),"vkQueueWaitIdle");
}
uint32_t Device::memoryType(uint32_t bits,VkMemoryPropertyFlags flags) const {
    for(uint32_t n=0;n<memory.memoryTypeCount;++n)
        if((bits&(1u<<n)) && (memory.memoryTypes[n].propertyFlags&flags)==flags) return n;
    throw std::runtime_error("Vulkan memory type not available");
}
Image::Image(VkExtent2D extent,VkFormat format,VkImageUsageFlags usage):size(extent) {
    auto& d=device();
    if(!size.width || !size.height || std::max(size.width,size.height)>d.maxDimension) throw std::invalid_argument("Vulkan image extent");
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType=VK_IMAGE_TYPE_2D;info.format=format;info.extent={size.width,size.height,1};
    info.mipLevels=1;info.arrayLayers=1;info.samples=VK_SAMPLE_COUNT_1_BIT;info.usage=usage;
    check(vkCreateImage(d.handle,&info,nullptr,&handle),"vkCreateImage");
    try {
        VkMemoryRequirements req;vkGetImageMemoryRequirements(d.handle,handle,&req);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize=req.size;alloc.memoryTypeIndex=d.memoryType(req.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(d.handle,&alloc,nullptr,&memory),"allocate Vulkan image");
        check(vkBindImageMemory(d.handle,handle,memory,0),"vkBindImageMemory");
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image=handle;vi.viewType=VK_IMAGE_VIEW_TYPE_2D;vi.format=format;
        vi.subresourceRange={VkImageAspectFlags(format==DepthFormat?VK_IMAGE_ASPECT_DEPTH_BIT:VK_IMAGE_ASPECT_COLOR_BIT),0,1,0,1};
        check(vkCreateImageView(d.handle,&vi,nullptr,&view),"vkCreateImageView");
    } catch(...) {release();throw;}
}
void Image::release() noexcept {
    auto dev=device().handle;
    vkDestroyImageView(dev,view,nullptr);vkDestroyImage(dev,handle,nullptr);vkFreeMemory(dev,memory,nullptr);
}
Image::~Image(){release();}
void Buffer::release() noexcept {
    if(!handle) return;
    auto dev=device().handle;
    if(mapped) vkUnmapMemory(dev,memory);
    vkDestroyBuffer(dev,handle,nullptr);vkFreeMemory(dev,memory,nullptr);
    handle={};memory={};mapped=nullptr;capacity=0;
}
Buffer::~Buffer(){release();}
void Buffer::reserve(VkDeviceSize size,VkBufferUsageFlags usage) {
    if(size<=capacity) return;
    release();
    auto& d=device();
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size=std::bit_ceil(std::max<VkDeviceSize>(size,4096));info.usage=usage;
    check(vkCreateBuffer(d.handle,&info,nullptr,&handle),"vkCreateBuffer");
    try {
        VkMemoryRequirements req;vkGetBufferMemoryRequirements(d.handle,handle,&req);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize=req.size;
        alloc.memoryTypeIndex=d.memoryType(req.memoryTypeBits,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        check(vkAllocateMemory(d.handle,&alloc,nullptr,&memory),"allocate mapped buffer");
        check(vkBindBufferMemory(d.handle,handle,memory,0),"vkBindBufferMemory");
        void* ptr=nullptr;
        check(vkMapMemory(d.handle,memory,0,info.size,0,&ptr),"vkMapMemory");
        mapped=static_cast<std::byte*>(ptr);capacity=info.size;
    } catch(...) {release();throw;}
}
Commands::Commands() {
    auto& d=device();
    VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};ci.queueFamilyIndex=d.family;
    check(vkCreateCommandPool(d.handle,&ci,nullptr,&pool),"vkCreateCommandPool");
    try {
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool=pool;alloc.commandBufferCount=1;alloc.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        check(vkAllocateCommandBuffers(d.handle,&alloc,&cmd),"vkAllocateCommandBuffers");
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        check(vkCreateFence(d.handle,&fi,nullptr,&fence),"vkCreateFence");
    } catch(...) {vkDestroyCommandPool(d.handle,pool,nullptr);throw;}
}
Commands::~Commands() {
    auto dev=device().handle;
    if(submitted) vkWaitForFences(dev,1,&fence,VK_TRUE,UINT64_MAX);
    vkDestroyFence(dev,fence,nullptr);vkDestroyCommandPool(dev,pool,nullptr);
}
void Commands::wait() {
    if(!submitted) return;
    check(vkWaitForFences(device().handle,1,&fence,VK_TRUE,UINT64_MAX),"vkWaitForFences");
    submitted=false;
}
VkCommandBuffer Commands::begin() {
    wait();
    check(vkResetCommandPool(device().handle,pool,0),"vkResetCommandPool");
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};bi.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(cmd,&bi),"vkBeginCommandBuffer");
    return cmd;
}
void Commands::submit(VkSemaphore available,VkSemaphore complete) {
    auto& d=device();
    check(vkEndCommandBuffer(cmd),"vkEndCommandBuffer");
    VkCommandBufferSubmitInfo buffer{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};buffer.commandBuffer=cmd;
    VkSemaphoreSubmitInfo acquire{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO},signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    acquire.semaphore=available;acquire.stageMask=VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    signal.semaphore=complete;signal.stageMask=VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkSubmitInfo2 info{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    info.commandBufferInfoCount=1;info.pCommandBufferInfos=&buffer;
    if(available) {info.waitSemaphoreInfoCount=1;info.pWaitSemaphoreInfos=&acquire;}
    if(complete) {info.signalSemaphoreInfoCount=1;info.pSignalSemaphoreInfos=&signal;}
    check(vkResetFences(d.handle,1,&fence),"vkResetFences");
    std::scoped_lock lock(d.queueLock);
    check(vkQueueSubmit2(d.queue,1,&info,fence),"vkQueueSubmit2");
    submitted=true;
}
void barrier(VkCommandBuffer cmd,VkImage image,VkImageLayout from,VkImageLayout to,
             VkPipelineStageFlags2 source,VkAccessFlags2 before,VkPipelineStageFlags2 dest,VkAccessFlags2 after,VkImageAspectFlags aspect) {
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask=source;b.srcAccessMask=before;b.dstStageMask=dest;b.dstAccessMask=after;
    b.oldLayout=from;b.newLayout=to;b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    b.image=image;b.subresourceRange={aspect,0,1,0,1};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};dep.imageMemoryBarrierCount=1;dep.pImageMemoryBarriers=&b;
    vkCmdPipelineBarrier2(cmd,&dep);
}
}
