// Shaders that draw the clouds as bodies of vapor: a ray through each pixel collects light on its way through them.
#pragma once

namespace environment::cloud_glsl {
constexpr const char* screen_vertex = R"glsl(#version 330 core
out vec2 uv;
void main()
{
	uv = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
	gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

// Two repeating patterns of round cells in one volume. Red: large heaps. Green: small curls for the edges.
constexpr const char* noise_fragment = R"glsl(#version 330 core
in vec2 uv;
out vec2 result;
uniform float slice;

vec3 hash(vec3 p)
{
	uvec3 q = uvec3(ivec3(p) + 64) * uvec3(1597334673u, 3812015801u, 2798796415u);
	uint n = q.x ^ q.y ^ q.z;
	return vec3(n * uvec3(1597334673u, 3812015801u, 2798796415u)) / 4294967295.0;
}
// 1 in the middle of a cell, 0 far from all of them.
float cells(vec3 p, float count)
{
	p *= count;
	vec3 i = floor(p), f = p - i;
	float best = 9.0;
	for (int x = -1; x <= 1; x++) for (int y = -1; y <= 1; y++) for (int z = -1; z <= 1; z++)
	{
		vec3 o = vec3(x, y, z), d = o + hash(mod(i + o, count)) - f;
		best = min(best, dot(d, d));
	}
	return clamp(1.0 - sqrt(best), 0.0, 1.0);
}
float slopes(vec3 p, float count)
{
	p *= count;
	vec3 i = floor(p), f = p - i, u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
	float sum = 0.0;
	for (int x = 0; x <= 1; x++) for (int y = 0; y <= 1; y++) for (int z = 0; z <= 1; z++)
	{
		vec3 o = vec3(x, y, z), w = mix(1.0 - u, u, o);
		sum += w.x * w.y * w.z * dot(hash(mod(i + o, count)) * 2.0 - 1.0, f - o);
	}
	return sum;
}
void main()
{
	vec3 p = vec3(uv, slice);
	float heap = cells(p, 4.0) * 0.60 + cells(p, 8.0) * 0.27 + cells(p, 16.0) * 0.13;
	float drift = slopes(p, 3.0) * 0.6 + slopes(p, 6.0) * 0.3;
	float curl = cells(p + 0.37, 7.0) * 0.58 + cells(p + 0.37, 14.0) * 0.28 + cells(p + 0.37, 28.0) * 0.14;
	result = vec2(clamp((heap - 0.40) * 2.3 + 0.5 + drift * 0.35, 0.0, 1.0), clamp((curl - 0.40) * 2.1 + 0.5, 0.0, 1.0));
}
)glsl";

// The names of the values that Renderer::fill in clouds.h writes.
constexpr const char* values = R"glsl(
uniform vec4 c[48];
#define eye c[0].xyz
#define seconds c[0].w
#define rightWay c[1].xyz
#define depthScale c[1].w
#define upWay c[2].xyz
#define depthShift c[2].w
#define forwardWay c[3].xyz
#define farthest c[3].w
#define sunWay c[4].xyz
#define flash c[4].w
#define sunColor c[5].rgb
#define stepCount c[5].w
#define topLight c[6].rgb
#define flashPlace c[6].w
#define baseLight c[7].rgb
#define hazeColor c[8].rgb
#define layerBase c[9].x
#define layerHeight c[9].y
#define layerThick c[9].z
#define layerDark c[9].w
#define mapOrigin c[10].xy
#define mapScale c[10].z
#define bodyCount c[10].w
#define hole c[11]
#define driftNow c[12].xy
#define coverNow c[12].z
#define layerFade c[12].w
#define smallSize c[13]
#define nearFade c[14].xy
#define wideGroups c[14].z
#define body(i) c[16 + (i)]
#define bodyLook(i) c[24 + (i)]
#define bodyTone(i) c[32 + (i)]
#define bodyFall(i) c[40 + (i)]
)glsl";

// Where the layer has clouds, seen from above, so that the rays read it cheaply. Its points move with the wind, so the
// clouds keep their shape while the camera or the wind moves.
constexpr const char* map_fragment = R"glsl(
in vec2 uv;
out float result;
// The noise lies on a square grid, so its edges run along the axes. Each layer is turned, and a slow bend of the place hides the rest of the grid.
float groups(vec2 q)
{
	const mat2 turn = mat2(0.80, 0.60, -0.60, 0.80);
	q += (vec2(mt2env_noise(turn * q * 0.21 + 5.1), mt2env_noise(turn * q * 0.21 + 19.7)) - 0.5) * 5.0;
	vec2 a = turn * q, b = turn * a, d = turn * b;
	return mt2env_noise(a * 0.15 + 3.7) * 0.50 + mt2env_noise(b * 0.36 + 1.3) * 0.27 + mt2env_noise(d * 0.85 + 8.9) * 0.15 + mt2env_noise(q * 2.10 + 2.2) * 0.08;
}
void main()
{
	vec2 p = mapOrigin + uv / mapScale + driftNow, q = p / 150.0;
	// From far above, single clouds are only dots. There the wide groups have the say.
	float wide = groups(q);
	float there = mt2env_covered(mix(mt2env_heaps(p), wide, wideGroups), coverNow, 0.22);
	vec2 edge = smoothstep(0.0, 0.05, min(uv, 1.0 - uv));
	result = clamp((there - 0.32) * 1.47, 0.0, 1.0) * edge.x * edge.y;
}
)glsl";

constexpr const char* cloud_fragment = R"glsl(
in vec2 uv;
out vec4 result;
uniform sampler2D sceneDepth;
uniform sampler3D noise;
uniform sampler2D map;

const float density = 0.075;
vec3 light = vec3(0.0);
float clear = 1.0, cut = 0.0;

float saturate(float v) { return clamp(v, 0.0, 1.0); }

float layerAt(vec3 p, float lod, bool fine)
{
	float h = (p.y - layerBase) / layerHeight;
	if (h <= 0.0 || h >= 1.0) return 0.0;
	float there = textureLod(map, (p.xz - mapOrigin) * mapScale, 0.0).r - cut;
	if (there < 0.01) return 0.0;
	vec3 q = vec3(p.x + driftNow.x, p.y * 1.25 - seconds * 0.7, p.z + driftNow.y);
	// From far above, the heaps of nearby clouds are small bumps that repeat. There larger heaps give the form, and those become their curls.
	// Each pattern is read only where it counts, because this runs many times for each pixel.
	vec2 near = fine || wideGroups < 1.0 ? textureLod(noise, q / 240.0, lod).rg : vec2(0.0);
	float n = near.r, rise = wideGroups < 1.0 ? textureLod(noise, vec3(q.x, 0.0, q.z) / 600.0, 0.0).r : 0.0;
	if (wideGroups > 0.0)
	{
		vec3 w = vec3(q.x * 0.8 - q.z * 0.6, q.y * 0.7, q.x * 0.6 + q.z * 0.8);
		n = mix(n, textureLod(noise, w / 1370.0, max(lod - 2.5, 0.0)).r, wideGroups);
		rise = mix(rise, textureLod(noise, vec3(w.x, 400.0, w.z) / 3100.0, 0.0).r, wideGroups);
	}
	// A flat base, and heaps that rise higher in the middle of a cloud. The large ones stay below the end of the layer, which would cut them flat.
	float tall = there * mix(0.45 + 0.75 * rise, 0.12 + 0.74 * rise, wideGroups);
	float form = there * smoothstep(0.0, 0.10, h) * (1.0 - smoothstep(tall * 0.45, tall + 0.12, h));
	float d = form * 1.55 - (1.0 - n) * 1.05;
	if (fine && d > -0.10 && d < 0.60)
	{
		float curl = wideGroups < 1.0 ? mix(textureLod(noise, q / 60.0 + vec3(0.0, seconds * 0.004, 0.0), lod).g, near.g, wideGroups) : near.g;
		d -= (1.0 - curl) * 0.34 * (1.0 - 0.6 * saturate(d));
	}
	return saturate(d * 5.0) * layerThick;
}

// One cloud of the player: a few heaps that stand together on a flat base.
float bodyAt(int i, vec3 p, float lod, bool fine)
{
	vec4 at = body(i), look = bodyLook(i);
	vec3 q = (p - at.xyz) / vec3(at.w, look.x, at.w);
	if (q.y <= 0.0 || q.y >= 1.05 || dot(q.xz, q.xz) > 1.25) return 0.0;
	float s = 1.0 - length((q - vec3(0.0, 0.40, 0.0)) / vec3(0.60, 0.62, 0.60));
	for (int k = 0; k < 6; k++)
	{
		vec3 luck = fract(sin(vec3(look.w * 3.7 + float(k) * 2.3, look.w * 5.1 + float(k) * 4.9, look.w * 8.3 + float(k) * 7.7)) * vec3(43.7, 91.3, 67.1));
		float a = look.w + float(k) * 1.0472 + luck.x * 0.9, wide = 0.30 + 0.22 * luck.y;
		vec3 o = vec3(cos(a), 0.0, sin(a)) * (0.42 + 0.24 * luck.z);
		o.y = 0.16 + wide * 0.36;
		s = max(s, 1.0 - length((q - o) / vec3(wide, wide * 1.10, wide)));
	}
	vec3 r = vec3(p.x - at.x, (p.y - at.y) * 1.15 - seconds * 0.5, p.z - at.z) + look.w * 91.0;
	float size = 1.0 / (at.w * 2.3);
	float n = textureLod(noise, r * size, lod).r;
	float d = s * 1.35 + n * 0.85 - 0.62;
	if (fine && d > -0.05 && d < 0.6) d -= (1.0 - textureLod(noise, r * size * 3.2, lod).g) * 0.36 * (1.0 - 0.6 * saturate(d));
	return saturate(d * 4.8) * smoothstep(0.0, 0.10, q.y);
}
float at(int which, vec3 p, float lod, bool fine) { return which < 0 ? layerAt(p, lod, fine) : bodyAt(which, p, lod, fine); }

void march(int which, float begin, float end, vec3 way, float jitter)
{
	float dist = length(way);
	if (end <= begin) return;
	int count = int(stepCount);
	float size = which < 0 ? layerHeight : bodyLook(which).x;
	// Close steps nearby, wider ones far away.
	float pace = max((end - begin) / float(count) * 0.62, (which < 0 ? 4.3 + 4.2 * wideGroups : size * 0.045) / dist);
	float t = begin + pace * jitter;
	// The large heaps of the view from far above are thinner, so that several steps make their surface.
	float thick = density * (which < 0 ? 1.0 / (1.0 + 1.5 * wideGroups) : 70.0 / max(size, 20.0));
	vec3 tone = which < 0 ? vec3(1.0) : bodyTone(which).rgb;
	float strength = which < 0 ? layerFade : bodyLook(which).y, dark = which < 0 ? layerDark : bodyLook(which).z;
	float spark = which < 0 ? flash * layerDark * 0.8 : bodyTone(which).w * 0.7;
	float toSun = dot(way / dist, sunWay);
	// Vapor sends most light onward. Edges in front of the sun shine.
	float phase = 0.78 + 0.55 * pow(saturate(toSun * 0.5 + 0.5), 6.0) + 1.6 * pow(saturate(toSun), 24.0);
	float open = 1.0;
	for (int i = 0; i < count * 2 && t < end && open > 0.02; i++)
	{
		vec3 p = eye + way * t;
		float lod = max(0.0, log2(t * dist / 900.0));
		float d = at(which, p, lod, true) * smoothstep(nearFade.x, nearFade.y, t * dist) * (1.0 - smoothstep(0.70, 1.0, t * dist / farthest));
		if (d <= 0.001) { t += pace * 1.35; pace *= 1.012; continue; }
		// How much vapor lies between this point and the sun.
		float reach = size * 0.07, way_sun = 0.0, behind = 0.0;
		for (int k = 0; k < 4; k++)
		{
			way_sun += reach;
			behind += at(which, p + sunWay * way_sun, lod + 1.0, false) * reach;
			way_sun += reach; reach *= 1.75;
		}
		behind *= thick * (1.0 + 1.3 * dark);
		// Light that is scattered often reaches deeper than direct light.
		float lit = 0.70 * exp(-behind * 1.10) + 0.30 * exp(-behind * 0.26);
		float h = saturate((p.y - (which < 0 ? layerBase : body(which).y)) / size);
		// The clear steps of light that the game's own models show.
		lit = mix(lit, smoothstep(0.15, 0.80, lit), 0.55);
		float fold = 0.50 + 0.50 * saturate(1.0 - d * 0.80 + h * 0.35);
		vec3 around = mix(baseLight, topLight, smoothstep(0.0, 0.85, h)) * fold;
		vec3 color = (sunColor * lit * phase + around) * tone * mix(vec3(1.0), vec3(0.40, 0.46, 0.58) + 0.26 * h, dark);
		if (spark > 0.01)
		{
			// Lightning lights up single heaps from the inside.
			float near = which < 0 ? smoothstep(0.52, 0.80, textureLod(noise, vec3(p.xz / 1100.0, flashPlace), 0.0).r) : 1.0;
			color += vec3(0.75, 0.82, 1.0) * spark * near * (1.15 - h) * (0.5 + 0.9 * exp(-behind * 0.4));
		}
		color = mix(color, hazeColor, 0.8 * smoothstep(0.35, 1.0, t * dist / farthest));
		float part = 1.0 - exp(-d * thick * pace * dist);
		light += clear * open * part * color * strength;
		open *= 1.0 - part;
		t += pace; pace *= 1.012;
	}
	clear *= 1.0 - (1.0 - open) * strength;
}

vec2 between(float low, float high, vec3 way)
{
	if (abs(way.y) < 1e-4) return eye.y > low && eye.y < high ? vec2(0.0, 1e6) : vec2(1.0, 0.0);
	vec2 t = (vec2(low, high) - eye.y) / way.y;
	return vec2(max(min(t.x, t.y), 0.0), max(t.x, t.y));
}
void drawLayer(vec3 way, float scene, float jitter)
{
	if (layerFade * coverNow < 0.005) return;
	vec2 t = between(layerBase, layerBase + layerHeight, way);
	// The clouds dissolve where the player looks.
	if (way.y < -1e-4)
	{
		vec2 p = eye.xz + way.xz * (layerBase + layerHeight * 0.5 - eye.y) / way.y;
		float uneven = textureLod(noise, vec3(p + driftNow, 0.0) / 600.0, 0.0).r;
		cut = (1.0 - smoothstep(hole.z, hole.w, distance(p, hole.xy) * (0.80 + 0.40 * uneven))) * 1.15;
		if (cut >= 1.0) return;
	}
	march(-1, t.x, min(min(t.y, scene), farthest / length(way)), way, jitter);
}

// The part of the way inside of an upright round column.
vec2 insideColumn(vec4 a, float size, vec3 way, vec2 t)
{
	vec2 from = eye.xz - a.xz;
	float qa = dot(way.xz, way.xz), qb = dot(from, way.xz), qc = dot(from, from) - a.w * a.w * size;
	if (qa < 1e-6) return qc > 0.0 ? vec2(1.0, 0.0) : t;
	float root = qb * qb - qa * qc;
	if (root <= 0.0) return vec2(1.0, 0.0);
	root = sqrt(root);
	return vec2(max(t.x, (-qb - root) / qa), min(t.y, (-qb + root) / qa));
}
// Rain and snow between a cloud and the ground.
void fall(int i, vec3 way, float scene, float jitter)
{
	vec4 a = body(i), much = bodyFall(i);
	if (much.x + much.y < 0.01) return;
	float dist = length(way), top = a.y + bodyLook(i).x * 0.15;
	vec2 t = insideColumn(a, 0.90, way, between(much.z, top, way));
	t.y = min(t.y, scene);
	if (t.y <= t.x) return;
	float pace = (t.y - t.x) / 10.0, snow = much.y / (much.x + much.y);
	// From above, the way through the column is much longer than from the side.
	float thick = 0.0110 * mix(1.0, 0.16, abs(way.y) / dist) * (much.x + much.y);
	vec3 color = mix(baseLight, topLight, 0.7) * mix(1.15, 1.5, snow) + sunColor * mix(0.16, 0.42, snow);
	for (int k = 0; k < 10; k++)
	{
		vec3 p = eye + way * (t.x + pace * (float(k) + jitter));
		float h = (p.y - much.z) / (top - much.z), r = length(p.xz - a.xz) / a.w;
		vec3 q = vec3(p.x + p.y * 0.06, p.y, p.z) + bodyLook(i).w * 37.0;
		float streak = textureLod(noise, vec3(q.x / 95.0, (q.y + seconds * mix(120.0, 14.0, snow)) / mix(900.0, 260.0, snow), q.z / 95.0), 0.0).g;
		float d = (1.0 - smoothstep(0.45, 0.94, r)) * mix(0.25, 1.3, smoothstep(0.30, 0.75, streak)) * mix(0.55, 1.0, h);
		d *= smoothstep(nearFade.x, nearFade.y, (t.x + pace * float(k)) * dist);
		float part = 1.0 - exp(-d * thick * pace * dist);
		light += clear * part * color;
		clear *= 1.0 - part;
	}
}

void main()
{
	vec2 screen = uv * 2.0 - 1.0;
	vec3 way = forwardWay + rightWay * screen.x + upWay * screen.y;  // for one unit of depth
	float raw = texelFetch(sceneDepth, ivec2(uv * vec2(textureSize(sceneDepth, 0))), 0).r;
	float scene = raw >= 1.0 ? 1e6 : depthScale / (raw * 2.0 - 1.0 - depthShift);
	vec2 pixel = gl_FragCoord.xy;
	// Four neighbors start at different quarters of a step. The last pass takes the mean of them, so no steps show.
	ivec2 cell = ivec2(pixel) & 1;
	float jitter = (float((cell.x ^ cell.y) * 2 + cell.y) + fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))))) * 0.25;
	bool above = eye.y > layerBase + layerHeight * 0.5;
	if (above) drawLayer(way, scene, jitter);
	// The bodies come sorted, the nearest one first.
	for (int i = 0; i < int(bodyCount) && clear > 0.02; i++)
	{
		vec4 a = body(i);
		if (way.y > 0.0) fall(i, way, scene, jitter);
		if (bodyLook(i).y > 0.01)
		{
			vec2 t = insideColumn(a, 1.25, way, between(a.y, a.y + bodyLook(i).x * 1.05, way));
			march(i, t.x, min(t.y, scene), way, jitter);
		}
		if (way.y <= 0.0) fall(i, way, scene, jitter);
	}
	if (!above) drawLayer(way, scene, jitter);
	result = vec4(light, 1.0 - clear);
}
)glsl";

// Lays the small picture of the clouds over the full one. Pixels at another depth do not mix, so edges in front stay sharp.
constexpr const char* over_fragment = R"glsl(
in vec2 uv;
out vec4 result;
uniform sampler2D sceneDepth;
uniform sampler2D clouds;

float deep(vec2 at)
{
	ivec2 size = textureSize(sceneDepth, 0);
	float raw = texelFetch(sceneDepth, clamp(ivec2(at * vec2(size)), ivec2(0), size - 1), 0).r;
	return raw >= 1.0 ? 1e6 : depthScale / (raw * 2.0 - 1.0 - depthShift);
}
vec3 toDisplay(vec3 v) { return mix(v * 12.92, 1.055 * pow(max(v, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055, greaterThan(v, vec3(0.0031308))); }
void main()
{
	// Most pixels have no cloud near them.
	vec2 wide = smallSize.zw * 1.25;
	float any = textureLod(clouds, uv - wide, 0.0).a + textureLod(clouds, uv + wide, 0.0).a + textureLod(clouds, uv + vec2(wide.x, -wide.y), 0.0).a + textureLod(clouds, uv + vec2(-wide.x, wide.y), 0.0).a;
	if (any < 0.002) discard;
	float here = deep(uv), sum = 0.0;
	vec2 place = uv * smallSize.xy, middle = floor(place) + 0.5;
	vec4 all = vec4(0.0);
	for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++)
	{
		vec2 there = clamp(middle + vec2(x, y), vec2(0.5), smallSize.xy - 0.5), far = abs(middle + vec2(x, y) - place);
		// The filter is two pixels wide, so it takes each of the four ray starts with the same share.
		float weight = clamp(1.5 - far.x, 0.0, 1.0) * clamp(1.5 - far.y, 0.0, 1.0) + 0.0001, depth = deep(there * smallSize.zw);
		weight /= 0.02 + abs(depth - here) / max(min(depth, here), 1.0);
		all += texelFetch(clouds, ivec2(there), 0) * weight;
		sum += weight;
	}
	all /= sum;
	if (all.a < 0.002) discard;
	vec3 color = all.rgb / all.a;
	color = color / (1.0 + 0.22 * color * color);
	result = vec4(toDisplay(clamp(color, 0.0, 1.0)) * all.a, all.a);
}
)glsl";
}
