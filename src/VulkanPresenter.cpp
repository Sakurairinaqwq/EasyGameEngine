#include <EGE/Vulkan.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "VulkanDevice.h"
#include <algorithm>
#include <stdexcept>
#include <vector>

namespace EGE {
#ifdef _WIN32
using gpu::check;
struct VulkanPresenter::State {
    HWND window;
    gpu::Device& device=gpu::device();
    VkSurfaceKHR surface{};
    VkSwapchainKHR swapchain{};
    VkExtent2D extent{};
    VkSemaphore available{};
    // The presentation engine may still be using this semaphore after the submit fence signals.
    std::vector<VkSemaphore> ready;
    std::vector<VkImage> images;
    std::shared_ptr<gpu::Image> source;
    gpu::Commands transfer;
    bool dirty=true;
    uint64_t frames=0,generation=0;

    explicit State(HWND hwnd):window(hwnd) {
        if(!device.presentation) throw std::runtime_error("Vulkan Win32 presentation unavailable");
        VkWin32SurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
        info.hinstance=reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(hwnd,GWLP_HINSTANCE));info.hwnd=hwnd;
        check(vkCreateWin32SurfaceKHR(device.instance,&info,nullptr,&surface),"vkCreateWin32SurfaceKHR");
        try {
            VkBool32 supported=VK_FALSE;
            check(vkGetPhysicalDeviceSurfaceSupportKHR(device.physical,device.family,surface,&supported),"surface support");
            if(!supported) throw std::runtime_error("Selected Vulkan queue cannot present to this window");
            VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            check(vkCreateSemaphore(device.handle,&sem,nullptr,&available),"create acquire semaphore");
        } catch(...) {vkDestroySurfaceKHR(device.instance,surface,nullptr);throw;}
    }
    ~State() {
        std::scoped_lock lock(device.queueLock);
        vkQueueWaitIdle(device.queue);
        releaseSwapchain();
        vkDestroySemaphore(device.handle,available,nullptr);
        vkDestroySurfaceKHR(device.instance,surface,nullptr);
    }
    void releaseSwapchain() noexcept {
        for(auto sem:ready) vkDestroySemaphore(device.handle,sem,nullptr);
        ready.clear();images.clear();
        vkDestroySwapchainKHR(device.handle,swapchain,nullptr);swapchain={};
    }
    VkSurfaceFormatKHR format() const {
        uint32_t count=0;
        check(vkGetPhysicalDeviceSurfaceFormatsKHR(device.physical,surface,&count,nullptr),"surface format count");
        std::vector<VkSurfaceFormatKHR> formats(count);
        check(vkGetPhysicalDeviceSurfaceFormatsKHR(device.physical,surface,&count,formats.data()),"surface formats");
        for(auto preferred:{gpu::ColorFormat,VK_FORMAT_R8G8B8A8_UNORM}) for(auto f:formats) {
            if(f.format==VK_FORMAT_UNDEFINED) f.format=preferred;
            if(f.format!=preferred || f.colorSpace!=VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) continue;
            VkFormatProperties props{};vkGetPhysicalDeviceFormatProperties(device.physical,f.format,&props);
            if(props.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_DST_BIT) return f;
        }
        throw std::runtime_error("Vulkan surface needs a BGRA8 or RGBA8 UNORM blit target");
    }
    bool rebuild(VkExtent2D size) {
        dirty=true;
        VkSurfaceCapabilitiesKHR caps{};
        check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device.physical,surface,&caps),"surface capabilities");
        if(!(caps.supportedUsageFlags&VK_IMAGE_USAGE_TRANSFER_DST_BIT)) throw std::runtime_error("Vulkan surface lacks transfer destination usage");
        if(caps.currentExtent.width!=UINT32_MAX) size=caps.currentExtent;
        else {
            size.width=std::clamp(size.width,caps.minImageExtent.width,caps.maxImageExtent.width);
            size.height=std::clamp(size.height,caps.minImageExtent.height,caps.maxImageExtent.height);
        }
        if(!size.width || !size.height) return false;
        const auto target=format();
        VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        ci.surface=surface;ci.minImageCount=caps.minImageCount+1;
        if(caps.maxImageCount) ci.minImageCount=std::min(ci.minImageCount,caps.maxImageCount);
        ci.imageFormat=target.format;ci.imageColorSpace=target.colorSpace;ci.imageExtent=size;ci.imageArrayLayers=1;
        ci.imageUsage=VK_IMAGE_USAGE_TRANSFER_DST_BIT;ci.preTransform=caps.currentTransform;
        for(auto mode:{VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                       VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR})
            if(caps.supportedCompositeAlpha&mode) {ci.compositeAlpha=mode;break;}
        if(!ci.compositeAlpha) throw std::runtime_error("Vulkan surface has no composite alpha mode");
        ci.presentMode=VK_PRESENT_MODE_FIFO_KHR;ci.clipped=VK_TRUE;ci.oldSwapchain=swapchain;
        if(swapchain) device.idle();
        VkSwapchainKHR next{};
        auto result=vkCreateSwapchainKHR(device.handle,&ci,nullptr,&next);
        releaseSwapchain();
        if(result==VK_ERROR_OUT_OF_DATE_KHR) return false;
        check(result,"vkCreateSwapchainKHR");swapchain=next;
        uint32_t n=0;
        check(vkGetSwapchainImagesKHR(device.handle,swapchain,&n,nullptr),"swapchain image count");
        if(!n) throw std::runtime_error("Vulkan swapchain has no images");
        images.resize(n);
        check(vkGetSwapchainImagesKHR(device.handle,swapchain,&n,images.data()),"swapchain images");
        ready.resize(n);
        VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        for(auto& signal:ready) check(vkCreateSemaphore(device.handle,&sem,nullptr,&signal),"create present semaphore");
        extent=size;++generation;dirty=false;return true;
    }
    void present(const GraphicCanvas& canvas) {
        RECT client{};
        if(!GetClientRect(window,&client)) throw std::runtime_error("Vulkan window no longer exists");
        if(IsIconic(window) || client.right<=0 || client.bottom<=0) return;
        const VkExtent2D size{uint32_t(client.right),uint32_t(client.bottom)};
        transfer.wait();
        if((dirty || size.width!=extent.width || size.height!=extent.height) && !rebuild(size)) return;
        // Retain the source until the transfer completes, even if the canvas is destroyed immediately.
        source=canvas.RenderTarget();
        uint32_t index=0;
        const auto acquired=vkAcquireNextImageKHR(device.handle,swapchain,UINT64_MAX,available,VK_NULL_HANDLE,&index);
        if(acquired==VK_ERROR_OUT_OF_DATE_KHR) {dirty=true;return;}
        if(acquired!=VK_SUBOPTIMAL_KHR) check(acquired,"vkAcquireNextImageKHR");
        auto cmd=transfer.begin();
        gpu::barrier(cmd,images.at(index),VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,0,VK_PIPELINE_STAGE_2_BLIT_BIT,VK_ACCESS_2_TRANSFER_WRITE_BIT);
        VkImageBlit2 region{VK_STRUCTURE_TYPE_IMAGE_BLIT_2};
        region.srcSubresource=region.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        region.srcOffsets[1]={int(source->size.width),int(source->size.height),1};
        region.dstOffsets[1]={int(extent.width),int(extent.height),1};
        VkBlitImageInfo2 copy{VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2};
        copy.srcImage=source->handle;copy.srcImageLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        copy.dstImage=images[index];copy.dstImageLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        copy.regionCount=1;copy.pRegions=&region;copy.filter=VK_FILTER_NEAREST;
        vkCmdBlitImage2(cmd,&copy);
        gpu::barrier(cmd,images[index],VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                     VK_PIPELINE_STAGE_2_BLIT_BIT,VK_ACCESS_2_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_2_NONE,0);
        transfer.submit(available,ready[index]);
        VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        info.waitSemaphoreCount=1;info.pWaitSemaphores=&ready[index];
        info.swapchainCount=1;info.pSwapchains=&swapchain;info.pImageIndices=&index;
        std::scoped_lock lock(device.queueLock);
        const auto result=vkQueuePresentKHR(device.queue,&info);
        if(result==VK_ERROR_OUT_OF_DATE_KHR) {dirty=true;return;}
        if(result!=VK_SUBOPTIMAL_KHR) check(result,"vkQueuePresentKHR");
        dirty=acquired==VK_SUBOPTIMAL_KHR || result==VK_SUBOPTIMAL_KHR;
        ++frames;
    }
};
VulkanPresenter::VulkanPresenter(void* window,int width,int height) {
    if(!window || width<=0 || height<=0) throw std::invalid_argument("invalid Vulkan window");
    state_=std::make_unique<State>(static_cast<HWND>(window));
}
void VulkanPresenter::Present(const GraphicCanvas& canvas) {
    if(!state_) throw std::logic_error("empty Vulkan presenter");
    state_->present(canvas);
}
void VulkanPresenter::Resize(int width,int height) {
    if(!state_) throw std::logic_error("empty Vulkan presenter");
    if(width!=int(state_->extent.width) || height!=int(state_->extent.height)) state_->dirty=true;
}
#else
struct VulkanPresenter::State {uint64_t frames=0,generation=0;};
VulkanPresenter::VulkanPresenter(void*,int,int){throw std::runtime_error("Native Vulkan presentation requires Win32");}
void VulkanPresenter::Present(const GraphicCanvas&){throw std::runtime_error("Win32 required");}
void VulkanPresenter::Resize(int,int){throw std::runtime_error("Win32 required");}
#endif
VulkanPresenter::~VulkanPresenter()=default;
VulkanPresenter::VulkanPresenter(VulkanPresenter&&) noexcept=default;
VulkanPresenter& VulkanPresenter::operator=(VulkanPresenter&&) noexcept=default;
uint64_t VulkanPresenter::FramesPresented() const {return state_?state_->frames:0;}
uint64_t VulkanPresenter::SwapchainGeneration() const {return state_?state_->generation:0;}
}
