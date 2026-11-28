#pragma once

#include <cstdint>
#include <vector>
#include <glm/glm.hpp>

namespace scene {

// Позиция и нормаль нужны для геометрии и освещения; uv указывает точку на текстуре.
// Октаэдр состоит из 8 треугольников с отдельными вершинами для нормалей и UV каждой грани.
struct Vertex { glm::vec3 position, normal; glm::vec2 uv; };
struct Mesh {
    Vertex vertices[24];
};

// Настройки одного экземпляра октаэдра.
struct Object {
    glm::vec3 position;
    glm::vec3 rotation = glm::vec3(0);
    glm::vec3 scale = glm::vec3(1);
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
    glm::vec4 direction = {0, -1, -1, 0};
    glm::vec4 angles = {15, 25, 0, 0}; // углы в градусах
};

// Общие параметры сцены: два объекта, выбранный объект и режим проекции.
struct State {
    Object objects[2] = { default_object(0), default_object(1) };
    int selected = 0;
    bool orthographic = false;
    glm::vec3 camera = {3, 2.5f, 8};
    glm::vec3 camera_rotation = {-15, 20, 0};
    float fov = 45;
    glm::vec3 ambient = {0.15f, 0.15f, 0.15f};
    glm::vec3 sun_direction = {-1, -1, -1};
    glm::vec3 sun_color = {1, 1, 1};
    float sun_intensity = 1;
    // Ширина квадратной области солнца в мировых координатах и raster depth bias.
    float shadow_width = 16;
    float shadow_bias = 1.25f;
    float shadow_slope_bias = 1;
    bool shadows = true;
    bool show_lights = true;
    std::vector<Light> points;
    std::vector<Light> spots;
};

// Продвигает время анимации, если объект запущен.
void advance(Object& object, float dt);
// Строит матрицу модели.
glm::mat4 model(const Object& object);
// Выбирает перспективную или ортографическую проекцию.
glm::mat4 projection(bool orthographic, float aspect, float fov);

}
