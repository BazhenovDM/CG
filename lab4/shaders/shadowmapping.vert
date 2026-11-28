#version 450
layout(location = 0) in vec3 position;
layout(std140, set = 0, binding = 0) uniform Scene {
    mat4 view; mat4 projection; mat4 shadowProjection;
} scene;
layout(std140, set = 1, binding = 0) uniform Object {
    mat4 model;
} object;
// Растеризатор сам пишет глубину: fragment shader и цветовые attachments не нужны.
void main() {
    gl_Position = scene.shadowProjection * object.model * vec4(position, 1.0);
}
