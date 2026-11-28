#include "graphics.hpp"
#include "scene.hpp"
#include <glm/glm.hpp>

#include <cstring>
#include <fstream>
#include <iostream>
#include <vector>

namespace graphics {

// Проверяет результат Vulkan-вызова и печатает ошибку, если он неуспешен.
bool check(VkResult result, const char* operation) {
    if (result == VK_SUCCESS) return true;
    std::cerr << operation << " failed (VkResult " << result << ")\n";
    return false;
}

// Выделяет буфер, доступный CPU для записи данных.
bool create_buffer(Buffer& buffer, size_t size, VkBufferUsageFlags usage) {
    VkBufferCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = size,
        .usage = usage,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    VmaAllocationCreateInfo memory = {};
    memory.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT
                 | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    memory.usage = VMA_MEMORY_USAGE_AUTO;
    VmaAllocationInfo allocation_info = {};
    if (!check(vmaCreateBuffer(internal::context.allocator, &info, &memory,
                &buffer.handle, &buffer.allocation, &allocation_info), "Create buffer")) return false;
    buffer.data = allocation_info.pMappedData;
    buffer.size = size;
    return buffer.data != nullptr;
}

// Копирует данные в буфер и сообщает Vulkan о завершении записи.
bool write_buffer(const Buffer& buffer, const void* data, size_t size) {
    if (!buffer.data || size > buffer.size) return false;
    std::memcpy(buffer.data, data, size);
    return check(vmaFlushAllocation(internal::context.allocator, buffer.allocation, 0, size),
                 "Flush buffer");
}

// Освобождает буфер и обнуляет его поля.
void destroy_buffer(Buffer& buffer) {
    if (buffer.handle)
        vmaDestroyBuffer(internal::context.allocator, buffer.handle, buffer.allocation);
    buffer = {};
}

// Читает SPIR-V-файл шейдера и создаёт Vulkan shader module.
VkShaderModule load_shader(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    std::streamsize size = file.tellg();
    if (!file || size <= 0 || size % 4 != 0) {
        std::cerr << "Cannot read SPIR-V: " << path << ". Run run.command first.\n";
        return VK_NULL_HANDLE;
    }
    std::vector<uint32_t> code(size / 4);
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(code.data()), size)) return VK_NULL_HANDLE;
    VkShaderModuleCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = size_t(size),
        .pCode = code.data(),
    };
    VkShaderModule module = VK_NULL_HANDLE;
    check(vkCreateShaderModule(internal::context.device, &info, nullptr, &module), "Load shader");
    return module;
}

// Связывает шейдеры с форматом вершин и правилами растеризации.
bool create_pipeline(VkPipelineLayout layout, VkPipeline& pipeline, bool lines, VkFormat shadow_format) {
    bool shadow = shadow_format != VK_FORMAT_UNDEFINED;
    VkDevice device = internal::context.device;
    VkShaderModule vertex = load_shader(shadow ? LAB4_SHADER_DIR "shadowmapping.vert.spv"
                                              : LAB4_SHADER_DIR "octahedron.vert.spv");
    VkShaderModule fragment = shadow ? VK_NULL_HANDLE : load_shader(LAB4_SHADER_DIR "octahedron.frag.spv");
    bool ok = false;
    if (vertex && (shadow || fragment)) {
        VkPipelineShaderStageCreateInfo stages[] = {
            { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
              .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vertex, .pName = "main" },
            { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
              .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fragment, .pName = "main" }
        };
        VkVertexInputBindingDescription binding = { 0, sizeof(scene::Vertex), VK_VERTEX_INPUT_RATE_VERTEX };
        // Атрибуты связывают поля Vertex с входами шейдера: позиция, нормаль и двумерные UV.
        VkVertexInputAttributeDescription attributes[] = { {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(scene::Vertex, normal)}, {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(scene::Vertex, uv)} };
        VkPipelineVertexInputStateCreateInfo input = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
            .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &binding,
            .vertexAttributeDescriptionCount = shadow ? 1u : 3u, .pVertexAttributeDescriptions = attributes,
        };
        VkPipelineInputAssemblyStateCreateInfo assembly = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
            .topology = lines ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        };
        VkPipelineViewportStateCreateInfo viewport = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
            .viewportCount = 1, .scissorCount = 1,
        };
        VkPipelineRasterizationStateCreateInfo raster = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
            .polygonMode = VK_POLYGON_MODE_FILL,
            .cullMode = lines ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT,
            .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
            .depthBiasEnable = shadow,
            .lineWidth = 1,
        };
        VkPipelineMultisampleStateCreateInfo samples = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
            .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
        };
        VkPipelineDepthStencilStateCreateInfo depth = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
            .depthTestEnable = VK_TRUE, .depthWriteEnable = VK_TRUE,
            .depthCompareOp = VK_COMPARE_OP_LESS,
        };
        VkPipelineColorBlendAttachmentState color = {};
        color.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT
                             | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blend = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
            .attachmentCount = shadow ? 0u : 1u, .pAttachments = shadow ? nullptr : &color,
        };
        VkDynamicState states[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS };
        VkPipelineDynamicStateCreateInfo dynamic = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
            .dynamicStateCount = shadow ? 3u : 2u, .pDynamicStates = states,
        };
        // У теневого прохода нет цветового attachment и объекта VkRenderPass.
        VkPipelineRenderingCreateInfo rendering = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
            .depthAttachmentFormat = shadow_format,
        };
        VkGraphicsPipelineCreateInfo info = {
            .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
            .pNext = shadow ? &rendering : nullptr,
            .stageCount = shadow ? 1u : 2u, .pStages = stages,
            .pVertexInputState = &input, .pInputAssemblyState = &assembly,
            .pViewportState = &viewport, .pRasterizationState = &raster,
            .pMultisampleState = &samples, .pDepthStencilState = &depth,
            .pColorBlendState = &blend, .pDynamicState = &dynamic,
            .layout = layout, .renderPass = shadow ? VK_NULL_HANDLE : internal::context.render_pass,
        };
        ok = check(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline),
                   "Create graphics pipeline");
    }
    vkDestroyShaderModule(device, fragment, nullptr);
    vkDestroyShaderModule(device, vertex, nullptr);
    return ok;
}

} // namespace graphics
