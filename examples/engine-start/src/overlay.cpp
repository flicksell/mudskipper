#include "overlay.hpp"

#include <stdexcept>

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

Overlay::Overlay(Window& window, const Gpu* gpu) {
  ImGui::CreateContext();
  ImGui::GetIO().IniFilename = nullptr;
  ImGui_ImplSDL3_InitForVulkan(window.handle());
  if (gpu == nullptr) {
    ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasTextures;  // no renderer asks for the font
    return;
  }
  const VkFormat format = VK_FORMAT_B8G8R8A8_UNORM;
  ImGui_ImplVulkan_InitInfo info{};
  info.ApiVersion = VK_API_VERSION_1_3;
  info.Instance = gpu->instance.instance;
  info.PhysicalDevice = gpu->device.physical_device.physical_device;
  info.Device = gpu->device.device;
  info.QueueFamily = gpu->queue_family;
  info.Queue = gpu->queue;
  info.DescriptorPoolSize = 64;
  info.MinImageCount = 2;
  info.ImageCount = 2;
  info.UseDynamicRendering = true;
  info.PipelineInfoMain.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
  info.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
  info.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &format;
  on_gpu_ = ImGui_ImplVulkan_Init(&info);
  if (!on_gpu_) throw std::runtime_error("Dear ImGui's Vulkan backend does not start");
}

Overlay::~Overlay() {
  if (on_gpu_) ImGui_ImplVulkan_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
}

int Overlay::frame(int entities) {
  if (on_gpu_) ImGui_ImplVulkan_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
  ImGui::Begin("World");
  ImGui::Text("%d entities", entities);
  ImGui::End();
  ImGui::Render();
  return ImGui::GetDrawData()->TotalVtxCount;
}
