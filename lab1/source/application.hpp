#pragma once

#include "graphics_internal.hpp"
#include "scene.hpp"

namespace application {

// Создаёт буферы, дескрипторы и графический pipeline лабораторной.
bool initialize();
// Освобождает ресурсы, созданные initialize().
void shutdown();

// Обновляет анимацию и формирует элементы панели управления.
void update(scene::State& state, double time);
// Передаёт данные GPU и записывает команды для сцены и интерфейса.
bool render(const graphics::internal::FrameData& fd, const scene::State& state);

}
