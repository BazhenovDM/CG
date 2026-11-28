#version 450

// GPU запускает этот код для каждой вершины меша.
layout(location = 0) in vec3 position;
// Цвет передаётся фрагментному шейдеру и смешивается внутри треугольника.
layout(location = 0) out vec3 vertexColor;

// Общие для сцены матрицы камеры и проекции (descriptor set 0).
layout(std140, set = 0, binding = 0) uniform Scene {
    mat4 view;
    mat4 projection;
} scene;

// Матрица и оттенок текущего объекта (descriptor set 1).
layout(std140, set = 1, binding = 0) uniform Object {
    mat4 model;
    vec4 tint;
} object;

void main() {
    // Переводим вершину из координат объекта в координаты для экрана.
    gl_Position = scene.projection * scene.view * object.model * vec4(position, 1);
    // Переводим координаты [-1, 1] в базовый цвет [0, 1].
    vertexColor = (position + vec3(1)) * 0.5;
}
