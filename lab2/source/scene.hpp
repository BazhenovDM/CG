#pragma once

#include <cstdint>
#include <vector>
#include <glm/glm.hpp>

namespace scene {

// Геометрия октаэдра: 8 треугольников с отдельными нормалями граней.
struct Vertex { glm::vec3 position, normal; };
struct Mesh {
    Vertex vertices[24];
};

// Настройки одного экземпляра октаэдра.
struct Object {
    glm::vec3 position;
    glm::vec3 rotation = glm::vec3(0);
    glm::vec3 scale = glm::vec3(1);
    glm::vec3 tint = glm::vec3(1);
    glm::vec3 specular = glm::vec3(1);
    float shininess = 32;
    glm::vec3 radius = glm::vec3(0.65f, 0.45f, 0.5f);
    float time = 0;
    float speed = 1;
    bool playing = false;
};

// Создаёт геометрию и начальные параметры объектов.
Mesh octahedron();
Object default_object(int index);

struct Light {
    glm::vec4 position = {2, 2, 3, 1};
    glm::vec4 color = {1, 1, 1, 12}; // RGB и интенсивность
    glm::vec4 direction = {0, -1, -1, 0}; // Направление прожектора.
    glm::vec4 angles = {15, 25, 0, 0}; // углы в градусах
};

// Общие параметры сцены: два объекта, выбранный объект и режим проекции.
struct State {
    Object objects[2] = { default_object(0), default_object(1) };
    int selected = 0;
    bool orthographic = false;
    // Параметры камеры и общего направленного света редактируются в ImGui.
    glm::vec3 camera = {3, 2.5f, 8};
    glm::vec3 camera_rotation = {-15, 20, 0};
    float fov = 45;
    glm::vec3 ambient = {0.15f, 0.15f, 0.15f};
    glm::vec3 sun_direction = {-1, -1, -1};
    glm::vec3 sun_color = {1, 1, 1};
    float sun_intensity = 1;
    bool show_lights = true;
    // Отдельные массивы точечных источников и прожекторов.
    std::vector<Light> points = {Light{}};
    std::vector<Light> spots;
};

// Продвигает время анимации, если объект запущен.
void advance(Object& object, float dt);
// Строит матрицу модели.
glm::mat4 model(const Object& object);
// Выбирает перспективную или ортографическую проекцию.
glm::mat4 projection(bool orthographic, float aspect, float fov);

}
