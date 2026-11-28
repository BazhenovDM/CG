#pragma once

#include "graphics_internal.hpp"
#include <cstddef>

namespace graphics {

// Буфер GPU и доступная CPU область для записи данных.
struct Buffer {
    VkBuffer handle = VK_NULL_HANDLE;
    VmaAllocation allocation = nullptr;
    void* data = nullptr;
    size_t size = 0;
};

// Общие операции с результатами Vulkan и GPU-буферами.
bool check(VkResult result, const char* operation);
bool create_buffer(Buffer& buffer, size_t size, VkBufferUsageFlags usage);
bool write_buffer(const Buffer& buffer, const void* data, size_t size);
void destroy_buffer(Buffer& buffer);
// Загружает скомпилированные шейдеры и создаёт графический pipeline.
// shadow_format задаётся только для depth-only pipeline динамического рендеринга.
bool create_pipeline(VkPipelineLayout layout, VkPipeline& pipeline, bool lines = false,
                     VkFormat shadow_format = VK_FORMAT_UNDEFINED);

}
