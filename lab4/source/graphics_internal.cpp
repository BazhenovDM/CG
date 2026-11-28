#include "graphics.hpp"

#include <iostream>
#include <vector>

#include <vulkan/vulkan.h>

#include <GLFW/glfw3.h>

#include <VkBootstrap.h>

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4100 4189 4324)
#endif // _MSC_VER
#define VMA_IMPLEMENTATION
#include <vk_mem_alloc.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif // _MSC_VER

#include <backends/imgui_impl_vulkan.h>

namespace graphics::internal {

namespace {

VkInstance vk_instance;
VkDebugUtilsMessengerEXT vk_debug_messenger;
uint32_t vk_api_version;
VkSurfaceKHR vk_surface;

VkSwapchainKHR vk_swapchain;
std::vector<VkImageView> vk_swapchain_image_views;
uint32_t vk_swapchain_current_image;

uint32_t vk_swapchain_resize_width;
uint32_t vk_swapchain_resize_height;
bool vk_swapchain_resize_require;

VkFormat vk_depth_buffer_format = VK_FORMAT_UNDEFINED;
VkImage vk_image_depth_buffer;
VmaAllocation vma_allocation_depth_buffer;
VkImageView vk_image_view_depth_buffer;

std::vector<VkFramebuffer> vk_framebuffers;

VkSemaphore vk_semaphore_image_available;
std::vector<VkSemaphore> vk_semaphores_image_finished;
VkFence vk_fence_frame_in_flight;

VkCommandPool vk_command_pool;
VkCommandBuffer vk_command_buffer;

VkDescriptorPool vk_imgui_descriptor_pool;

// Выбирает поддерживаемый GPU формат для проверки глубины.
VkFormat selectDepthFormat(VkPhysicalDevice physical_device) {
	// Prefer the original format and preserve stencil support in the fallback.
	const VkFormat candidates[] = {
		VK_FORMAT_D24_UNORM_S8_UINT,
		VK_FORMAT_D32_SFLOAT_S8_UINT,
	};

	for (VkFormat format : candidates) {
		VkFormatProperties properties{};
		vkGetPhysicalDeviceFormatProperties(physical_device, format, &properties);
		if (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
			return format;
		}
	}

	return VK_FORMAT_UNDEFINED;
}

// Подключает рендерер ImGui к устройству, очереди и render pass Vulkan.
bool initializeImGUI() {
	const VkDescriptorPoolSize descriptor_pool_sizes[] = {
		{
			.type = VK_DESCRIPTOR_TYPE_SAMPLER,
			.descriptorCount = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLER_POOL_SIZE,
		},
		{
			.type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
			.descriptorCount = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE,
		},
	};

	const VkDescriptorPoolCreateInfo descriptor_pool = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
		.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
		.maxSets = uint32_t(vk_swapchain_image_views.size()),
		.poolSizeCount = sizeof(descriptor_pool_sizes) / sizeof(descriptor_pool_sizes[0]),
		.pPoolSizes = descriptor_pool_sizes,
	};

	if (!check(vkCreateDescriptorPool(context.device, &descriptor_pool, nullptr,
							   &vk_imgui_descriptor_pool), "Create ImGui descriptor pool")) return false;

	const uint32_t swapchain_images_count = uint32_t(vk_swapchain_image_views.size());
	ImGui_ImplVulkan_InitInfo init = {
		.ApiVersion = vk_api_version,
		.Instance = vk_instance,
		.PhysicalDevice = context.physical_device,
		.Device = context.device,
		.QueueFamily = context.graphics_queue_index,
		.Queue = context.graphics_queue,
		.DescriptorPool = vk_imgui_descriptor_pool,
		.MinImageCount = swapchain_images_count,
		.ImageCount = swapchain_images_count,
		.PipelineInfoMain = {
			.RenderPass = context.render_pass,
		},
	};

	return ImGui_ImplVulkan_Init(&init);
}

// Создаёт сигналы, которыми GPU сообщает о готовности изображения к показу.
bool createPresentSemaphores() {
	for (VkSemaphore semaphore : vk_semaphores_image_finished)
		vkDestroySemaphore(context.device, semaphore, nullptr);
	vk_semaphores_image_finished.assign(vk_swapchain_image_views.size(), VK_NULL_HANDLE);
	const VkSemaphoreCreateInfo info = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
	for (VkSemaphore& semaphore : vk_semaphores_image_finished) {
		if (!check(vkCreateSemaphore(context.device, &info, nullptr, &semaphore), "Create present semaphore"))
			return false;
	}
	return true;
}

// Создаёт изображения глубины и framebuffer для изображений swapchain.
bool createAttachments() {
	const VkImageCreateInfo depth_buffer = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
		.imageType = VK_IMAGE_TYPE_2D,
		.format = vk_depth_buffer_format,
		.extent = { context.swapchain_extent.width, context.swapchain_extent.height, 1 },
		.mipLevels = 1,
		.arrayLayers = 1,
		.samples = VK_SAMPLE_COUNT_1_BIT,
		.tiling = VK_IMAGE_TILING_OPTIMAL,
		.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
		.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
		.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
	};

	const VmaAllocationCreateInfo depth_buffer_allocation = {
		.usage = VMA_MEMORY_USAGE_AUTO,
	};

	if (!check(vmaCreateImage(context.allocator, &depth_buffer, &depth_buffer_allocation,
					   &vk_image_depth_buffer, &vma_allocation_depth_buffer,
					   nullptr), "Create depth image")) return false;

	const VkImageViewCreateInfo depth_buffer_view = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
		.image = vk_image_depth_buffer,
		.viewType = VK_IMAGE_VIEW_TYPE_2D,
		.format = vk_depth_buffer_format,
		.subresourceRange = {
			.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
			.baseMipLevel = 0,
			.levelCount = 1,
			.baseArrayLayer = 0,
			.layerCount = 1,
		},
	};

	if (!check(vkCreateImageView(context.device, &depth_buffer_view, nullptr,
						  &vk_image_view_depth_buffer), "Create depth view")) return false;

	const uint32_t swapchain_images_count = uint32_t(vk_swapchain_image_views.size());

	VkImageView framebuffer_attachments[] = {
		VK_NULL_HANDLE,
		vk_image_view_depth_buffer,
	};

	const VkFramebufferCreateInfo framebuffer = {
		.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
		.renderPass = context.render_pass,
		.attachmentCount = sizeof(framebuffer_attachments) / sizeof(framebuffer_attachments[0]),
		.pAttachments = framebuffer_attachments,
		.width = context.swapchain_extent.width,
		.height = context.swapchain_extent.height,
		.layers = 1,
	};

	vk_framebuffers.assign(swapchain_images_count, VK_NULL_HANDLE);

	for (uint32_t i = 0; i < swapchain_images_count; ++i) {
		framebuffer_attachments[0] = vk_swapchain_image_views[i];

		if (!check(vkCreateFramebuffer(context.device, &framebuffer, nullptr,
								&vk_framebuffers[i]), "Create framebuffer")) return false;
	}

	return true;
}

// Освобождает изображения глубины, их views и framebuffers.
void destroyAttachments() {
	for (VkFramebuffer framebuffer : vk_framebuffers)
		vkDestroyFramebuffer(context.device, framebuffer, nullptr);
	vk_framebuffers.clear();
	vkDestroyImageView(context.device, vk_image_view_depth_buffer, nullptr);
	if (vk_image_depth_buffer)
		vmaDestroyImage(context.allocator, vk_image_depth_buffer, vma_allocation_depth_buffer);
	vk_image_view_depth_buffer = VK_NULL_HANDLE;
	vk_image_depth_buffer = VK_NULL_HANDLE;
	vma_allocation_depth_buffer = nullptr;
}

// Пересоздаёт swapchain и связанные с размером окна ресурсы.
bool rebuildSwapchain(uint32_t width, uint32_t height) {
	if (!check(vkDeviceWaitIdle(context.device), "Wait before resize")) return false;

	vkb::SwapchainBuilder sb(context.physical_device, context.device, vk_surface,
	                         context.graphics_queue_index, context.graphics_queue_index);

	auto sb_result = sb.set_desired_extent(width, height)
	                   .use_default_format_selection()
					   .set_desired_present_mode(VK_PRESENT_MODE_FIFO_KHR)
					   .use_default_image_usage_flags()
					   .set_old_swapchain(vk_swapchain)
					   .build();
	if (!sb_result) {
		std::cerr << sb_result.error().message() << '\n';
		return false;
	}

	auto vkb_swapchain = sb_result.value();
	auto views = vkb_swapchain.get_image_views();
	if (!views) {
		std::cerr << views.error().message() << '\n';
		vkDestroySwapchainKHR(context.device, vkb_swapchain.swapchain, nullptr);
		return false;
	}

	destroyAttachments();
	for (VkImageView view : vk_swapchain_image_views)
		vkDestroyImageView(context.device, view, nullptr);

	vkDestroySwapchainKHR(context.device, vk_swapchain, nullptr);

	vk_swapchain = vkb_swapchain.swapchain;
	context.swapchain_format = vkb_swapchain.image_format;
	context.swapchain_extent = vkb_swapchain.extent;

	vk_swapchain_image_views = std::move(views.value());

	if (!createAttachments()) return false;
	if (!createPresentSemaphores()) return false;

	vk_swapchain_resize_require = false;

	return true;
}

} // namespace

Context context;

// Создаёт Vulkan instance, surface окна, устройство, очередь и ресурсы кадров.
bool initialize(GLFWwindow* const window) {
	vkb::InstanceBuilder ib;

	auto ibr = ib.require_api_version(VK_MAKE_VERSION(1, 3, 0))
				 .request_validation_layers()
				 .use_default_debug_messenger()
				 .build();

	if (!ibr) { std::cerr << ibr.error().message() << '\n'; return false; }
	auto vkb_instance = ibr.value();
	vk_instance = vkb_instance.instance;
	vk_debug_messenger = vkb_instance.debug_messenger;
	vk_api_version = vkb_instance.api_version;

	if (glfwCreateWindowSurface(vk_instance, window, nullptr, &vk_surface) != VK_SUCCESS) {
		const char *message = nullptr;
		glfwGetError(&message);
		std::cerr << message << '\n';
		return false;
	}

	vkb::PhysicalDeviceSelector pds(vkb_instance, vk_surface);

	// Dynamic rendering нужно не только поддержать, но и включить на VkDevice.
	VkPhysicalDeviceVulkan13Features features = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
		.dynamicRendering = VK_TRUE,
	};
	auto pds_result = pds.set_required_features_13(features).prefer_gpu_device_type(vkb::PreferredDeviceType::discrete)
						 .require_present()
						 .select();
	if (!pds_result) {
		std::cerr << pds_result.error().message() << '\n';
		return false;
	}

	auto vkb_physical_device = pds_result.value();
	// MoltenVK требует явного включения обновляемых comparison sampler-дескрипторов.
	if (vkb_physical_device.is_extension_present(VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME)) {
		VkPhysicalDevicePortabilitySubsetFeaturesKHR portability = {
			.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PORTABILITY_SUBSET_FEATURES_KHR,
			.mutableComparisonSamplers = VK_TRUE,
		};
		if (!vkb_physical_device.enable_extension_features_if_present(portability)) {
			std::cerr << "Comparison samplers are not supported by the portability device\n";
			return false;
		}
	}

	vk_depth_buffer_format = selectDepthFormat(vkb_physical_device.physical_device);
	if (vk_depth_buffer_format == VK_FORMAT_UNDEFINED) {
		std::cerr << "No supported depth/stencil attachment format found\n";
		return false;
	}

	vkb::DeviceBuilder db(vkb_physical_device);

	auto db_result = db.build();
	if (!db_result) {
		std::cerr << db_result.error().message() << '\n';
		return false;
	}

	auto vkb_device = db_result.value();

	context.physical_device = vkb_device.physical_device;
	context.device = vkb_device.device;

	if (auto result = vkb_device.get_queue(vkb::QueueType::graphics); result) {
		context.graphics_queue = result.value();
	} else {
		std::cerr << result.error().message() << '\n';
		return false;
	}

	if (auto result = vkb_device.get_queue_index(vkb::QueueType::graphics); result) {
		context.graphics_queue_index = result.value();
	} else {
		std::cerr << result.error().message() << '\n';
		return false;
	}

	const VmaAllocatorCreateInfo allocator = {
		.physicalDevice = context.physical_device,
		.device = context.device,
		.instance = vk_instance,
		.vulkanApiVersion = vk_api_version,
	};

	if (!check(vmaCreateAllocator(&allocator, &context.allocator), "Create allocator")) return false;

	vkb::SwapchainBuilder sb(vkb_device);

	auto sb_result = sb.use_default_format_selection()
					   .set_desired_present_mode(VK_PRESENT_MODE_FIFO_KHR)
					   .use_default_image_usage_flags()
					   .build();
	if (!sb_result) {
		std::cerr << sb_result.error().message() << '\n';
		return false;
	}

	auto vkb_swapchain = sb_result.value();

	vk_swapchain = vkb_swapchain.swapchain;
	context.swapchain_format = vkb_swapchain.image_format;
	context.swapchain_extent = vkb_swapchain.extent;
	auto views = vkb_swapchain.get_image_views();
	if (!views) { std::cerr << views.error().message() << '\n'; return false; }
	vk_swapchain_image_views = std::move(views.value());
	vk_swapchain_current_image = UINT32_MAX;
	vk_swapchain_resize_width = context.swapchain_extent.width;
	vk_swapchain_resize_height = context.swapchain_extent.height;

	const VkAttachmentDescription render_pass_attachments[] = {
		{
			.format = context.swapchain_format,
			.samples = VK_SAMPLE_COUNT_1_BIT,
			.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
			.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
			.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
			.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
			.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
		},
		{
			.format = vk_depth_buffer_format,
			.samples = VK_SAMPLE_COUNT_1_BIT,
			.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
			.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
			.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
			.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
			.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
		},
	};

	const VkAttachmentReference render_pass_color_attachment = {
		.attachment = 0,
		.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
	};

	const VkAttachmentReference render_pass_depth_attachment = {
		.attachment = 1,
		.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
	};

	const VkSubpassDescription render_pass_subpass = {
		.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
		.colorAttachmentCount = 1,
		.pColorAttachments = &render_pass_color_attachment,
		.pDepthStencilAttachment = &render_pass_depth_attachment,
	};
	// Связываем переход layout с ожиданием semaphore от vkAcquireNextImageKHR.
	const VkSubpassDependency dependency = {
		.srcSubpass = VK_SUBPASS_EXTERNAL,
		.dstSubpass = 0,
		.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
		              | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT
		              | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
		.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
		              | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT
		              | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
		.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
		               | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
		.dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT,
	};

	const VkRenderPassCreateInfo render_pass = {
		.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
		.attachmentCount = sizeof(render_pass_attachments) / sizeof(render_pass_attachments[0]),
		.pAttachments = render_pass_attachments,
		.subpassCount = 1,
		.pSubpasses = &render_pass_subpass,
		.dependencyCount = 1,
		.pDependencies = &dependency,
	};

	if (!check(vkCreateRenderPass(context.device, &render_pass, nullptr, &context.render_pass), "Create render pass")) return false;

	if (!createAttachments()) return false;
	if (!createPresentSemaphores()) return false;

	const VkSemaphoreCreateInfo semaphore = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };

	const VkFenceCreateInfo fence = {
		.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
		.flags = VK_FENCE_CREATE_SIGNALED_BIT,
	};

	if (!check(vkCreateSemaphore(context.device, &semaphore, NULL,
						  &vk_semaphore_image_available), "Create image semaphore")) return false;

	if (!check(vkCreateFence(context.device, &fence, nullptr, &vk_fence_frame_in_flight), "Create frame fence")) return false;

	const VkCommandPoolCreateInfo command_pool = {
		.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
		.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
		.queueFamilyIndex = context.graphics_queue_index,
	};

	if (!check(vkCreateCommandPool(context.device, &command_pool, nullptr, &vk_command_pool), "Create command pool")) return false;

	const VkCommandBufferAllocateInfo command_buffers = {
		.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
		.commandPool = vk_command_pool,
		.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
		.commandBufferCount = 1,
	};

	if (!check(vkAllocateCommandBuffers(context.device, &command_buffers, &vk_command_buffer), "Allocate command buffer")) return false;

	if (!initializeImGUI()) {
		std::cerr << "Failed to initialize ImGUI Vulkan rendering backend\n";
		return false;
	}

	return true;
}

// Уничтожает Vulkan-объекты в обратном порядке их использования.
void shutdown() {
	// Этот путь работает и при незавершённой initialize().
	if (context.device) {
		vkDeviceWaitIdle(context.device);
		if (ImGui::GetIO().BackendRendererUserData) ImGui_ImplVulkan_Shutdown();
		vkDestroyDescriptorPool(context.device, vk_imgui_descriptor_pool, nullptr);
		vkDestroyCommandPool(context.device, vk_command_pool, nullptr);
		vkDestroyFence(context.device, vk_fence_frame_in_flight, nullptr);
		for (VkSemaphore semaphore : vk_semaphores_image_finished)
			vkDestroySemaphore(context.device, semaphore, nullptr);
		vkDestroySemaphore(context.device, vk_semaphore_image_available, nullptr);
		destroyAttachments();
		vkDestroyRenderPass(context.device, context.render_pass, nullptr);
		for (VkImageView view : vk_swapchain_image_views)
			vkDestroyImageView(context.device, view, nullptr);
		vkDestroySwapchainKHR(context.device, vk_swapchain, nullptr);
		if (context.allocator) vmaDestroyAllocator(context.allocator);
		vkDestroyDevice(context.device, nullptr);
	}
	if (vk_surface) vkDestroySurfaceKHR(vk_instance, vk_surface, nullptr);
	if (vk_debug_messenger) vkb::destroy_debug_utils_messenger(vk_instance, vk_debug_messenger);
	if (vk_instance) vkDestroyInstance(vk_instance, nullptr);
}

// Callback окна только запоминает размер; перестройка делается позже безопасно.
void resize(uint32_t width, uint32_t height) {
	if (width == 0 || height == 0) {
		return;
	}

	vk_swapchain_resize_width = width;
	vk_swapchain_resize_height = height;

	vk_swapchain_resize_require = true;
}

// Дожидается предыдущего кадра и выбирает изображение swapchain для нового.
FrameData prepare() {
	if (!check(vkWaitForFences(context.device, 1, &vk_fence_frame_in_flight, VK_TRUE, UINT64_MAX),
	           "Wait for frame")) return {};
	if (vk_swapchain_resize_require) {
		if (!rebuildSwapchain(vk_swapchain_resize_width, vk_swapchain_resize_height)) return {};
	}

retry_acquire:
	switch (vkAcquireNextImageKHR(context.device, vk_swapchain, UINT64_MAX,
								  vk_semaphore_image_available, VK_NULL_HANDLE,
								  &vk_swapchain_current_image)) {
	case VK_SUCCESS:
		break;

	case VK_ERROR_OUT_OF_DATE_KHR:
		if (!rebuildSwapchain(vk_swapchain_resize_width, vk_swapchain_resize_height)) return {};
		goto retry_acquire;

	case VK_SUBOPTIMAL_KHR:
		std::cerr << "Swapchain is suboptimal for rendering!\n";
		break;

	default:
		std::cerr << "Failed to present Vulkan swapchain image\n";
		return {};
	}

	if (!check(vkResetFences(context.device, 1, &vk_fence_frame_in_flight), "Reset frame fence")) return {};

	return {
		.framebuffer = vk_framebuffers[vk_swapchain_current_image],
		.command_buffer = vk_command_buffer,
	};
}

// Отправляет command buffer в очередь GPU, затем показывает изображение окна.
bool submitAndPresent() {
	const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;

	const VkSubmitInfo submit = {
		.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
		.waitSemaphoreCount = 1,
		.pWaitSemaphores = &vk_semaphore_image_available,
		.pWaitDstStageMask = &stage,
		.commandBufferCount = 1,
		.pCommandBuffers = &vk_command_buffer,
		.signalSemaphoreCount = 1,
		.pSignalSemaphores = &vk_semaphores_image_finished[vk_swapchain_current_image],
	};

	if (!check(vkQueueSubmit(context.graphics_queue, 1, &submit, vk_fence_frame_in_flight),
	           "Submit frame")) return false;

	const VkPresentInfoKHR present = {
		.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
		.waitSemaphoreCount = 1,
		.pWaitSemaphores = &vk_semaphores_image_finished[vk_swapchain_current_image],
		.swapchainCount = 1,
		.pSwapchains = &vk_swapchain,
		.pImageIndices = &vk_swapchain_current_image,
	};

	VkResult result = vkQueuePresentKHR(context.graphics_queue, &present);
	if (result == VK_ERROR_OUT_OF_DATE_KHR ||
	    result == VK_SUBOPTIMAL_KHR ||
	    vk_swapchain_resize_require) {
		return rebuildSwapchain(vk_swapchain_resize_width, vk_swapchain_resize_height);
	}
	return check(result, "Present frame");
}

} // namespace graphics::internal
