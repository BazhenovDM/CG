#include <cstdint>
#include <cstdlib>

#include <iostream>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_vulkan.h>

#include "graphics_internal.hpp"
#include "application.hpp"

// Точка входа: создаёт окно, запускает графику и управляет циклами кадров.
namespace {

constexpr int32_t default_window_width = 1280;
constexpr int32_t default_window_height = 720;

constexpr char default_window_title[] = "CG Lab 2 - Variant 2: Regular Octahedron";

GLFWwindow* glfw_window;

}

int main() {
	int status = EXIT_SUCCESS;
	// Состояние объектов живёт всё время работы приложения.
	scene::State state;

	// Сначала создаём окно GLFW, которое затем будет показывать Vulkan-кадры.
	if (!glfwInit()) {
		std::cerr << "Failed to initialize GLFW\n";
		return EXIT_FAILURE;
	}

	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);

	glfw_window = glfwCreateWindow(default_window_width, default_window_height,
	                               default_window_title, nullptr, nullptr);
	if (glfw_window == nullptr) {
		status = EXIT_FAILURE;
		goto err_null_window;
	}
	glfwSetWindowSizeLimits(glfw_window, 900, 600, GLFW_DONT_CARE, GLFW_DONT_CARE);

	// При изменении размера окна графическая часть пересоздаст swapchain.
	glfwSetFramebufferSizeCallback(glfw_window, [](GLFWwindow*, int width, int height){
		if (width == 0 || height == 0) {
			return;
		}

		graphics::internal::resize(width, height);
	});

	// ImGui отвечает за панель управления; GLFW backend передаёт ей события окна.
	if (ImGui::CreateContext() == nullptr) {
		std::cerr << "Failed to create ImGUI context\n";
		status = EXIT_FAILURE;
		goto err_imgui_init;
	}
	ImGui::GetIO().IniFilename = nullptr;
	ImGui::GetStyle().FontSizeBase = 16;

	if (!ImGui_ImplGlfw_InitForVulkan(glfw_window, true)) {
		std::cerr << "Failed to initialize ImGUI GLFW backend for Vulkan renderer\n";
		status = EXIT_FAILURE;
		goto err_imgui_glfw_init;
	}

	// Подготавливаем Vulkan, затем ресурсы и pipeline самой лабораторной.
	if (!graphics::internal::initialize(glfw_window)) {
		std::cerr << "Failed to initialize graphics\n";
		status = EXIT_FAILURE;
		goto err_graphics_init;
	}

	if (!application::initialize()) {
		std::cerr << "Failed to initialize application\n";
		status = EXIT_FAILURE;
		goto err_application_init;
	}

	// Каждый проход цикла обновляет сцену, записывает команды и показывает один кадр.
	while (!glfwWindowShouldClose(glfw_window)) {
		glfwPollEvents();
		int width, height;
		glfwGetFramebufferSize(glfw_window, &width, &height);
		if (width == 0 || height == 0 || glfwGetWindowAttrib(glfw_window, GLFW_ICONIFIED)) {
			glfwWaitEventsTimeout(0.1);
			continue;
		}
		// Начинаем новый кадр интерфейса и обновляем состояние объектов.
		ImGui_ImplVulkan_NewFrame();
		ImGui_ImplGlfw_NewFrame();

		ImGui::NewFrame();
		const double time = glfwGetTime();
		application::update(state, time);
		ImGui::Render();

		// Получаем доступный кадр, записываем рисование и отправляем его на экран.
		graphics::internal::FrameData fd = graphics::internal::prepare();
		if (!fd.command_buffer || !application::render(fd, state)) { status = EXIT_FAILURE; break; }
		if (!graphics::internal::submitAndPresent()) { status = EXIT_FAILURE; break; }
	}

	// При закрытии или ошибке освобождаем только что созданные ресурсы.
err_application_init:
	application::shutdown();
err_graphics_init:
	graphics::internal::shutdown();
	ImGui_ImplGlfw_Shutdown();
err_imgui_glfw_init:
	ImGui::DestroyContext();
err_imgui_init:
	glfwDestroyWindow(glfw_window);
err_null_window:
	glfwTerminate();

	return status;
}
