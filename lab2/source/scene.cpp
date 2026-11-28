#include "scene.hpp"

#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace scene {

// Шесть точек на осях образуют восемь треугольных граней октаэдра.
Mesh octahedron() {
    const glm::vec3 positions[] = {{1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}};
    const uint32_t faces[] = {2,4,0, 2,1,4, 2,5,1, 2,0,5, 3,0,4, 3,4,1, 3,1,5, 3,5,0};
    // Каждая тройка индексов задаёт грань и порядок обхода её вершин.
    // Дублируем общие точки: каждой грани нужна своя нормаль.
    Mesh mesh{};
    for (int i = 0; i < 24; i += 3) {
        glm::vec3 a = positions[faces[i]], b = positions[faces[i+1]], c = positions[faces[i+2]];
        // Векторное произведение сторон даёт направление наружу от грани.
        glm::vec3 normal = glm::normalize(glm::cross(b-a, c-a));
        for (int j = 0; j < 3; ++j)
            mesh.vertices[i+j] = {positions[faces[i+j]], normal};
    }
    return mesh;
}

// Два объекта отличаются начальными положениями, поворотами и оттенком.
Object default_object(int index) {
    Object object;
    object.position = glm::vec3(index == 0 ? -1.65f : 1.65f, 0, 0);
    object.rotation = index == 0 ? glm::vec3(15, -20, 0) : glm::vec3(-10, 25, 15);
    if (index == 1) object.tint = glm::vec3(0.6f, 0.85f, 1);
    return object;
}

// Время меняется только при запущенной анимации.
void advance(Object& object, float dt) {
    if (object.playing && dt > 0)
        object.time += dt * object.speed;
}

// Собирает матрицу масштаба, поворотов и положения с учётом траектории.
glm::mat4 model(const Object& object) {
    float t = object.time;
    glm::vec3 path(object.radius.x * std::sin(t),
                   object.radius.y * std::sin(2*t),
                   object.radius.z * std::sin(3*t));
    glm::mat4 m = glm::translate(glm::mat4(1), object.position + path);
    // Столбцы-векторы: сначала масштаб, затем повороты, затем перенос.
    m = glm::rotate(m, glm::radians(object.rotation.z), glm::vec3(0,0,1));
    m = glm::rotate(m, glm::radians(object.rotation.y), glm::vec3(0,1,0));
    m = glm::rotate(m, glm::radians(object.rotation.x), glm::vec3(1,0,0));
    m = glm::rotate(m, t, glm::vec3(0,1,0));
    m = glm::rotate(m, 0.5f*t, glm::vec3(1,0,0));
    return glm::scale(m, object.scale);
}

// Выбирает проекцию и учитывает пропорции области рисования.
glm::mat4 projection(bool orthographic, float aspect, float fov) {
    glm::mat4 p;
    if (orthographic)
        p = glm::ortho(-3.2f*aspect, 3.2f*aspect, -3.2f, 3.2f, 0.1f, 100.0f);
    else
        p = glm::perspective(glm::radians(fov), aspect, 0.1f, 100.0f);
    p[1][1] *= -1; // Ось Y framebuffer Vulkan направлена вниз.
    return p;
}

}
