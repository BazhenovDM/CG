#pragma once

#include <cstdint>

#include <vulkan/vulkan_core.h>

#include <vk_mem_alloc.h>

struct GLFWwindow;

namespace graphics::internal {

// Основные Vulkan-объекты, общие для всей графической части приложения.
struct Context {
	VkPhysicalDevice physical_device;
	VkDevice device;

	VmaAllocator allocator;

	VkQueue graphics_queue;
	uint32_t graphics_queue_index;

	VkFormat swapchain_format;
	VkExtent2D swapchain_extent;

	VkRenderPass render_pass;
};

// Ресурсы конкретного кадра, выбранного из swapchain.
struct FrameData {
	VkFramebuffer framebuffer;
	VkCommandBuffer command_buffer;
};

extern Context context;

// Создаёт Vulkan и подключает его к окну GLFW.
bool initialize(GLFWwindow* const window);
// Уничтожает ресурсы графической части.
void shutdown();

// Запоминает новый размер окна; swapchain пересоздаётся в безопасный момент.
void resize(uint32_t width, uint32_t height);

// Ждёт GPU и получает framebuffer и command buffer для кадра.
FrameData prepare();
// Отправляет команды GPU и показывает готовое изображение.
bool submitAndPresent();

} // namespace graphics::internal
