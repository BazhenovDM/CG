#pragma once

#include <cstdint>
#include <glm/glm.hpp>

namespace scene {

// Геометрия октаэдра: 6 уникальных точек и 8 треугольников (24 индекса).
struct Mesh {
    glm::vec3 vertices[6];
    uint32_t indices[24];
};

// Настройки одного экземпляра октаэдра.
struct Object {
    glm::vec3 position;
    glm::vec3 rotation = glm::vec3(0);
    glm::vec3 scale = glm::vec3(1);
    glm::vec3 tint = glm::vec3(1);
    glm::vec3 radius = glm::vec3(0.65f, 0.45f, 0.5f);
    float time = 0;
    float speed = 1;
    bool playing = false;
};

// Создаёт геометрию и начальные параметры объектов.
Mesh octahedron();
Object default_object(int index);

// Общие параметры сцены: два объекта, выбранный объект и режим проекции.
struct State {
    Object objects[2] = { default_object(0), default_object(1) };
    int selected = 0;
    bool orthographic = false;
};

// Продвигает время анимации, если объект запущен.
void advance(Object& object, float dt);
// Строит матрицу модели.
glm::mat4 model(const Object& object);
// Выбирает перспективную или ортографическую проекцию.
glm::mat4 projection(bool orthographic, float aspect);

}
