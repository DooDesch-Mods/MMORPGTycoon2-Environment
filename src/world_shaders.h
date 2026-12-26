// Changes to the game's shaders at the moment the game hands them to the graphics driver: cloud shadows, wet
// ground, puddles, snow, lamps and windows at night. A shader without the expected lines stays as it is.
// All changes read one uniform block. Its neutral values give the picture of the game without this mod.
#pragma once
#include <string>
#include <string_view>

namespace environment {
constexpr int max_spots = 8;
constexpr unsigned block_binding = 30;

// The same layout as the block below, in vec4 steps.
struct Block {
    float sun[4]{1, 1, 1, 0};             // factor for sunlight, night
    float ambient[4]{1, 1, 1, 1};         // factor for light from all sides, lamps
    float ground[4]{};                    // wet, puddles, snow, seconds
    float clouds[4]{};                    // cover, darkness, offset x and z
    float sky_top[4]{};                   // color
    float sky_horizon[4]{};               // color, lit windows
    float glow[4]{1, 0, 0, 0};            // glowing materials, rain, number of spots
    float spots[max_spots][4]{};          // x, z, radius, rain
    float spot_info[max_spots][4]{};      // shadow, snow, sunshine
};

namespace world {
constexpr const char* block_glsl = R"glsl(#extension GL_ARB_shading_language_420pack : require
#define MT2ENVIRONMENT_FRAME
layout(std140, binding = 30) uniform MT2EnvironmentBlock
{
	vec4 sun;
	vec4 ambient;
	vec4 ground;
	vec4 clouds;
	vec4 skyTop;
	vec4 skyHorizon;
	vec4 glow;
	vec4 spots[8];
	vec4 spotInfo[8];
} mt2env;
)glsl";

// Where clouds are, 0 to 1. The shadows on the ground and the clouds in the sky read the same field.
constexpr const char* field_glsl = R"glsl(
float mt2env_hash(vec2 p)
{
	vec3 q = fract(vec3(p.xyx) * 0.1031);
	q += dot(q, q.yzx + 33.33);
	return fract((q.x + q.y) * q.z);
}
float mt2env_noise(vec2 p)
{
	vec2 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mt2env_hash(i), mt2env_hash(i + vec2(1.0, 0.0)), f.x),
		mix(mt2env_hash(i + vec2(0.0, 1.0)), mt2env_hash(i + vec2(1.0, 1.0)), f.x), f.y);
}
// Single clouds, their edges, and wide groups of clouds with clear sky between them.
float mt2env_heaps(vec2 p)
{
	p /= 150.0;
	return mt2env_noise(p) * 0.52 + mt2env_noise(p * 2.3 + 7.1) * 0.26 + mt2env_noise(p * 0.16 + 3.7) * 0.22;
}
float mt2env_covered(float n, float cover, float soft)
{
	float edge = mix(0.78, 0.10, cover);
	return smoothstep(edge, edge + soft, n);
}
float mt2env_field(vec2 p, float cover, float soft) { return mt2env_covered(mt2env_heaps(p), cover, soft); }
)glsl";

constexpr const char* surface_glsl = R"glsl(
#ifndef NONWORLD
#define MT2ENV_SURFACE
float mt2env_water = 0.0, mt2env_wet = 0.0, mt2env_near = 1.0;
vec3 mt2env_normal = vec3(0.0, 0.0, 1.0);

// Rings of rain drops, one drop at a time in each cell.
vec2 mt2env_ring(vec2 p, float seconds)
{
	vec2 cell = floor(p);
	vec2 away = fract(p) - 0.3 - 0.4 * vec2(mt2env_hash(cell), mt2env_hash(cell + 17.0));
	float age = fract(seconds * 1.3 + mt2env_hash(cell + 31.0));
	float r = length(away), edge = r - age * 0.42;
	return away / max(r, 0.001) * sin(edge * 55.0) * smoothstep(0.09, 0.0, abs(edge)) * (1.0 - age);
}
// How much of a pattern the picture can show. size: width of a pixel in cells of the pattern. A cell of fewer than three pixels looks like grain.
float mt2env_seen(float size) { return 1.0 - smoothstep(0.12, 0.38, size); }
void mt2env_surface(inout vec3 color, inout vec3 N, inout vec3 directionalColor,
	inout float specular, inout float roughness, inout float specRoughness)
{
	vec3 vertical = worldToView[1].xyz;
	float up = dot(N, vertical);
	float wet = mt2env.ground.x, pools = mt2env.ground.y, snow = mt2env.ground.z, rain = mt2env.glow.y, sunny = 0.0;
	float shadow = mt2env.clouds.y < 0.01 ? 0.0 : mt2env_field(worldPosition.xz + mt2env.clouds.zw, mt2env.clouds.x, 0.34) * mt2env.clouds.y * 0.62;
	int count = int(mt2env.glow.z);
	for (int i = 0; i < count; i++)
	{
		vec4 spot = mt2env.spots[i], info = mt2env.spotInfo[i];
		vec2 from = worldPosition.xz - spot.xy;
		// A frayed edge, because a cloud is no circle.
		float inside = 1.0 - smoothstep(spot.z * 0.70, spot.z * 1.05, length(from) * (0.78 + 0.46 * mt2env_noise(from / spot.z * 2.8 + 3.7)));
		wet = max(wet, inside * spot.w); pools = max(pools, inside * spot.w); rain = max(rain, inside * info.x * spot.w);
		// The cloud hangs high, so the edge of its shadow is soft.
		shadow = max(shadow, (1.0 - smoothstep(spot.z * 0.45, spot.z * 1.35, length(from) * (0.90 + 0.20 * mt2env_noise(from / spot.z * 2.0 + 3.7)))) * info.x);
		snow = max(snow, inside * info.y);
		sunny = max(sunny, inside * info.z);
	}
	float open = 1.0 - sunny;
	wet *= open; pools *= open; snow *= open; shadow *= open;
	directionalColor *= (1.0 - shadow) * (1.0 + 0.30 * sunny);

#ifndef MT2ENV_LIQUID
	float white = 0.0;
#ifndef MT2ENV_BODY
	// The derivatives stand outside of the condition, because neighboring pixels need them too.
	float pixel = max(length(dFdx(worldPosition.xz)), length(dFdy(worldPosition.xz)));
	if (snow > 0.01)
	{
		// From far above, a patch is smaller than a pixel and would show as grain. There the ground gets the mean of the patches.
		float small = mt2env_seen(pixel * 0.9), large = mt2env_seen(pixel * 0.17), soft = (2.0 - small - large) * 0.04;
		float patches = mix(0.5, mt2env_noise(worldPosition.xz * 0.9), small) * 0.6 + mix(0.5, mt2env_noise(worldPosition.xz * 0.17), large) * 0.4;
		white = smoothstep(1.0 - snow - soft, 1.35 - snow + soft, patches * 0.55 + 0.45) * smoothstep(0.35, 0.75, up) * min(snow * 1.6, 0.90);
	}
#endif
	wet *= 1.0 - white;
#ifdef MT2ENV_TERRAIN
	if (pools > 0.01 && up > 0.95)
	{
		float away = length(cameraToFragment);
		float level = mt2env_noise(worldPosition.xz * 0.13) * 0.72 + mt2env_noise(worldPosition.xz * 0.47 + 5.3) * 0.28;
		float edge = mix(0.86, 0.60, pools), flat_ground = smoothstep(0.955, 0.985, up) * (1.0 - smoothstep(250.0, 700.0, away)) * (1.0 - white);
		mt2env_water = smoothstep(edge, edge + 0.05, level) * flat_ground;
		wet = max(wet, smoothstep(edge - 0.14, edge, level) * flat_ground);
		if (mt2env_water > 0.0)
		{
			vec2 ripple = vec2(0.0);
			if (rain > 0.02 && away < 70.0)
				ripple = (mt2env_ring(worldPosition.xz * 1.1, mt2env.ground.w) + mt2env_ring(worldPosition.xz * 1.7 + 9.4, mt2env.ground.w * 1.2)) * rain * (1.0 - away / 70.0);
			vec3 flatN = normalize((worldToView * vec4(-ripple.x * 0.30, 1.0, -ripple.y * 0.30, 0.0)).xyz);
			N = normalize(mix(N, flatN, mt2env_water));
		}
	}
#endif
	mt2env_wet = clamp(max(wet * mix(0.55, 1.0, max(up, 0.0)), mt2env_water), 0.0, 1.0);
	color *= mix(vec3(1.0), vec3(0.60, 0.62, 0.66), mt2env_wet);
	// From far away, wet hills would shine like plastic. Only water keeps its shine.
	mt2env_near = 1.0 - 0.85 * smoothstep(180.0, 600.0, length(cameraToFragment));
	specular = mix(specular, max(specular, mix(0.07 * mt2env_near, 0.16, mt2env_water)), mt2env_wet);
	specRoughness = mix(specRoughness, mix(mix(0.85, 0.50, mt2env_near), 0.10, mt2env_water), mt2env_wet);
	color = mix(color, vec3(0.70, 0.77, 0.88), white);
	roughness = mix(roughness, 0.9, white);
#endif
	mt2env_normal = N;
}
// Wet ground mirrors the sky. When Radiance mirrors the scene in puddles, it does that part.
void mt2env_mirror(inout vec3 result, vec3 V, float fogAmt)
{
	if (mt2env_wet < 0.01) return;
	// Seen from above, real water shows little of the sky. Puddles show more, so that they read as water.
	float amount = mt2env_wet * 0.30 * mt2env_near, least = 0.05;
#ifdef RADIANCE_FRAME
	if (radiance.reflections.x <= 0.0)
#endif
		amount = max(amount, mt2env_water), least = mix(0.05, 0.34, mt2env_water);
	vec3 R = reflect(-V, mt2env_normal);
	float up = dot(R, worldToView[1].xyz), side = clamp(1.0 - dot(mt2env_normal, V), 0.0, 1.0);
	float side2 = side * side;
	vec3 sky = mix(mt2env.skyHorizon.rgb, mt2env.skyTop.rgb, 0.6 * sqrt(clamp(up, 0.0, 1.0)));
	result = mix(result, sky, clamp((least + (1.0 - least) * side2 * side2 * side) * amount * smoothstep(-0.05, 0.15, up), 0.0, 1.0) * (1.0 - fogAmt));
}
#endif
)glsl";

constexpr const char* surface_call = R"glsl(
#ifndef NONWORLD
	mt2env_surface(color, N, directionalColor, specular, roughness, specRoughness);
#endif
)glsl";
constexpr const char* mirror_call = R"glsl(
#ifndef NONWORLD
	mt2env_mirror(result, V, fogAmt);
#endif
)glsl";
// Openings of the game's houses are pure black faces that stand upright.
constexpr const char* window_glsl = R"glsl(
#if defined(MT2ENV_SURFACE) && !defined(MT2ENV_BODY)
	if (mt2env.skyHorizon.w > 0.0 && frontColor.rgb == vec3(0.0) && abs(n.y) < 0.35)
	{
		vec2 home = worldPosition.xz * 0.11 + worldPosition.y * 0.07;
		float awake = smoothstep(0.34, 0.44, mt2env_noise(home)) * mt2env.skyHorizon.w;
		vec3 warm = mix(vec3(1.0, 0.60, 0.24), vec3(1.0, 0.80, 0.46), mt2env_noise(home * 3.0 + 4.0));
		color.rgb = mix(color.rgb, mix(warm, finalFogColor, finalFogFactor), awake);
		nowGlow = max(nowGlow, awake * 0.45 * (1.0 - finalFogFactor));
	}
#endif
)glsl";
constexpr const char* glow_glsl = R"glsl(
#ifndef NONWORLD
	float nowGlow = 0.2 * mt2env.glow.x;
#else
	float nowGlow = 0.2;
#endif
	)glsl";
// Puddles get long normals, which tell Radiance where water is.
constexpr const char* mark_glsl = R"glsl(
#if defined(RADIANCE_FRAME) && defined(MT2ENV_SURFACE)
	if (radiance.reflections.x > 0.0 && mt2env_water > 0.02) mungedN = 0.5 * ((3.0 + mt2env_water) * mt2env_normal + vec3(1.0));
#endif
	)glsl";

inline size_t single(const std::string& text, std::string_view anchor) {
    const auto at = text.find(anchor);
    return at != std::string::npos && text.find(anchor, at + 1) == std::string::npos ? at : std::string::npos;
}
inline bool put_block(std::string& text) {
    const auto version = text.find("#version");
    const auto end = version == std::string::npos ? version : text.find('\n', version);
    if (end == std::string::npos) return false;
    text.insert(end + 1, block_glsl);
    return true;
}
// Returns true when the shader was changed.
inline bool change(std::string& text) {
    constexpr std::string_view sunlight = "fragColor[0].rgba = directionalColor;", surroundings = "fragColor[1].rgba = ambientColor;";
    if (single(text, sunlight) != std::string::npos && single(text, surroundings) != std::string::npos) {
        std::string next = text;
        next.replace(next.find(sunlight), sunlight.size(), "fragColor[0].rgba = directionalColor * vec4(mt2env.sun.rgb, 1.0);");
        next.replace(next.find(surroundings), surroundings.size(), "fragColor[1].rgba = ambientColor * vec4(mt2env.ambient.rgb, 1.0);");
        if (!put_block(next)) return false;
        text = std::move(next);
        return true;
    }
    constexpr std::string_view function = "vec3 shade_detailed(vec3 color,", start = "\tsRGB2Linear(color.rgb);", lamp = "lightColor *= 1.0;",
                               finish = "\tresult = mix( result, linFogColor, fogAmt );";
    for (const auto anchor : {start, lamp, finish})
        if (single(text, anchor) == std::string::npos) return false;
    // A short version of the function for simple materials can stand before the full one.
    if (text.rfind(function, text.find(start)) == std::string::npos) return false;
    std::string next = text;
    next.insert(next.find(finish), mirror_call);
    next.insert(next.find(start) + start.size(), surface_call);
    const bool terrain = next.find("uniform sampler2D terrainNormalTexture;") != std::string::npos && next.find("rezAlpha") == std::string::npos;
    std::string helpers;
    if (terrain) helpers += "\n#define MT2ENV_TERRAIN\n";
    if (next.find("uniform float rezAlpha;") != std::string::npos) helpers += "\n#define MT2ENV_LIQUID\n";
    if (next.find("uniform vec4 colorSlot[8];") != std::string::npos) helpers += "\n#define MT2ENV_BODY\n";
    next.insert(next.rfind(function, next.find(start)), helpers + "\n#ifndef NONWORLD\n" + field_glsl + "#endif\n" + surface_glsl);
    next.replace(next.find(lamp), lamp.size(), "lightColor *= mt2env.ambient.w;");
    constexpr std::string_view window = "float nowGlow = (glow?1.0:0.0) + clamp( length(linearColor.rgb)/200.0, 0.0, 0.1 );";
    if (const auto at = single(next, window); at != std::string::npos && next.find("finalFogColor") != std::string::npos && next.find("vec4 color = frontColor;") != std::string::npos)
        next.insert(at + window.size(), window_glsl);
    constexpr std::string_view glow = "float nowGlow = 0.2;";
    for (size_t at = 0; (at = next.find(glow, at)) != std::string::npos;) {
        // The replacement holds the same words once more.
        next.replace(at, glow.size(), glow_glsl);
        at += std::string_view(glow_glsl).size();
    }
    constexpr std::string_view normals = "fragColor[2].rgba = vec4( mungedN, 1.0);";
    if (terrain)
        if (const auto at = single(next, normals); at != std::string::npos) next.insert(at, mark_glsl);
    if (!put_block(next)) return false;
    text = std::move(next);
    return true;
}
}
}
