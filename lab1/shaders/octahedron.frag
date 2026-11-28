#version 450

// Цвет уже интерполирован видеокартой по поверхности треугольника.
layout(location = 0) in vec3 vertexColor;
layout(location = 0) out vec4 fragmentColor;

// Берём оттенок именно того объекта, который сейчас рисуется.
layout(std140, set = 1, binding = 0) uniform Object {
    mat4 model;
    vec4 tint;
} object;

void main() {
    // Умножаем базовый цвет поверхности на tint и выдаём непрозрачный цвет.
    fragmentColor = vec4(vertexColor * object.tint.rgb, 1);
}
