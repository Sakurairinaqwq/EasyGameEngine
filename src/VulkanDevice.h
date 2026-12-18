#pragma once
#include <volk.h>
#include <array>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>

namespace EGE::gpu {
inline constexpr VkFormat ColorFormat=VK_FORMAT_B8G8R8A8_UNORM;
inline constexpr VkFormat DepthFormat=VK_FORMAT_D32_SFLOAT;
struct Vertex {float x,y,z,u,v;std::uint32_t color;};
struct Constants {float transform[4][4];float tint[4];};
static_assert(sizeof(Vertex)==24 && sizeof(Constants)==80);
void check(VkResult,const char* operation);

// One logical device and one externally synchronized graphics queue for all canvases.
struct Device {
    VkInstance instance{};
    VkPhysicalDevice physical{};
    VkDevice handle{};
    VkQueue queue{};
    std::uint32_t family{},api{};
    std::string name;
    bool presentation=false;
    VkPhysicalDeviceMemoryProperties memory{};
    std::uint32_t maxDimension{};
    VkSampler sampler{};
    VkDescriptorSetLayout textures{};
    VkPipelineLayout layout{};
    VkPipelineCache cache{};
    VkPipeline overlay{},overlayAdditive{},overlayMultiply{};
    std::array<VkPipeline,4> mesh{},meshAdditive{},meshMultiply{};
    std::mutex queueLock;
    void initialize();
    ~Device();
    std::uint32_t memoryType(std::uint32_t bits,VkMemoryPropertyFlags flags) const;
    void idle();
};
Device& device();

struct Image final {
    VkImage handle{};
    VkImageView view{};
    VkDeviceMemory memory{};
    VkExtent2D size{};
    Image(VkExtent2D,VkFormat,VkImageUsageFlags);
    ~Image();
    Image(const Image&)=delete;
    Image& operator=(const Image&)=delete;
private:
    void release() noexcept;
};
struct Buffer final {
    VkBuffer handle{};
    VkDeviceMemory memory{};
    VkDeviceSize capacity{};
    std::byte* mapped{};
    Buffer()=default;
    ~Buffer();
    Buffer(const Buffer&)=delete;
    Buffer& operator=(const Buffer&)=delete;
    void reserve(VkDeviceSize size,VkBufferUsageFlags);
private:
    void release() noexcept;
};
struct Commands final {
    VkCommandPool pool{};
    VkCommandBuffer cmd{};
    VkFence fence{};
    bool submitted=false;
    Commands();
    ~Commands();
    Commands(const Commands&)=delete;
    Commands& operator=(const Commands&)=delete;
    void wait();
    VkCommandBuffer begin();
    void submit(VkSemaphore available={},VkSemaphore complete={});
};
void barrier(VkCommandBuffer,VkImage,VkImageLayout from,VkImageLayout to,
             VkPipelineStageFlags2 source,VkAccessFlags2 before,VkPipelineStageFlags2 dest,VkAccessFlags2 after,
             VkImageAspectFlags aspect=VK_IMAGE_ASPECT_COLOR_BIT);
}
