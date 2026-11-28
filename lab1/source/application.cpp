#include "application.hpp"
#include "graphics.hpp"

#include <algorithm>
#include <cstddef>
#include <imgui.h>
#include <backends/imgui_impl_vulkan.h>
#include <glm/gtc/matrix_transform.hpp>

namespace application {
namespace {

struct alignas(16) SceneUniforms { glm::mat4 view; glm::mat4 projection; };
struct alignas(16) ObjectUniforms { glm::mat4 model; glm::vec4 tint; };
static_assert(sizeof(SceneUniforms) == 128);
static_assert(sizeof(ObjectUniforms) == 80 && offsetof(ObjectUniforms, tint) == 64);

constexpr float panel_width = 340;
double previous_time = -1;

graphics::Buffer vertices, indices, scene_buffer, object_buffers[2];
VkDescriptorSetLayout set_layouts[2] = {};
VkDescriptorPool pool = VK_NULL_HANDLE;
VkDescriptorSet sets[3] = {};
VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
VkPipeline pipeline = VK_NULL_HANDLE;

// Подключает общий буфер сцены и отдельный буфер параметров для каждого объекта.
bool create_descriptors() {
    VkDevice device = graphics::internal::context.device;
    for (int i = 0; i < 2; ++i) {
        VkDescriptorSetLayoutBinding binding = {};
        binding.binding = 0;
        binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        binding.descriptorCount = 1;
        binding.stageFlags = i == 0 ? VK_SHADER_STAGE_VERTEX_BIT
                                   : VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        VkDescriptorSetLayoutCreateInfo info = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .bindingCount = 1, .pBindings = &binding,
        };
        if (!graphics::check(vkCreateDescriptorSetLayout(device, &info, nullptr, &set_layouts[i]),
                             "Create descriptor layout")) return false;
    }
    VkDescriptorPoolSize size = { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 3 };
    VkDescriptorPoolCreateInfo pool_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 3, .poolSizeCount = 1, .pPoolSizes = &size,
    };
    if (!graphics::check(vkCreateDescriptorPool(device, &pool_info, nullptr, &pool),
                         "Create descriptor pool")) return false;
    VkDescriptorSetLayout layouts[] = { set_layouts[0], set_layouts[1], set_layouts[1] };
    VkDescriptorSetAllocateInfo allocate = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = pool, .descriptorSetCount = 3, .pSetLayouts = layouts,
    };
    if (!graphics::check(vkAllocateDescriptorSets(device, &allocate, sets), "Allocate descriptor sets"))
        return false;
    VkDescriptorBufferInfo buffers[] = {
        { scene_buffer.handle, 0, sizeof(SceneUniforms) },
        { object_buffers[0].handle, 0, sizeof(ObjectUniforms) },
        { object_buffers[1].handle, 0, sizeof(ObjectUniforms) },
    };
    VkWriteDescriptorSet writes[3] = {};
    for (int i = 0; i < 3; ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = sets[i];
        writes[i].dstBinding = 0;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[i].pBufferInfo = &buffers[i];
    }
    vkUpdateDescriptorSets(device, 3, writes, 0, nullptr);
    VkPipelineLayoutCreateInfo layout_info = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 2, .pSetLayouts = set_layouts,
    };
    return graphics::check(vkCreatePipelineLayout(device, &layout_info, nullptr, &pipeline_layout),
                           "Create pipeline layout");
}

}

bool initialize() {
    // Геометрия общая для A и B; параметры сцены и объектов хранятся отдельно.
    scene::Mesh mesh = scene::octahedron();
    if (!graphics::create_buffer(vertices, sizeof(mesh.vertices), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)
        || !graphics::write_buffer(vertices, mesh.vertices, sizeof(mesh.vertices))
        || !graphics::create_buffer(indices, sizeof(mesh.indices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT)
        || !graphics::write_buffer(indices, mesh.indices, sizeof(mesh.indices))
        || !graphics::create_buffer(scene_buffer, sizeof(SceneUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT))
        return false;
    for (graphics::Buffer& buffer : object_buffers)
        if (!graphics::create_buffer(buffer, sizeof(ObjectUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT))
            return false;
    return create_descriptors() && graphics::create_pipeline(pipeline_layout, pipeline);
}

void shutdown() {
    // Сначала ждём GPU, затем уничтожаем pipeline, дескрипторы и буферы.
    VkDevice device = graphics::internal::context.device;
    vkDeviceWaitIdle(device);
    vkDestroyPipeline(device, pipeline, nullptr);
    vkDestroyPipelineLayout(device, pipeline_layout, nullptr);
    vkDestroyDescriptorPool(device, pool, nullptr);
    for (VkDescriptorSetLayout layout : set_layouts)
        vkDestroyDescriptorSetLayout(device, layout, nullptr);
    for (graphics::Buffer& buffer : object_buffers) graphics::destroy_buffer(buffer);
    graphics::destroy_buffer(scene_buffer);
    graphics::destroy_buffer(indices);
    graphics::destroy_buffer(vertices);
}

void update(scene::State& state, double time) {
    // Обновляем анимацию, затем строим панель, которая меняет state.
    float dt = previous_time < 0 ? 0 : float(time - previous_time);
    previous_time = time;
    if (dt > 0.25f) dt = 0; // Время свёрнутого/приостановленного приложения пропускаем.
    for (scene::Object& object : state.objects) scene::advance(object, dt);

    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(12,12));
    ImGui::SetNextWindowSize(ImVec2(panel_width-24, io.DisplaySize.y-24));
    ImGui::Begin("Lab 1 - Octahedron", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize);
    ImGui::SeparatorText("Projection");
    if (ImGui::RadioButton("Perspective", !state.orthographic)) state.orthographic = false;
    ImGui::SameLine();
    if (ImGui::RadioButton("Ortho", state.orthographic)) state.orthographic = true;

    ImGui::SeparatorText("Object");
    ImGui::RadioButton("A", &state.selected, 0); ImGui::SameLine();
    ImGui::RadioButton("B", &state.selected, 1); ImGui::SameLine();
    scene::Object& object = state.objects[state.selected];
    if (ImGui::Button("Reset")) object = scene::default_object(state.selected);
    const ImGuiSliderFlags flags = ImGuiSliderFlags_AlwaysClamp;
    ImGui::SliderFloat3("Position", &object.position.x, -4, 4, "%.2f", flags);
    ImGui::SliderFloat3("Rotation", &object.rotation.x, -180, 180, "%.0f", flags);
    ImGui::SliderFloat3("Scale", &object.scale.x, 0.1f, 3, "%.2f", flags);
    ImGui::ColorEdit3("Tint", &object.tint.x);

    ImGui::SeparatorText("Animation");
    if (ImGui::Button(object.playing ? "Pause" : "Play")) object.playing = !object.playing;
    ImGui::SliderFloat("Speed", &object.speed, 0, 3, "%.2f", flags);
    ImGui::SliderFloat3("Path radii", &object.radius.x, 0, 1.5f, "%.2f", flags);
    ImGui::End();
}

bool render(const graphics::internal::FrameData& fd, const scene::State& state) {
    // Сначала записываем общие матрицы камеры и параметры обоих объектов.
    const auto& context = graphics::internal::context;
    uint32_t left = uint32_t(panel_width * ImGui::GetIO().DisplayFramebufferScale.x);
    left = std::min(left, context.swapchain_extent.width - 1);
    uint32_t width = context.swapchain_extent.width - left;
    uint32_t height = context.swapchain_extent.height;
    SceneUniforms globals = {
        glm::lookAt(glm::vec3(3,2.5f,8), glm::vec3(0), glm::vec3(0,1,0)),
        scene::projection(state.orthographic, float(width)/height)
    };
    // prepare() уже дождался GPU: mapped UBO предыдущего кадра теперь можно менять.
    if (!graphics::write_buffer(scene_buffer, &globals, sizeof(globals))) return false;
    for (int i = 0; i < 2; ++i) {
        ObjectUniforms data = { scene::model(state.objects[i]), glm::vec4(state.objects[i].tint, 1) };
        if (!graphics::write_buffer(object_buffers[i], &data, sizeof(data))) return false;
    }
    if (!graphics::check(vkResetCommandBuffer(fd.command_buffer, 0), "Reset command buffer")) return false;
    VkCommandBufferBeginInfo begin = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    if (!graphics::check(vkBeginCommandBuffer(fd.command_buffer, &begin), "Begin command buffer")) return false;
    VkClearValue clear[] = { { .color = {{0.025f,0.035f,0.055f,1}} }, { .depthStencil = {1,0} } };
    VkRenderPassBeginInfo pass = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = context.render_pass, .framebuffer = fd.framebuffer,
        .renderArea = { .extent = context.swapchain_extent },
        .clearValueCount = 2, .pClearValues = clear,
    };
    vkCmdBeginRenderPass(fd.command_buffer, &pass, VK_SUBPASS_CONTENTS_INLINE);
    VkViewport viewport = { float(left), 0, float(width), float(height), 0, 1 };
    VkRect2D scissor = { {int32_t(left),0}, {width,height} };
    vkCmdSetViewport(fd.command_buffer, 0, 1, &viewport);
    vkCmdSetScissor(fd.command_buffer, 0, 1, &scissor);
    vkCmdBindPipeline(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vertices.handle, &offset);
    vkCmdBindIndexBuffer(fd.command_buffer, indices.handle, 0, VK_INDEX_TYPE_UINT32);
    // Набор 0 общий для сцены; набор 1 переключается между объектами A и B.
    vkCmdBindDescriptorSets(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                            pipeline_layout, 0, 1, &sets[0], 0, nullptr);
    for (int i = 0; i < 2; ++i) {
        vkCmdBindDescriptorSets(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                pipeline_layout, 1, 1, &sets[i+1], 0, nullptr);
        vkCmdDrawIndexed(fd.command_buffer, 24, 1, 0, 0, 0);
    }
    // Интерфейс рисуется поверх сцены в том же render pass.
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), fd.command_buffer);
    vkCmdEndRenderPass(fd.command_buffer);
    return graphics::check(vkEndCommandBuffer(fd.command_buffer), "End command buffer");
}

}
