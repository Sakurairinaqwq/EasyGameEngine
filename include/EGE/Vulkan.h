#pragma once
#include <EGE/Graphic.h>
#include <memory>
#include <string_view>

namespace EGE {
// Win32 surface and swapchain. Present submits a GPU blit from the canvas render target.
// The native window must outlive the presenter.
class VulkanPresenter final {
public:
    VulkanPresenter(void* nativeWindow,int width,int height);
    ~VulkanPresenter();
    VulkanPresenter(const VulkanPresenter&)=delete;
    VulkanPresenter& operator=(const VulkanPresenter&)=delete;
    VulkanPresenter(VulkanPresenter&&) noexcept;
    VulkanPresenter& operator=(VulkanPresenter&&) noexcept;
    void Present(const GraphicCanvas& canvas);
    void Resize(int width,int height);
    [[nodiscard]] std::uint64_t FramesPresented() const;
    [[nodiscard]] std::uint64_t SwapchainGeneration() const;
    std::string_view BackendName() const { return "Vulkan"; }
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
