#pragma once
#include "graphics.hpp"

namespace resources {
// Всё, что нужно шейдеру для чтения одной текстуры и её последующего освобождения.
struct Texture {
    VkImage image = VK_NULL_HANDLE;          // Изображение в памяти устройства.
    VmaAllocation allocation = nullptr;     // Память, выделенная для изображения через VMA.
    VkImageView view = VK_NULL_HANDLE;       // Представление изображения для дескриптора.
    VkSampler sampler = VK_NULL_HANDLE;     // Правила выборки: фильтрация и адресация UV.
};
// Создаёт буфер в памяти устройства с возможностью загрузки через копирование.
bool create_device_buffer(graphics::Buffer& buffer, size_t size, VkBufferUsageFlags usage);
// Записывает данные CPU во временный staging-буфер и копирует их в буфер устройства.
bool upload_buffer(const graphics::Buffer& buffer, const void* data, size_t size);
// Читает файл, загружает его пиксели на GPU и создаёт view и sampler.
bool load_texture(Texture& texture, const char* path);
// Создаёт depth attachment для теней и sampler со сравнением LESS.
bool create_shadow_map(Texture& texture, VkFormat& format, uint32_t size);
// Уничтожает sampler, view и изображение вместе с выделенной памятью.
void destroy_texture(Texture& texture);
}
