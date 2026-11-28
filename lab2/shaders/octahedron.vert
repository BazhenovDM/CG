#version 450
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 0) out vec3 worldPosition;
layout(location = 1) out vec3 worldNormal;
layout(std140, set = 0, binding = 0) uniform Scene {
    mat4 view; mat4 projection; vec4 camera; vec4 ambient;
    vec4 sunDirection; vec4 sunColor; ivec4 counts;
} scene;
layout(std140, set = 1, binding = 0) uniform Object {
    mat4 model; vec4 albedo; vec4 specular;
} object;
layout(push_constant) uniform Marker { mat4 model; vec4 color; } marker;
void main() {
    // Маркеры источников используют свою матрицу; объекты — матрицу модели.
    mat4 model = marker.color.a > 0.0 ? marker.model : object.model;
    vec4 world = model * vec4(position, 1.0);
    worldPosition = world.xyz;
    // Обратная транспонированная матрица сохраняет нормали при растяжении.
    worldNormal = transpose(inverse(mat3(model))) * normal;
    // Камера и проекция переводят мировую позицию в координаты экрана.
    gl_Position = scene.projection * scene.view * world;
}
