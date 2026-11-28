#version 450
layout(location = 0) in vec3 worldPosition;
layout(location = 1) in vec3 worldNormal;
layout(location = 0) out vec4 fragmentColor;
layout(std140, set = 0, binding = 0) uniform Scene {
    mat4 view; mat4 projection; vec4 camera; vec4 ambient;
    vec4 sunDirection; vec4 sunColor; ivec4 counts;
} scene;
layout(std140, set = 1, binding = 0) uniform Object {
    mat4 model; vec4 albedo; vec4 specular;
} object;
// color.rgb — цвет, color.w — интенсивность; angles.xy — углы прожектора.
struct Light { vec4 position; vec4 color; vec4 direction; vec4 angles; };
// Массивы источников хранятся в storage-буферах без фиксированного размера.
layout(std430, set = 0, binding = 1) readonly buffer Points { Light lights[]; } points;
layout(std430, set = 0, binding = 2) readonly buffer Spots { Light lights[]; } spots;
layout(push_constant) uniform Marker { mat4 model; vec4 color; } marker;
vec3 illuminate(vec3 N, vec3 V, vec3 L, vec3 radiance) {
    // N — нормаль, L — направление к свету, V — направление к камере.
    // Чем сильнее грань обращена к свету, тем ярче диффузный компонент.
    float diffuse = max(dot(N, L), 0.0);
    // Половинный вектор между светом и камерой определяет блик Блинна — Фонга.
    vec3 halfway = L + V;
    halfway *= inversesqrt(max(dot(halfway, halfway), 0.0001));
    // Чем больше показатель блеска в specular.w, тем уже блик.
    float specular = diffuse > 0.0 ? pow(max(dot(N, halfway), 0.0), object.specular.w) : 0.0;
    return radiance * (object.albedo.rgb * diffuse + object.specular.rgb * specular);
}
void main() {
    // Кубы источников и линии конуса показываем постоянным цветом.
    if (marker.color.a > 0.0) { fragmentColor = vec4(marker.color.rgb, 1.0); return; }
    vec3 N = normalize(worldNormal), V = normalize(scene.camera.xyz - worldPosition);
    // Фоновый свет добавляется один раз; остальные источники суммируются.
    vec3 result = scene.ambient.rgb * object.albedo.rgb;
    result += illuminate(N, V, normalize(-scene.sunDirection.xyz), scene.sunColor.rgb * scene.sunColor.w);
    for (int i = 0; i < scene.counts.x; ++i) {
        Light light = points.lights[i];
        vec3 delta = light.position.xyz - worldPosition;
        // Квадрат расстояния задаёт затухание; минимум защищает от деления на ноль.
        float distance2 = max(dot(delta, delta), 0.0001);
        result += illuminate(N, V, delta * inversesqrt(distance2), light.color.rgb * light.color.w / distance2);
    }
    for (int i = 0; i < scene.counts.y; ++i) {
        Light light = spots.lights[i];
        vec3 delta = light.position.xyz - worldPosition;
        float distance2 = max(dot(delta, delta), 0.0001);
        vec3 L = delta * inversesqrt(distance2);
        // Между внутренним и внешним углами яркость плавно меняется от 1 до 0.
        float inner = cos(radians(light.angles.x)), outer = cos(radians(light.angles.y));
        vec3 direction = dot(light.direction.xyz, light.direction.xyz) > 0.0001 ? normalize(light.direction.xyz) : vec3(0, -1, 0);
        float angle = dot(-L, direction);
        float cone = inner > outer ? smoothstep(outer, inner, angle) : step(outer, angle);
        result += illuminate(N, V, L, light.color.rgb * light.color.w * cone / distance2);
    }
    fragmentColor = vec4(result, 1.0);
}
