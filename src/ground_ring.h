// Circles that lie on the ground of the world like light. They follow hills and houses, because each pixel looks up in
// the depth of the finished picture which place it shows. Costs nothing while there is no circle.
#pragma once
#include "clouds.h"

namespace environment::rings {
constexpr int most = 12;
struct Ring {
    float x = 0, z = 0, radius = 45;
    Color color{1, 1, 1};
    float line = 1;    // strength of the line
    float fill = 0;    // strength of the area inside
    float dashes = 0;  // how far the line breaks up into turning pieces
};
struct Set {
    int count = 0;
    float seconds = 0;
    std::array<Ring, most> ring;
    void add(const Ring& r) {
        if (count < most) ring[size_t(count++)] = r;
    }
};

constexpr const char* fragment = R"glsl(#version 330 core
in vec2 uv;
out vec4 result;
uniform sampler2D sceneDepth;
uniform vec4 c[28];
uniform float seconds_of_turn;

void main()
{
	ivec2 size = textureSize(sceneDepth, 0);
	float raw = texelFetch(sceneDepth, clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1), 0).r;
	if (raw >= 1.0) discard;
	float depth = c[1].w / (raw * 2.0 - 1.0 - c[2].w);
	vec2 screen = uv * 2.0 - 1.0;
	vec3 way = c[3].xyz + c[1].xyz * screen.x + c[2].xyz * screen.y;
	vec2 place = c[0].xz + way.xz * depth;
	// A line is as wide as its pixels when the view is far away.
	float pixel = depth * c[3].w;
	vec3 light = vec3(0.0);
	float cover = 0.0;
	for (int i = 0; i < int(c[0].w); i++)
	{
		vec4 at = c[4 + i * 2], tone = c[5 + i * 2];
		vec2 from = place - at.xy;
		float away = length(from), wide = max(0.7, pixel * 2.4), edge = away - at.z;
		if (edge > wide * 6.0) continue;
		float line = 1.0 - smoothstep(wide * 0.5, wide * 0.5 + pixel * 1.5 + 0.05, abs(edge));
		float dashes = fract(at.w), share = floor(at.w) / 255.0;
		if (dashes > 0.0)
		{
			float turn = (atan(from.y, from.x) / 6.2831853 + seconds_of_turn) * 28.0;
			float piece = smoothstep(0.18, 0.26, abs(fract(turn) - 0.5));
			line *= mix(1.0, piece, min(dashes * 2.0, 1.0));
		}
		float inside = edge < 0.0 ? 1.0 : 0.0;
		float glow = exp(-abs(edge) / (wide * 2.5)) * 0.35 + inside * exp(edge / (at.z * 0.22)) * 0.30;
		float a = clamp(line * tone.a + (glow * tone.a + inside * 0.35) * share, 0.0, 1.0);
		// A thin dark rim keeps the line visible on bright grass and sand.
		float rim = (1.0 - smoothstep(wide * 0.5, wide * 1.3 + pixel, abs(edge))) * 0.45 * tone.a;
		light *= 1.0 - rim;
		cover = mix(cover, 1.0, rim);
		light = mix(light, tone.rgb, a);
		cover = mix(cover, 1.0, a);
	}
	if (cover < 0.004) discard;
	result = vec4(light, cover);
}
)glsl";

class Renderer {
public:
    void draw(const Set& set, const clouds::Camera& camera, const clouds::Target& to) {
        float c[28][4]{};
        if (!set.count || !clouds::rays(camera, c)) return;
        const clouds::Saved saved;
        if (!program_) create();
        const auto put = [&c](int row, float x, float y, float z, float w) { c[row][0] = x; c[row][1] = y; c[row][2] = z; c[row][3] = w; };
        c[0][3] = float(set.count);
        c[3][3] = 2 / (camera.projection[5] * float(to.height));  // width of a pixel at distance 1
        for (int i = 0; i < set.count; ++i) {
            const auto& r = set.ring[size_t(i)];
            put(4 + i * 2, r.x, r.z, r.radius, std::floor(clamp01(r.fill) * 255) + std::min(clamp01(r.dashes), 0.99f));
            put(5 + i * 2, r.color.r, r.color.g, r.color.b, r.line);
        }
        using namespace clouds::gl;
        for (const GLenum key : {GL_DEPTH_TEST, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST, GL_FRAMEBUFFER_SRGB}) glDisable(key);
        glDepthMask(GL_FALSE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        glEnable(GL_BLEND);
        BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        BlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        BindVertexArray(vertices_);
        BindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
        FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, to.color, 0);
        if (const GLenum state = CheckFramebufferStatus(GL_FRAMEBUFFER); state != GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("The graphics driver cannot draw the circles, state " + std::to_string(state));
        glViewport(0, 0, to.width, to.height);
        UseProgram(program_);
        Uniform4fv(GetUniformLocation(program_, "c"), 28, &c[0][0]);
        Uniform1f(GetUniformLocation(program_, "seconds_of_turn"), std::fmod(set.seconds * 0.012f, 1.f));
        ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, to.depth);
        Uniform1i(GetUniformLocation(program_, "sceneDepth"), 0);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

private:
    void create() {
        program_ = clouds::Renderer::program(fragment);
        clouds::gl::GenVertexArrays(1, &vertices_);
        clouds::gl::GenFramebuffers(1, &framebuffer_);
    }
    GLuint program_ = 0, vertices_ = 0, framebuffer_ = 0;
};
}
