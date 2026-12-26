// Draws the clouds over the finished picture of the world, before the game draws its user interface.
#pragma once
#include "cloud_shaders.h"
#include "sky.h"
#include "world_shaders.h"
#include <windows.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace environment::clouds {
#define ENVIRONMENT_GL(X) \
    X(ACTIVETEXTURE, ActiveTexture) X(ATTACHSHADER, AttachShader) X(BINDFRAMEBUFFER, BindFramebuffer) X(BINDSAMPLER, BindSampler) X(BINDVERTEXARRAY, BindVertexArray) \
    X(BLENDEQUATIONSEPARATE, BlendEquationSeparate) X(BLENDFUNCSEPARATE, BlendFuncSeparate) X(CHECKFRAMEBUFFERSTATUS, CheckFramebufferStatus) \
    X(COMPILESHADER, CompileShader) X(CREATEPROGRAM, CreateProgram) X(CREATESHADER, CreateShader) X(DELETESHADER, DeleteShader) \
    X(FRAMEBUFFERTEXTURE2D, FramebufferTexture2D) X(FRAMEBUFFERTEXTURELAYER, FramebufferTextureLayer) X(GENERATEMIPMAP, GenerateMipmap) \
    X(GENFRAMEBUFFERS, GenFramebuffers) X(GENQUERIES, GenQueries) X(GETQUERYOBJECTIV, GetQueryObjectiv) X(GETQUERYOBJECTUI64V, GetQueryObjectui64v) X(QUERYCOUNTER, QueryCounter) X(GENVERTEXARRAYS, GenVertexArrays) X(GETFRAMEBUFFERATTACHMENTPARAMETERIV, GetFramebufferAttachmentParameteriv) \
    X(GETPROGRAMINFOLOG, GetProgramInfoLog) X(GETPROGRAMIV, GetProgramiv) X(GETSHADERINFOLOG, GetShaderInfoLog) X(GETSHADERIV, GetShaderiv) \
    X(GETUNIFORMFV, GetUniformfv) X(GETUNIFORMLOCATION, GetUniformLocation) X(LINKPROGRAM, LinkProgram) X(SHADERSOURCE, ShaderSource) X(TEXIMAGE3D, TexImage3D) \
    X(UNIFORM1F, Uniform1f) X(UNIFORM1I, Uniform1i) X(UNIFORM4FV, Uniform4fv) X(USEPROGRAM, UseProgram)
namespace gl {
#define X(TYPE, NAME) inline PFNGL##TYPE##PROC NAME = nullptr;
ENVIRONMENT_GL(X)
#undef X
inline void load() {
#define X(TYPE, NAME) \
    NAME = reinterpret_cast<PFNGL##TYPE##PROC>(reinterpret_cast<void*>(wglGetProcAddress("gl" #NAME))); \
    if (!NAME) throw std::runtime_error("OpenGL function missing: gl" #NAME);
    ENVIRONMENT_GL(X)
#undef X
}
}

enum class Quality { Fast, High, Automatic };
// Buildings reach 70 units and mountains 210. The game's own clouds hang between 400 and 500. While the player builds, the
// camera is far below that. Beyond a distance of about 650, it comes out above the clouds.
constexpr float layer_base = 420, layer_height = 95, body_base = 390, farthest = 3200;
// The clouds show only from above. While the player builds, the camera is below them, and only their shadows, the light and
// the rain tell of them. The game lets the camera go up to a distance of 20000, and the clouds stay in view all the way.
inline float shown_from(float height) { return smooth(layer_base + layer_height + 25, layer_base + layer_height + 230, height); }
struct Body {
    float x = 0, base = 0, z = 0, radius = 45, height = 40, strength = 1, dark = 0, seed = 0, flash = 0;
    float ground = 0, rain = 0, snow = 0;
    Color tone{1, 1, 1};
};
// Everything about the clouds of one moment, in the units of the world.
struct Scene {
    bool visible = false;
    float seconds = 0, flash = 0, flash_place = 0;
    std::array<float, 3> sun{0, 1, 0}, target{};
    Color sun_color, top, base, haze;
    float cover = 0, thick = 1, dark = 0, layer_strength = 0, drift_x = 0, drift_z = 0;
    int bodies = 0;
    Quality quality = Quality::High;
    std::array<Body, max_spots> body;
};

inline Color linear(Color c) { return {std::pow(c.r, 2.2f), std::pow(c.g, 2.2f), std::pow(c.b, 2.2f)}; }
// The light on the clouds follows the light on the world.
inline void look(Scene& s, const Light& light, const Weather& weather, float flash) {
    const float low = 1 - smooth(0.05f, 0.45f, std::abs(light.height));
    // The factors of the light also hold what the clouds take from the ground. The upper side of a cloud keeps it.
    const float kept = 1 - 0.72f * weather.cover * weather.density * (0.45f + 0.55f * light.daylight) * (0.45f + 0.55f * std::max({weather.rain, weather.snow, weather.fog}));
    s.sun_color = Color{0.98f, 0.91f, 0.78f} * light.sun * (1 / std::max(kept, 0.3f)) * mix(1.f, 1.15f, low * light.daylight);
    s.top = Color{0.19f, 0.28f, 0.50f} * mix(Color{0.10f, 0.13f, 0.24f}, Color{1, 1, 1}, light.daylight) + linear(light.glow) * 0.8f;
    s.base = Color{0.12f, 0.17f, 0.35f} * mix(Color{0.09f, 0.11f, 0.20f}, Color{1, 1, 1}, light.daylight) + linear(light.glow) * 1.6f;
    s.haze = linear(Color{0.62f, 0.78f, 0.88f} * light.horizon + light.glow);
    s.flash = flash;
    s.dark = clamp01(weather.storm * 0.40f + weather.rain * 0.55f + weather.snow * 0.12f);
    s.thick = 0.75f + 0.5f * weather.density;
    s.cover = weather.cover;
}

// The cloud that the player has made. It stands above the ground at this place.
inline Body body_of(Kind kind, float x, float ground, float z, float radius, float strength, float seed, float flash) {
    Body b;
    const bool storm = kind == Kind::Storm, snow = kind == Kind::Snow;
    b.x = x; b.z = z; b.ground = ground; b.base = std::max(body_base, ground + 250); b.radius = radius * 1.12f; b.strength = strength; b.seed = seed; b.flash = flash;
    b.height = std::clamp(radius * (storm ? 1.25f : 0.85f), 16.f, 110.f);
    b.rain = snow ? 0 : (storm ? 1.25f : 1.f) * strength; b.snow = snow ? strength : 0;
    b.dark = storm ? 0.80f : snow ? 0 : 0.38f;
    if (snow) b.tone = {1.04f, 1.05f, 1.08f};
    return b;
}

struct Camera {
    std::array<float, 16> view{}, projection{};
};
// Writes the rays of the view into the first four rows: eye, right, up and forward. The fourth values of rows 1 and 2 turn
// a depth into a distance. Returns false when the picture has no perspective, as a small map.
inline bool rays(const Camera& camera, float (*c)[4]) {
    const auto& v = camera.view;
    const auto& p = camera.projection;
    if (p[11] != 1 || p[15] != 0 || !p[0] || !p[5]) return false;
    for (size_t i = 0; i < 3; ++i) {
        c[0][i] = -(v[i * 4] * v[12] + v[i * 4 + 1] * v[13] + v[i * 4 + 2] * v[14]);
        c[1][i] = v[i * 4] / p[0]; c[2][i] = v[i * 4 + 1] / p[5]; c[3][i] = v[i * 4 + 2];
    }
    c[1][3] = p[14]; c[2][3] = p[10];
    return true;
}
struct Target {
    GLuint color = 0, depth = 0;
    int width = 0, height = 0;
};

// Everything the passes change, put back at the end. The game keeps its own record of this state.
class Saved {
public:
    Saved() {
        glGetIntegerv(GL_CURRENT_PROGRAM, &program_); glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertices_); glGetIntegerv(GL_ACTIVE_TEXTURE, &active_);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_); glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_); glGetIntegerv(GL_VIEWPORT, viewport_);
        glGetIntegerv(GL_POLYGON_MODE, polygon_);
        constexpr GLenum names[]{GL_BLEND_SRC_RGB, GL_BLEND_DST_RGB, GL_BLEND_SRC_ALPHA, GL_BLEND_DST_ALPHA, GL_BLEND_EQUATION_RGB, GL_BLEND_EQUATION_ALPHA};
        for (int i = 0; i < 6; ++i) glGetIntegerv(names[i], &blend_[i]);
        glGetBooleanv(GL_COLOR_WRITEMASK, color_); glGetBooleanv(GL_DEPTH_WRITEMASK, &depth_);
        for (size_t i = 0; i < std::size(switches); ++i) on_[i] = glIsEnabled(switches[i]);
        for (int i = 0; i < units; ++i) {
            gl::ActiveTexture(GL_TEXTURE0 + i);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &flat_[i]); glGetIntegerv(GL_TEXTURE_BINDING_3D, &deep_[i]); glGetIntegerv(GL_SAMPLER_BINDING, &sampler_[i]);
            gl::BindSampler(GLuint(i), 0);
        }
    }
    ~Saved() {
        for (int i = 0; i < units; ++i) {
            gl::ActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(GL_TEXTURE_2D, GLuint(flat_[i])); glBindTexture(GL_TEXTURE_3D, GLuint(deep_[i])); gl::BindSampler(GLuint(i), GLuint(sampler_[i]));
        }
        gl::ActiveTexture(GLenum(active_));
        for (size_t i = 0; i < std::size(switches); ++i) if (on_[i]) glEnable(switches[i]); else glDisable(switches[i]);
        gl::BlendFuncSeparate(GLenum(blend_[0]), GLenum(blend_[1]), GLenum(blend_[2]), GLenum(blend_[3]));
        gl::BlendEquationSeparate(GLenum(blend_[4]), GLenum(blend_[5]));
        glColorMask(color_[0], color_[1], color_[2], color_[3]); glDepthMask(depth_);
        glPolygonMode(GL_FRONT_AND_BACK, GLenum(polygon_[0]));
        gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(draw_)); gl::BindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(read_));
        glViewport(viewport_[0], viewport_[1], viewport_[2], viewport_[3]);
        gl::BindVertexArray(GLuint(vertices_)); gl::UseProgram(GLuint(program_));
    }
    Saved(const Saved&) = delete;
    Saved& operator=(const Saved&) = delete;

private:
    static constexpr int units = 3;
    static constexpr GLenum switches[] = {GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST, GL_FRAMEBUFFER_SRGB};
    GLint program_ = 0, vertices_ = 0, active_ = 0, draw_ = 0, read_ = 0, viewport_[4]{}, polygon_[2]{}, blend_[6]{}, flat_[units]{}, deep_[units]{}, sampler_[units]{};
    GLboolean color_[4]{}, depth_ = GL_TRUE, on_[std::size(switches)]{};
};

class Renderer {
public:
    static GLuint shader(GLenum kind, const std::string& text) {
        const GLuint id = gl::CreateShader(kind);
        const char* const p = text.c_str();
        GLint good = 0;
        gl::ShaderSource(id, 1, &p, nullptr);
        gl::CompileShader(id);
        gl::GetShaderiv(id, GL_COMPILE_STATUS, &good);
        if (!good) {
            char cause[2048]{};
            gl::GetShaderInfoLog(id, sizeof cause, nullptr, cause);
            throw std::runtime_error(std::string("Cloud shader: ") + cause);
        }
        return id;
    }
    static GLuint program(const std::string& fragment, const std::string& vertex = cloud_glsl::screen_vertex) {
        const GLuint id = gl::CreateProgram(), parts[]{shader(GL_VERTEX_SHADER, vertex), shader(GL_FRAGMENT_SHADER, fragment)};
        for (const auto part : parts) gl::AttachShader(id, part);
        gl::LinkProgram(id);
        for (const auto part : parts) gl::DeleteShader(part);
        GLint good = 0;
        gl::GetProgramiv(id, GL_LINK_STATUS, &good);
        if (!good) {
            char cause[2048]{};
            gl::GetProgramInfoLog(id, sizeof cause, nullptr, cause);
            throw std::runtime_error(std::string("Cloud program: ") + cause);
        }
        return id;
    }
    void create() {
        const Saved saved;
        gl::GenVertexArrays(1, &vertices_);
        gl::GenFramebuffers(1, &framebuffer_);
        gl::GenQueries(clocks * 2, clock_);
        const std::string head = std::string("#version 330 core\n") + cloud_glsl::values;
        noise_program_ = program(cloud_glsl::noise_fragment);
        map_program_ = program(head + world::field_glsl + cloud_glsl::map_fragment);
        cloud_program_ = program(head + cloud_glsl::cloud_fragment);
        over_program_ = program(head + cloud_glsl::over_fragment);
        prepare();
        make_noise();
        map_ = texture(map_size, map_size, GL_R8, GL_RED);
    }
    // Returns false when no cloud is in the picture.
    bool draw(const Scene& scene, const Camera& camera, const Target& to) {
        float c[48][4]{};
        read_clock();
        const Level& level = levels[scene.quality == Quality::High ? 0 : scene.quality == Quality::Fast ? 1 : level_];
        if (!scene.visible || !fill(scene, camera, to, level, c)) return false;
        const Saved saved;
        const bool timed = clock_end_ - clock_begin_ < clocks;
        if (timed) gl::QueryCounter(clock_[clock_end_ % clocks * 2], GL_TIMESTAMP);
        prepare();
        if (width_ != int(c[13][0]) || height_ != int(c[13][1])) {
            width_ = int(c[13][0]); height_ = int(c[13][1]);
            if (small_) glDeleteTextures(1, &small_);
            small_ = texture(width_, height_, GL_RGBA16F, GL_RGBA);
        }
        // The map only changes with the weather and when the camera has moved far enough. The wind moves the map itself.
        if (const std::array<float, 5> now{std::round(c[10][0] + c[12][0]), std::round(c[10][1] + c[12][1]), c[10][2], std::round(c[12][2] * 512), std::round(c[14][2] * 512)}; now != mapped_) {
            pass(map_program_, map_, map_size, map_size, c, {});
            mapped_ = now;
        }
        pass(cloud_program_, small_, width_, height_, c, {{"sceneDepth", GL_TEXTURE_2D, to.depth}, {"noise", GL_TEXTURE_3D, noise_}, {"map", GL_TEXTURE_2D, map_}});
        glEnable(GL_BLEND);
        gl::BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        gl::BlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        pass(over_program_, to.color, to.width, to.height, c, {{"sceneDepth", GL_TEXTURE_2D, to.depth}, {"clouds", GL_TEXTURE_2D, small_}});
        if (timed) { gl::QueryCounter(clock_[clock_end_ % clocks * 2 + 1], GL_TIMESTAMP); ++clock_end_; }
        return true;
    }
    // Milliseconds of the graphics card for one picture, smoothed.
    float cost() const { return cost_; }

private:
    struct Source {
        const char* name;
        GLenum kind;
        GLuint texture;
    };
    // How many times smaller than the game's picture the clouds are drawn, and how many steps a ray takes.
    struct Level {
        int divide;
        float steps;
    };
    static constexpr Level levels[]{{2, 40}, {3, 24}, {4, 16}};
    static constexpr int map_size = 1024, noise_size = 128;
    static constexpr unsigned clocks = 4;
    GLuint clock_[clocks * 2]{};
    unsigned clock_begin_ = 0, clock_end_ = 0, measured_ = 0;
    float cost_ = 0;
    int level_ = 0;   // for Quality::Automatic
    GLuint vertices_ = 0, framebuffer_ = 0, noise_program_ = 0, map_program_ = 0, cloud_program_ = 0, over_program_ = 0, noise_ = 0, map_ = 0, small_ = 0;
    int width_ = 0, height_ = 0;
    std::array<float, 5> mapped_{};   // place, scale, cover and groups of the map

    static GLuint texture(int width, int height, GLint format, GLenum parts) {
        GLuint id = 0;
        glGenTextures(1, &id);
        gl::ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, id);
        glTexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, parts, GL_FLOAT, nullptr);
        for (const GLenum key : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, key, GL_LINEAR);
        for (const GLenum key : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, key, GL_CLAMP_TO_EDGE);
        return id;
    }
    void prepare() const {
        for (const GLenum key : {GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST, GL_FRAMEBUFFER_SRGB}) glDisable(key);
        glDepthMask(GL_FALSE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        gl::BindVertexArray(vertices_);
        gl::BindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    }
    void make_noise() {
        glGenTextures(1, &noise_);
        gl::ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_3D, noise_);
        gl::TexImage3D(GL_TEXTURE_3D, 0, GL_RG8, noise_size, noise_size, noise_size, 0, GL_RG, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        for (const GLenum key : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R}) glTexParameteri(GL_TEXTURE_3D, key, GL_REPEAT);
        gl::UseProgram(noise_program_);
        glViewport(0, 0, noise_size, noise_size);
        const GLint slice = gl::GetUniformLocation(noise_program_, "slice");
        for (int i = 0; i < noise_size; ++i) {
            gl::FramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, noise_, 0, i);
            if (!i) check();
            gl::Uniform1f(slice, (float(i) + 0.5f) / noise_size);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        gl::GenerateMipmap(GL_TEXTURE_3D);
    }
    // Takes the times that the card has ready, without waiting for it. Automatic quality goes down on a slow card.
    void read_clock() {
        while (clock_begin_ != clock_end_) {
            const GLuint* const pair = &clock_[clock_begin_ % clocks * 2];
            GLint ready = 0;
            gl::GetQueryObjectiv(pair[1], GL_QUERY_RESULT_AVAILABLE, &ready);
            if (!ready) return;
            GLuint64 from = 0, until = 0;
            gl::GetQueryObjectui64v(pair[0], GL_QUERY_RESULT, &from); gl::GetQueryObjectui64v(pair[1], GL_QUERY_RESULT, &until);
            ++clock_begin_;
            const float now = float(double(until - from) / 1e6);
            cost_ = measured_ ? mix(cost_, now, 0.08f) : now;
            ++measured_;
        }
        const int last = int(std::size(levels)) - 1;
        if (measured_ > 30 && cost_ > 3 && level_ < last) { ++level_; measured_ = 0; }
        else if (measured_ > 600 && cost_ < 0.9f && level_ > 0) { --level_; measured_ = 0; }
    }
    static void check() {
        if (const GLenum state = gl::CheckFramebufferStatus(GL_FRAMEBUFFER); state != GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("The graphics driver cannot draw the clouds, state " + std::to_string(state));
    }
    static void pass(GLuint program, GLuint to, int width, int height, const float (&c)[48][4], std::initializer_list<Source> sources) {
        gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, to, 0);
        check();
        glViewport(0, 0, width, height);
        gl::UseProgram(program);
        gl::Uniform4fv(gl::GetUniformLocation(program, "c"), 48, &c[0][0]);
        int unit = 0;
        for (const auto& s : sources) {
            gl::ActiveTexture(GL_TEXTURE0 + unit);
            glBindTexture(s.kind, s.texture);
            gl::Uniform1i(gl::GetUniformLocation(program, s.name), unit++);
        }
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    // Writes the values that cloud_glsl::values names. Returns false when there is nothing to draw.
    static bool fill(const Scene& s, const Camera& camera, const Target& to, const Level& level, float (&c)[48][4]) {
        if (!rays(camera, c)) return false;
        const auto put = [&c](int row, float x, float y, float z, float w) { c[row][0] = x; c[row][1] = y; c[row][2] = z; c[row][3] = w; };
        const float* const eye = c[0];
        const float* const forward = c[3];
        c[0][3] = s.seconds;
        const float reach = std::max(farthest, eye[1] * 3.2f);
        c[3][3] = reach;
        put(4, s.sun[0], s.sun[1], s.sun[2], s.flash);
        put(5, s.sun_color.r, s.sun_color.g, s.sun_color.b, level.steps);
        put(6, s.top.r, s.top.g, s.top.b, s.flash_place); put(7, s.base.r, s.base.g, s.base.b, 0); put(8, s.haze.r, s.haze.g, s.haze.b, 0);
        // From far above, large heaps give the form, and those need more height than single clouds.
        const float groups = smooth(1500, 4800, eye[1]);
        put(9, layer_base, layer_height * (1 + 2.2f * groups), s.thick, s.dark);

        // Where the middle of the view crosses the layer, the clouds make room for the place that the player looks at.
        const float away = std::hypot(eye[0] - s.target[0], eye[1] - s.target[1], eye[2] - s.target[2]);
        const float middle = layer_base + layer_height * 0.5f;
        float at[2]{eye[0], eye[2]}, inner = -2, outer = -1;
        if (eye[1] > s.target[1] + 10 && forward[1] < -0.05f) {
            const float way = std::max(eye[1] - middle, 0.f) / -forward[1];
            at[0] += forward[0] * way; at[1] += forward[2] * way;
            // From far above, the opening keeps its size on the ground and takes less of the picture.
            const float size = 2200 * (1 - std::exp(-way / 2200));
            inner = size * 0.20f; outer = size * 0.78f + 60;
        }
        const float shown = shown_from(eye[1]);
        if (shown < 0.01f) return false;
        const float layer = s.layer_strength * shown;
        // The points of the map lie on a fixed grid in the wind. A larger map takes every second point of the smaller one.
        float range = farthest;
        while (range < reach && range < farthest * 16) range *= 2;
        const float step = 2 * range / map_size, tile = step * 32;
        const auto origin = [&](float middle, float drift) { return std::floor((middle + drift - range) / tile) * tile - step * 0.5f - drift; };
        put(10, origin(at[0], s.drift_x), origin(at[1], s.drift_z), 1 / (2 * range), 0);
        put(11, at[0], at[1], inner, outer);
        // From the height of the world map, the sky is a little more open, so that the regions stay visible.
        put(12, s.drift_x, s.drift_z, s.cover * (1 - 0.15f * smooth(1500, 6000, eye[1])), layer);
        const int width = std::max(to.width / level.divide, 8), height = std::max(to.height / level.divide, 8);
        put(13, float(width), float(height), 1.f / float(width), 1.f / float(height));
        // Vapor right in front of the camera would only be a grey veil.
        const float veil = std::clamp(away * 0.45f, 12.f, 220.f);
        put(14, veil * 0.35f, veil, groups, 0);

        std::array<int, max_spots> order{};
        for (int i = 0; i < s.bodies; ++i) order[size_t(i)] = i;
        const auto distance = [&](int i) { const auto& b = s.body[size_t(i)]; return std::hypot(b.x - eye[0], b.base - eye[1], b.z - eye[2]); };
        std::sort(order.begin(), order.begin() + s.bodies, [&](int a, int b) { return distance(a) < distance(b); });
        int count = 0;
        for (int i = 0; i < s.bodies; ++i) {
            const auto& b = s.body[size_t(order[size_t(i)])];
            if (b.strength < 0.01f) continue;
            put(16 + count, b.x, b.base, b.z, b.radius);
            put(24 + count, b.height, b.strength * shown, b.dark, b.seed);
            put(40 + count, b.rain * shown, b.snow * shown, b.ground, 0);
            put(32 + count, b.tone.r, b.tone.g, b.tone.b, b.flash);
            ++count;
        }
        c[10][3] = float(count);
        return count || s.cover * layer > 0.005f;
    }
};
}
