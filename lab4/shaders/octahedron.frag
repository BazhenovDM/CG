#version 450
layout(location = 0) in vec3 worldPosition;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec2 textureUV;
layout(location = 3) in vec4 lightClipPosition;
layout(set = 0, binding = 3) uniform sampler2DShadow shadowMap;
// Set 1, binding 1 содержит изображение и сэмплер, общие для обоих октаэдров.
layout(set = 1, binding = 1) uniform sampler2D albedoTexture;
layout(location = 0) out vec4 fragmentColor;
layout(std140, set = 0, binding = 0) uniform Scene {
    mat4 view; mat4 projection; mat4 shadowProjection; vec4 camera; vec4 ambient;
    vec4 sunDirection; vec4 sunColor; ivec4 counts;
} scene;
layout(std140, set = 1, binding = 0) uniform Object {
    mat4 model; vec4 specular; vec4 markerColor; vec4 albedo;
} object;
struct Light { vec4 position; vec4 color; vec4 direction; vec4 angles; };
layout(std430, set = 0, binding = 1) readonly buffer Points { Light lights[]; } points;
layout(std430, set = 0, binding = 2) readonly buffer Spots { Light lights[]; } spots;
vec3 illuminate(vec3 N, vec3 V, vec3 L, vec3 radiance, vec3 albedo) {
    float diffuse = max(dot(N, L), 0.0);
    vec3 halfway = L + V;
    halfway *= inversesqrt(max(dot(halfway, halfway), 0.0001));
    float specular = diffuse > 0.0 ? pow(max(dot(N, halfway), 0.0), object.specular.w) : 0.0;
    return radiance * (albedo * diffuse + object.specular.rgb * specular);
}
void main() {
    // Значки источников рисуем их собственным цветом, не применяя освещение и текстуру.
    if (object.markerColor.a > 0.0) { fragmentColor = vec4(object.markerColor.rgb, 1.0); return; }
    vec3 N = normalize(worldNormal), V = normalize(scene.camera.xyz - worldPosition);
    // Октаэдры используют текстуру, пол — однотонное альбедо. Блик задаётся материалом.
    vec3 albedo = object.albedo.rgb;
    if (object.albedo.a > 0.0) albedo *= texture(albedoTexture, textureUV).rgb;
    // Z уже в [0,1] (GLM_FORCE_DEPTH_ZERO_TO_ONE); в UV переводим только XY.
    vec3 projected = lightClipPosition.xyz / lightClipPosition.w;
    vec2 shadowUV = projected.xy * 0.5 + 0.5;
    float visibility = 1.0;
    if (scene.counts.z != 0 && projected.z >= 0.0 && projected.z < 1.0
        && all(greaterThanEqual(shadowUV, vec2(0))) && all(lessThanEqual(shadowUV, vec2(1))))
        visibility = texture(shadowMap, vec3(shadowUV, projected.z));
    vec3 result = scene.ambient.rgb * albedo;
    result += visibility * illuminate(N, V, normalize(-scene.sunDirection.xyz), scene.sunColor.rgb * scene.sunColor.w, albedo);
    for (int i = 0; i < scene.counts.x; ++i) {
        Light light = points.lights[i];
        vec3 delta = light.position.xyz - worldPosition;
        float distance2 = max(dot(delta, delta), 0.0001);
        result += illuminate(N, V, delta * inversesqrt(distance2), light.color.rgb * light.color.w / distance2, albedo);
    }
    for (int i = 0; i < scene.counts.y; ++i) {
        Light light = spots.lights[i];
        vec3 delta = light.position.xyz - worldPosition;
        float distance2 = max(dot(delta, delta), 0.0001);
        vec3 L = delta * inversesqrt(distance2);
        float inner = cos(radians(light.angles.x)), outer = cos(radians(light.angles.y));
        vec3 direction = dot(light.direction.xyz, light.direction.xyz) > 0.0001 ? normalize(light.direction.xyz) : vec3(0, -1, 0);
        float angle = dot(-L, direction);
        float cone = inner > outer ? smoothstep(outer, inner, angle) : step(outer, angle);
        result += illuminate(N, V, L, light.color.rgb * light.color.w * cone / distance2, albedo);
    }
    fragmentColor = vec4(result, 1.0);
}
