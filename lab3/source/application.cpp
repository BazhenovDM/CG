#include "application.hpp"
#include "graphics.hpp"
#include "resources.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include <imgui.h>
#include <backends/imgui_impl_vulkan.h>
#include <glm/gtc/matrix_transform.hpp>

namespace application {
namespace {
struct SceneUniforms {
    glm::mat4 view, projection;
    glm::vec4 camera, ambient, sun_direction, sun_color;
    glm::ivec4 counts;
};
// Одна запись динамического UBO: матрица и параметры блика объекта или цвет значка света.
// marker_color.a > 0 помечает значок, который нужно рисовать без освещения.
struct ObjectUniforms { glm::mat4 model; glm::vec4 specular, marker_color; };
static_assert(sizeof(scene::Light) == 64 && sizeof(SceneUniforms) == 208 && sizeof(ObjectUniforms) == 96);
constexpr float panel_width = 340;
constexpr ImGuiSliderFlags slider_flags = ImGuiSliderFlags_AlwaysClamp;
double previous_time = -1;
graphics::Buffer vertices, indices, cube, lines, scene_buffer, object_buffer, light_buffers[2];
resources::Texture texture;
// Размер шага между записями объектов в UBO с учётом выравнивания устройства.
VkDeviceSize object_stride = 0;
VkDescriptorSetLayout layouts[2] = {};
VkDescriptorPool pool = VK_NULL_HANDLE;
VkDescriptorSet sets[2] = {};
VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
VkPipeline pipeline = VK_NULL_HANDLE, line_pipeline = VK_NULL_HANDLE;

// Буферы растут по мере добавления источников; пустой массив имеет один неиспользуемый элемент.
bool resize_buffer(graphics::Buffer& buffer, size_t size, VkBufferUsageFlags usage) {
    if (buffer.size >= size) return true;
    graphics::destroy_buffer(buffer);
    return graphics::create_buffer(buffer, size, usage);
}
glm::vec3 direction(glm::vec3 v) {
    return glm::dot(v, v) > 0.0001f ? glm::normalize(v) : glm::vec3(0, -1, 0);
}
bool create_descriptors() {
    VkDevice device = graphics::internal::context.device;
    VkDescriptorSetLayoutBinding scene_bindings[] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
    };
    // Set 1 общий для моделей: динамический буфер свойств и пара изображение/сэмплер.
    // Смещение к нужной записи UBO выбирается отдельно для каждого вызова рисования.
    VkDescriptorSetLayoutBinding object_bindings[] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
    };
    for (int i = 0; i < 2; ++i) {
        VkDescriptorSetLayoutCreateInfo info = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .bindingCount = i == 0 ? 3u : 2u, .pBindings = i == 0 ? scene_bindings : object_bindings };
        if (!graphics::check(vkCreateDescriptorSetLayout(device, &info, nullptr, &layouts[i]), "Create descriptor layout")) return false;
    }
    VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2},
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1}};
    VkDescriptorPoolCreateInfo pool_info = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 2, .poolSizeCount = 4, .pPoolSizes = sizes };
    if (!graphics::check(vkCreateDescriptorPool(device, &pool_info, nullptr, &pool), "Create descriptor pool")) return false;
    VkDescriptorSetLayout set_layouts[] = {layouts[0], layouts[1]};
    VkDescriptorSetAllocateInfo allocation = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = pool, .descriptorSetCount = 2, .pSetLayouts = set_layouts };
    if (!graphics::check(vkAllocateDescriptorSets(device, &allocation, sets), "Allocate descriptor sets")) return false;
    VkPipelineLayoutCreateInfo info = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 2, .pSetLayouts = layouts };
    return graphics::check(vkCreatePipelineLayout(device, &info, nullptr, &pipeline_layout), "Create pipeline layout");
}
void update_descriptors() {
    // Для динамического UBO range ограничен одной записью, хотя сам буфер содержит их несколько.
    VkDescriptorBufferInfo buffers[] = {{scene_buffer.handle, 0, scene_buffer.size},
        {light_buffers[0].handle, 0, light_buffers[0].size}, {light_buffers[1].handle, 0, light_buffers[1].size},
        {object_buffer.handle, 0, sizeof(ObjectUniforms)}};
    VkWriteDescriptorSet writes[5] = {};
    for (int i = 0; i < 4; ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = sets[i < 3 ? 0 : 1];
        writes[i].dstBinding = i < 3 ? i : 0;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = i == 3 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC :
            (i == 1 || i == 2 ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
        writes[i].pBufferInfo = &buffers[i];
    }
    // Привязываем к binding 1 текстуру, уже подготовленную для чтения шейдером.
    VkDescriptorImageInfo image{texture.sampler, texture.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    writes[4] = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = sets[1], .dstBinding = 1,
        .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &image};
    vkUpdateDescriptorSets(graphics::internal::context.device, 5, writes, 0, nullptr);
}
void edit_lights(const char* title, std::vector<scene::Light>& lights, bool spot) {
    if (!ImGui::CollapsingHeader(title)) return;
    ImGui::PushID(title);
    if (ImGui::Button(spot ? "Add spotlight" : "Add point light")) lights.emplace_back();
    for (size_t i = 0; i < lights.size();) {
        ImGui::PushID(int(i));
        auto& light = lights[i];
        bool remove = false;
        if (ImGui::TreeNode("Light", "Light %zu", i + 1)) {
            ImGui::DragFloat3("Position", &light.position.x, 0.05f);
            ImGui::ColorEdit3("Color", &light.color.x);
            ImGui::SliderFloat("Intensity", &light.color.w, 0, 100, "%.3f", slider_flags);
            if (spot) {
                ImGui::DragFloat3("Direction", &light.direction.x, 0.02f);
                ImGui::SliderFloat("Inner angle", &light.angles.x, 0, 89, "%.3f", slider_flags);
                ImGui::SliderFloat("Outer angle", &light.angles.y, 0, 89, "%.3f", slider_flags);
                light.angles.y = std::max(light.angles.y, light.angles.x);
            }
            remove = ImGui::Button("Remove light");
            ImGui::TreePop();
        }
        ImGui::PopID();
        if (remove) lights.erase(lights.begin() + i); else ++i;
    }
    ImGui::PopID();
}
}

bool initialize() {
    scene::Mesh mesh = scene::octahedron();
    // Небольшой куб для значков источников.
    const glm::vec3 corners[] = {{-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},
                                 {-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1}};
    const int faces[] = {0,2,1,0,3,2, 4,5,6,4,6,7, 0,1,5,0,5,4,
                         3,7,6,3,6,2, 0,4,7,0,7,3, 1,2,6,1,6,5};
    scene::Vertex cube_vertices[36];
    for (int i = 0; i < 36; ++i) cube_vertices[i] = {corners[faces[i]], {0,1,0}};
    // Вершины уже развёрнуты по граням, поэтому здесь индексы просто идут от 0 до 23.
    uint32_t mesh_indices[24];
    for (uint32_t i = 0; i < 24; ++i) mesh_indices[i] = i;
    // Динамический offset обязан быть кратен minUniformBufferOffsetAlignment.
    // Округляем размер записи вверх, чтобы следующая начиналась с допустимого адреса.
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(graphics::internal::context.physical_device, &properties);
    VkDeviceSize alignment = properties.limits.minUniformBufferOffsetAlignment;
    object_stride = (sizeof(ObjectUniforms) + alignment - 1) / alignment * alignment;
    // Геометрию копируем из CPU в буферы устройства; текстуру загружаем из файла.
    if (!resources::create_device_buffer(vertices, sizeof(mesh.vertices), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)
        || !resources::upload_buffer(vertices, mesh.vertices, sizeof(mesh.vertices))
        || !resources::create_device_buffer(indices, sizeof(mesh_indices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT)
        || !resources::upload_buffer(indices, mesh_indices, sizeof(mesh_indices))
        || !resources::create_device_buffer(cube, sizeof(cube_vertices), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)
        || !resources::upload_buffer(cube, cube_vertices, sizeof(cube_vertices))
        || !resources::load_texture(texture, LAB3_TEXTURE_PATH)
        || !graphics::create_buffer(scene_buffer, sizeof(SceneUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT)) return false;
    return create_descriptors() && graphics::create_pipeline(pipeline_layout, pipeline)
        && graphics::create_pipeline(pipeline_layout, line_pipeline, true);
}
void shutdown() {
    VkDevice device = graphics::internal::context.device;
    vkDeviceWaitIdle(device);
    vkDestroyPipeline(device, line_pipeline, nullptr);
    vkDestroyPipeline(device, pipeline, nullptr);
    vkDestroyPipelineLayout(device, pipeline_layout, nullptr);
    vkDestroyDescriptorPool(device, pool, nullptr);
    for (auto layout : layouts) vkDestroyDescriptorSetLayout(device, layout, nullptr);
    graphics::destroy_buffer(object_buffer);
    resources::destroy_texture(texture);
    for (auto& buffer : light_buffers) graphics::destroy_buffer(buffer);
    graphics::destroy_buffer(lines); graphics::destroy_buffer(cube);
    graphics::destroy_buffer(scene_buffer); graphics::destroy_buffer(vertices); graphics::destroy_buffer(indices);
}
void update(scene::State& state, double time) {
    float dt = previous_time < 0 ? 0 : float(time - previous_time);
    previous_time = time;
    if (dt > 0.25f) dt = 0;
    for (auto& object : state.objects) scene::advance(object, dt);
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(12,12));
    ImGui::SetNextWindowSize(ImVec2(panel_width-24, io.DisplaySize.y-24));
    ImGui::Begin("Lab 3 - Texture mapping", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize);
    if (ImGui::CollapsingHeader("Camera")) {
        ImGui::DragFloat3("Camera position", &state.camera.x, 0.05f);
        ImGui::DragFloat3("Camera rotation", &state.camera_rotation.x, 0.5f);
        ImGui::SliderFloat("Field of view", &state.fov, 10, 120, "%.3f", slider_flags);
        ImGui::Checkbox("Orthographic", &state.orthographic);
    }
    if (ImGui::CollapsingHeader("Object and material")) {
        ImGui::RadioButton("A", &state.selected, 0); ImGui::SameLine(); ImGui::RadioButton("B", &state.selected, 1);
        auto& object = state.objects[state.selected];
        ImGui::ColorEdit3("Specular", &object.specular.x);
        ImGui::SliderFloat("Shininess", &object.shininess, 1, 256, "%.3f", slider_flags);
        if (ImGui::TreeNode("Movement and animation")) {
            if (ImGui::Button("Reset object")) object = scene::default_object(state.selected);
            ImGui::DragFloat3("Position", &object.position.x, 0.05f);
            ImGui::DragFloat3("Rotation", &object.rotation.x, 0.5f);
            ImGui::SliderFloat3("Scale", &object.scale.x, 0.1f, 3, "%.3f", slider_flags);
            if (ImGui::Button(object.playing ? "Pause" : "Play")) object.playing = !object.playing;
            ImGui::SliderFloat("Speed", &object.speed, 0, 3, "%.3f", slider_flags);
            ImGui::SliderFloat3("Path radii", &object.radius.x, 0, 1.5f, "%.3f", slider_flags);
            ImGui::TreePop();
        }
    }
    if (ImGui::CollapsingHeader("Directional light")) {
        ImGui::DragFloat3("Direction", &state.sun_direction.x, 0.02f);
        ImGui::ColorEdit3("Sun color", &state.sun_color.x);
        ImGui::SliderFloat("Sun intensity", &state.sun_intensity, 0, 5, "%.3f", slider_flags);
        ImGui::ColorEdit3("Ambient", &state.ambient.x);
    }
    ImGui::Checkbox("Show light markers", &state.show_lights);
    edit_lights("Point lights", state.points, false);
    edit_lights("Spotlights", state.spots, true);
    ImGui::End();
}

bool render(const graphics::internal::FrameData& fd, const scene::State& state) {
    const auto& context = graphics::internal::context;
    uint32_t left = std::min(uint32_t(panel_width * ImGui::GetIO().DisplayFramebufferScale.x), context.swapchain_extent.width - 1);
    uint32_t width = context.swapchain_extent.width - left, height = context.swapchain_extent.height;
    glm::mat4 camera = glm::translate(glm::mat4(1), state.camera);
    camera = glm::rotate(camera, glm::radians(state.camera_rotation.y), glm::vec3(0,1,0));
    camera = glm::rotate(camera, glm::radians(state.camera_rotation.x), glm::vec3(1,0,0));
    camera = glm::rotate(camera, glm::radians(state.camera_rotation.z), glm::vec3(0,0,1));
    SceneUniforms globals = {glm::inverse(camera), scene::projection(state.orthographic, float(width)/height, state.fov),
        glm::vec4(state.camera, 1), glm::vec4(state.ambient, 1), glm::vec4(direction(state.sun_direction), 0),
        glm::vec4(state.sun_color, state.sun_intensity), glm::ivec4(state.points.size(), state.spots.size(), 0, 0)};
    if (!graphics::write_buffer(scene_buffer, &globals, sizeof(globals))) return false;
    const std::vector<scene::Light>* lists[] = {&state.points, &state.spots};
    // В одном динамическом буфере сначала два октаэдра, затем видимые значки света
    // и, при наличии прожекторов, одна запись для линий их конусов.
    size_t object_count = 2 + (state.show_lights ? state.points.size() + state.spots.size() + !state.spots.empty() : 0);
    if (!resize_buffer(object_buffer, object_stride * object_count, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT)) return false;
    // Записываем каждую структуру по выровненному смещению в отображённую CPU память.
    auto write_object = [&](size_t i, const ObjectUniforms& data) {
        std::memcpy(static_cast<char*>(object_buffer.data) + i * object_stride, &data, sizeof(data));
    };
    for (int i = 0; i < 2; ++i) {
        const auto& object = state.objects[i];
        write_object(i, {scene::model(object), glm::vec4(object.specular, object.shininess), glm::vec4(0)});
    }
    size_t marker_index = 2;
    if (state.show_lights) {
        for (const auto* list : lists) for (const auto& light : *list) {
            glm::mat4 model = glm::scale(glm::translate(glm::mat4(1), glm::vec3(light.position)), glm::vec3(0.12f));
            write_object(marker_index++, {model, glm::vec4(1), glm::vec4(glm::vec3(light.color), 1)});
        }
        if (!state.spots.empty())
            write_object(marker_index, {glm::mat4(1), glm::vec4(1), glm::vec4(1)});
    }
    // Flush делает записи CPU доступными GPU и для некогерентной памяти.
    if (!graphics::check(vmaFlushAllocation(context.allocator, object_buffer.allocation, 0, object_stride * object_count),
                         "Flush object buffer")) return false;
    for (int i = 0; i < 2; ++i) {
        size_t size = lists[i]->size() * sizeof(scene::Light);
        if (!resize_buffer(light_buffers[i], std::max(size, sizeof(scene::Light)), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT)) return false;
        if (size && !graphics::write_buffer(light_buffers[i], lists[i]->data(), size)) return false;
    }
    update_descriptors();
    std::vector<scene::Vertex> cone_lines;
    if (state.show_lights) for (const auto& light : state.spots) {
        glm::vec3 origin = light.position, axis = direction(light.direction);
        glm::vec3 reference = std::abs(axis.y) < 0.9f ? glm::vec3(0,1,0) : glm::vec3(1,0,0);
        glm::vec3 u = glm::normalize(glm::cross(axis, reference)), v = glm::cross(axis, u);
        float radius = 2.0f * std::tan(glm::radians(light.angles.y));
        auto point = [&](int i) { float a = 6.2831853f * i / 24; return origin + 2.0f*axis + radius*(std::cos(a)*u + std::sin(a)*v); };
        for (int i = 0; i < 24; ++i) {
            cone_lines.push_back({point(i), {0,1,0}}); cone_lines.push_back({point(i+1), {0,1,0}});
            if (i % 6 == 0) { cone_lines.push_back({origin, {0,1,0}}); cone_lines.push_back({point(i), {0,1,0}}); }
        }
    }
    if (!cone_lines.empty()) {
        size_t bytes = cone_lines.size() * sizeof(scene::Vertex);
        if (lines.size < bytes) {
            graphics::destroy_buffer(lines);
            if (!resources::create_device_buffer(lines, bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) return false;
        }
        // Линии зависят от положения и направления прожекторов, поэтому обновляются через staging.
        if (!resources::upload_buffer(lines, cone_lines.data(), bytes)) return false;
    }
    if (!graphics::check(vkResetCommandBuffer(fd.command_buffer, 0), "Reset command buffer")) return false;
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    if (!graphics::check(vkBeginCommandBuffer(fd.command_buffer, &begin), "Begin command buffer")) return false;
    VkClearValue clear[] = {{.color = {{0.025f,0.035f,0.055f,1}}}, {.depthStencil = {1,0}}};
    VkRenderPassBeginInfo pass = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = context.render_pass, .framebuffer = fd.framebuffer,
        .renderArea = {.extent = context.swapchain_extent}, .clearValueCount = 2, .pClearValues = clear};
    vkCmdBeginRenderPass(fd.command_buffer, &pass, VK_SUBPASS_CONTENTS_INLINE);
    VkViewport viewport = {float(left), 0, float(width), float(height), 0, 1};
    VkRect2D scissor = {{int32_t(left), 0}, {width, height}};
    vkCmdSetViewport(fd.command_buffer, 0, 1, &viewport);
    vkCmdSetScissor(fd.command_buffer, 0, 1, &scissor);
    vkCmdBindPipeline(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vertices.handle, &offset);
    vkCmdBindDescriptorSets(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 0, 1, &sets[0], 0, nullptr);
    vkCmdBindIndexBuffer(fd.command_buffer, indices.handle, 0, VK_INDEX_TYPE_UINT32);
    for (int i = 0; i < 2; ++i) {
        // Оба октаэдра используют один set и текстуру; offset выбирает их собственную матрицу и материал.
        uint32_t dynamic_offset = uint32_t(i * object_stride);
        vkCmdBindDescriptorSets(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 1, 1, &sets[1], 1, &dynamic_offset);
        vkCmdDrawIndexed(fd.command_buffer, 24, 1, 0, 0, 0);
    }
    if (state.show_lights) {
        vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &cube.handle, &offset);
        size_t marker = 2;
        for (const auto* list : lists) for (size_t i = 0; i < list->size(); ++i) {
            uint32_t dynamic_offset = uint32_t(marker++ * object_stride);
            vkCmdBindDescriptorSets(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 1, 1, &sets[1], 1, &dynamic_offset);
            vkCmdDraw(fd.command_buffer, 36, 1, 0, 0);
        }
        if (!cone_lines.empty()) {
            uint32_t dynamic_offset = uint32_t(marker * object_stride);
            vkCmdBindDescriptorSets(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 1, 1, &sets[1], 1, &dynamic_offset);
            vkCmdBindPipeline(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, line_pipeline);
            vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &lines.handle, &offset);
            vkCmdDraw(fd.command_buffer, uint32_t(cone_lines.size()), 1, 0, 0);
        }
    }
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), fd.command_buffer);
    vkCmdEndRenderPass(fd.command_buffer);
    return graphics::check(vkEndCommandBuffer(fd.command_buffer), "End command buffer");
}
}
