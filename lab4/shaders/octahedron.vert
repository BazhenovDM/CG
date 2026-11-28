#version 450
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
// Текстурные координаты приходят из буфера вершин вместе с позицией и нормалью.
layout(location = 2) in vec2 uv;
layout(location = 0) out vec3 worldPosition;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec2 textureUV;
layout(location = 3) out vec4 lightClipPosition;
layout(std140, set = 0, binding = 0) uniform Scene {
    mat4 view; mat4 projection; mat4 shadowProjection; vec4 camera; vec4 ambient;
    vec4 sunDirection; vec4 sunColor; ivec4 counts;
} scene;
layout(std140, set = 1, binding = 0) uniform Object {
    // Приложение выбирает нужную запись объекта динамическим смещением дескриптора.
    mat4 model; vec4 specular; vec4 markerColor; vec4 albedo;
} object;
void main() {
    mat4 model = object.model;
    vec4 world = model * vec4(position, 1.0);
    // Растеризатор интерполирует UV между вершинами для каждого фрагмента треугольника.
    textureUV = uv;
    worldPosition = world.xyz;
    lightClipPosition = scene.shadowProjection * world;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    gl_Position = scene.projection * scene.view * world;
}
