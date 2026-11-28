#include "resources.hpp"

// В одном исходном файле подключаем реализацию декодера изображений stb_image.
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#include <iostream>

namespace resources {
namespace {
using namespace graphics::internal;

// Для загрузки записываем отдельный одноразовый командный буфер.
bool begin(VkCommandPool& pool, VkCommandBuffer& cmd) {
    VkCommandPoolCreateInfo pool_info{.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, .queueFamilyIndex = context.graphics_queue_index};
    if (!graphics::check(vkCreateCommandPool(context.device, &pool_info, nullptr, &pool), "Create upload pool")) return false;
    VkCommandBufferAllocateInfo alloc{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
    if (!graphics::check(vkAllocateCommandBuffers(context.device, &alloc, &cmd), "Allocate upload commands")) return false;
    VkCommandBufferBeginInfo info{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    return graphics::check(vkBeginCommandBuffer(cmd, &info), "Begin upload");
}
// Отправляем команды копирования и ждём их завершения до удаления staging-буфера.
bool finish(VkCommandPool pool, VkCommandBuffer cmd) {
    bool ok = graphics::check(vkEndCommandBuffer(cmd), "End upload");
    if (ok) {
        VkSubmitInfo submit{.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd};
        ok = graphics::check(vkQueueSubmit(context.graphics_queue, 1, &submit, VK_NULL_HANDLE), "Submit upload");
        if (ok) ok = graphics::check(vkQueueWaitIdle(context.graphics_queue), "Wait for upload");
    }
    vkDestroyCommandPool(context.device, pool, nullptr);
    return ok;
}
}

bool create_device_buffer(graphics::Buffer& buffer, size_t size, VkBufferUsageFlags usage) {
    // TRANSFER_DST разрешает GPU записывать в буфер данные из staging-буфера.
    VkBufferCreateInfo info{.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size,
        .usage = usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    VmaAllocationCreateInfo memory{};
    // Требуем память, локальную для устройства; на системах с общей памятью она может быть общей с CPU.
    memory.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    memory.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    if (!graphics::check(vmaCreateBuffer(context.allocator, &info, &memory, &buffer.handle, &buffer.allocation, nullptr), "Create device buffer")) return false;
    buffer.size = size;
    return true;
}

bool upload_buffer(const graphics::Buffer& buffer, const void* data, size_t size) {
    // Staging доступен CPU, а целевой буфер предназначен для использования GPU.
    graphics::Buffer staging;
    if (size > buffer.size || !graphics::create_buffer(staging, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) return false;
    bool ok = graphics::write_buffer(staging, data, size);
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (ok) ok = begin(pool, cmd);
    if (ok) {
        VkBufferCopy copy{.size = size};
        vkCmdCopyBuffer(cmd, staging.handle, buffer.handle, 1, &copy);
        // После копирования данные должны быть доступны стадии чтения вершин и индексов.
        VkBufferMemoryBarrier barrier{.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = buffer.handle, .offset = 0, .size = size};
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 0, nullptr, 1, &barrier, 0, nullptr);
        ok = finish(pool, cmd);
    } else if (pool) vkDestroyCommandPool(context.device, pool, nullptr);
    graphics::destroy_buffer(staging);
    return ok;
}

bool load_texture(Texture& texture, const char* path) {
    int width, height, channels;
    // Декодируем файл в RGBA: четыре байта на пиксель, независимо от числа каналов в файле.
    stbi_uc* pixels = stbi_load(path, &width, &height, &channels, STBI_rgb_alpha);
    if (!pixels) { std::cerr << "Cannot load texture: " << path << "\n"; return false; }
    size_t size = size_t(width) * height * 4;
    graphics::Buffer staging;
    bool ok = graphics::create_buffer(staging, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)
        && graphics::write_buffer(staging, pixels, size);
    stbi_image_free(pixels);
    // Создаём двумерное изображение для копирования и выборки в шейдере.
    // Формат SRGB означает, что цвет текстуры при чтении преобразуется в линейное пространство.
    VkImageCreateInfo image{.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_SRGB, .extent = {uint32_t(width), uint32_t(height), 1},
        .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    memory.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    if (ok) ok = graphics::check(vmaCreateImage(context.allocator, &image, &memory, &texture.image, &texture.allocation, nullptr), "Create texture image");
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (ok) ok = begin(pool, cmd);
    if (ok) {
        // Сначала переводим изображение из неопределённого layout в режим записи копированием.
        VkImageMemoryBarrier barrier{.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = 0, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = texture.image, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        VkBufferImageCopy copy{.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = image.extent};
        vkCmdCopyBufferToImage(cmd, staging.handle, texture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        // Дожидаемся записи и переводим изображение в режим чтения фрагментным шейдером.
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        ok = finish(pool, cmd);
    } else if (pool) vkDestroyCommandPool(context.device, pool, nullptr);
    graphics::destroy_buffer(staging);
    // View описывает, какую часть изображения и в каком формате увидит шейдер.
    VkImageViewCreateInfo view{.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = texture.image,
        .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = image.format, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    if (ok) ok = graphics::check(vkCreateImageView(context.device, &view, nullptr, &texture.view), "Create texture view");
    // Линейная фильтрация смешивает соседние тексели; REPEAT повторяет текстуру за пределами [0, 1].
    // Здесь только один уровень изображения, поэтому выбор других mip-уровней отключён.
    VkSamplerCreateInfo sampler{.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR, .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT, .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT, .maxLod = 0};
    if (ok) ok = graphics::check(vkCreateSampler(context.device, &sampler, nullptr, &texture.sampler), "Create texture sampler");
    return ok;
}
// На MoltenVK нельзя предполагать поддержку D24; проверяем depth-only кандидаты.
bool create_shadow_map(Texture& texture, VkFormat& format, uint32_t size) {
    const auto& context = graphics::internal::context;
    const VkFormat candidates[] = {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM};
    VkFilter filter = VK_FILTER_NEAREST;
    const VkFormatFeatureFlags2 required = VK_FORMAT_FEATURE_2_DEPTH_STENCIL_ATTACHMENT_BIT
        | VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_DEPTH_COMPARISON_BIT;
    for (VkFormat candidate : candidates) {
        VkFormatProperties3 features{.sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3};
        VkFormatProperties2 properties{.sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2, .pNext = &features};
        vkGetPhysicalDeviceFormatProperties2(context.physical_device, candidate, &properties);
        if ((features.optimalTilingFeatures & required) != required) continue;
        format = candidate;
        if (features.optimalTilingFeatures & VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_FILTER_LINEAR_BIT)
            filter = VK_FILTER_LINEAR;
        break;
    }
    if (format == VK_FORMAT_UNDEFINED) {
        std::cerr << "No depth format supporting shadow comparison\n";
        return false;
    }
    VkImageCreateInfo image{.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D, .format = format, .extent = {size, size, 1},
        .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    if (!graphics::check(vmaCreateImage(context.allocator, &image, &memory,
            &texture.image, &texture.allocation, nullptr), "Create shadow image")) return false;
    VkImageViewCreateInfo view{.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = texture.image, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = format,
        .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1}};
    if (!graphics::check(vkCreateImageView(context.device, &view, nullptr, &texture.view),
                         "Create shadow view")) return false;
    VkSamplerCreateInfo sampler{.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = filter, .minFilter = filter, .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .compareEnable = VK_TRUE, .compareOp = VK_COMPARE_OP_LESS,
        .borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE};
    return graphics::check(vkCreateSampler(context.device, &sampler, nullptr, &texture.sampler),
                           "Create shadow comparison sampler");
}

void destroy_texture(Texture& texture) {
    if (texture.sampler) vkDestroySampler(context.device, texture.sampler, nullptr);
    if (texture.view) vkDestroyImageView(context.device, texture.view, nullptr);
    if (texture.image) vmaDestroyImage(context.allocator, texture.image, texture.allocation);
    texture = {};
}
}
