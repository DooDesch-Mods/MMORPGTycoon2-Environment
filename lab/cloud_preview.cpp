// cloud_preview COMMANDS.txt   draws the clouds of this mod over a recorded picture of the game, without the game.
//   picture W H COLOR.rgba8 DEPTH.f32     raw pixels, the lowest row first
//   view 16 values | projection 16 values
//   weather KIND HOUR NIGHT_LIGHT         as in the mod
//   mix FIELD VALUE                       changes one value of the weather
//   target X Y Z | noon X Y Z | seconds S | drift X Z | flash F | layer STRENGTH | quality Q
//   body KIND X BASE Z RADIUS STRENGTH SEED FLASH | nobody
//   ring X Z RADIUS RED GREEN BLUE LINE FILL DASHES | norings
//   ground 1                              also lights the ground like the hour and the weather, with shadows of clouds
//   quality 0 fast, 1 high, 2 automatic
//   second COLOR.rgba8 DEPTH.f32 32 values  a closer picture of the same place with its view and projection
//   move SHARE 32 values                  looks at the pictures from another view and projection, SHARE of the closer one
//   save FILE.rgba8 | time COUNT
#include "../src/ground_ring.h"
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>

// Asks for the fast graphics card of a laptop. PREVIEW_SLOW_CARD builds leave the choice to the system.
#ifndef PREVIEW_SLOW_CARD
extern "C" __declspec(dllexport) DWORD NvOptimusEnablement = 1;
#endif

namespace {
using namespace environment;
// The recorded picture shows a clear day. This multiplies it with the light that the mod gives to the world.
constexpr const char* ground_glsl = R"glsl(
in vec2 uv;
out vec4 result;
uniform sampler2D depth;
uniform vec4 v[7];
uniform vec4 spot[8];
void main()
{
	vec2 s = uv * 2.0 - 1.0;
	float raw = texelFetch(depth, ivec2(gl_FragCoord.xy), 0).r;
	vec3 p = v[0].xyz + (v[3].xyz + v[1].xyz * s.x + v[2].xyz * s.y) * (v[1].w / (raw * 2.0 - 1.0 - v[2].w));
	float shadow = mt2env_field(p.xz + v[6].xy, v[6].z, 0.34) * v[6].w * 0.62;
	for (int i = 0; i < 8; i++) if (spot[i].z > 0.0)
	{
		vec2 from = p.xz - spot[i].xy;
		float d = length(from) / spot[i].z * (0.90 + 0.20 * mt2env_noise(from / spot[i].z * 2.0 + 3.7));
		shadow = max(shadow, (1.0 - smoothstep(0.45, 1.35, d)) * spot[i].w);
	}
	if (raw >= 1.0) shadow = 0.0;
	result = vec4(pow(v[4].rgb * 0.72 * (1.0 - shadow) + v[5].rgb * 0.28, vec3(1.0 / 2.2)), 1.0);
}
)glsl";
// Turns recorded pictures with depth into a surface that another camera can look at. Where the pictures end, there is sea.
constexpr const char* mesh_vertex = R"glsl(
out vec2 at;
uniform sampler2D depth;
uniform mat4 fromView, fromProjection, toView, toProjection;
void main()
{
	ivec2 size = textureSize(depth, 0), cell = ivec2((gl_VertexID / 6) % (size.x - 1), (gl_VertexID / 6) / (size.x - 1));
	ivec2 texel = cell + ivec2[6](ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(0, 1), ivec2(1, 0), ivec2(1, 1))[gl_VertexID % 6];
	at = (vec2(texel) + 0.5) / vec2(size);
	vec2 s = at * 2.0 - 1.0;
	float z = fromProjection[3][2] / (texelFetch(depth, texel, 0).r * 2.0 - 1.0 - fromProjection[2][2]);
	vec4 p = vec4(s.x * z / fromProjection[0][0], s.y * z / fromProjection[1][1], z, 1.0);
	gl_Position = toProjection * toView * inverse(fromView) * p;
}
)glsl";
constexpr const char* mesh_fragment = R"glsl(
in vec2 at;
out vec4 result;
uniform sampler2D color;
uniform float share, wipe;
void main()
{
	vec2 edge = min(at, 1.0 - at);
	float part = share * smoothstep(0.0, 0.12, min(edge.x, edge.y));
	if (part < 0.004) discard;
	result = vec4(texture(color, at).rgb, part);
	gl_FragDepth = wipe > 0.0 ? 1.0 : gl_FragCoord.z;
}
)glsl";
constexpr const char* sea_fragment = R"glsl(
in vec2 uv;
out vec4 result;
uniform mat4 toView, toProjection;
void main()
{
	vec2 s = uv * 2.0 - 1.0;
	mat3 turn = transpose(mat3(toView));
	vec3 way = turn * vec3(s.x / toProjection[0][0], s.y / toProjection[1][1], 1.0), eye = -turn * toView[3].xyz;
	float t = way.y < 0.0 ? -(eye.y + 8.0) / way.y : 1e9;
	gl_FragDepth = clamp((toProjection[2][2] + toProjection[3][2] / t) * 0.5 + 0.5, 0.0, 1.0);
	vec3 haze = mix(vec3(0.62, 0.82, 0.88), vec3(0.36, 0.66, 0.86), clamp(way.y * 2.5, 0.0, 1.0));
	result = vec4(mix(vec3(0.125, 0.60, 0.76), haze, 1.0 - exp(-max(t - 900.0, 0.0) / 2600.0)), 1.0);
}
)glsl";
struct Recorded { GLuint color = 0, depth = 0; float view[16]{}, projection[16]{}; };
void light_ground(GLuint program, GLuint vertices, GLuint framebuffer, const clouds::Scene& s, const clouds::Camera& camera, const clouds::Target& to, const Light& light, const Weather& weather) {
    namespace gl = clouds::gl;
    const auto& w = camera.view;
    const auto& p = camera.projection;
    float v[7][4]{}, spot[8][4]{};
    for (size_t i = 0; i < 3; ++i) {
        v[0][i] = -(w[i * 4] * w[12] + w[i * 4 + 1] * w[13] + w[i * 4 + 2] * w[14]);
        v[1][i] = w[i * 4] / p[0]; v[2][i] = w[i * 4 + 1] / p[5]; v[3][i] = w[i * 4 + 2];
    }
    v[1][3] = p[14]; v[2][3] = p[10];
    const Color* const factors[]{&light.sun, &light.ambient};
    for (int i = 0; i < 2; ++i) { v[4 + i][0] = factors[i]->r; v[4 + i][1] = factors[i]->g; v[4 + i][2] = factors[i]->b; }
    const float slope = (clouds::layer_base + 20) / std::max(s.sun[1], 0.5f);
    v[6][0] = s.drift_x + s.sun[0] * slope; v[6][1] = s.drift_z + s.sun[2] * slope; v[6][2] = weather.cover; v[6][3] = weather.density * (1 - light.night * 0.6f);
    for (int i = 0; i < s.bodies; ++i) { const auto& b = s.body[size_t(i)]; spot[i][0] = b.x; spot[i][1] = b.z; spot[i][2] = b.radius / 1.12f; spot[i][3] = b.dark > 0.5f ? 0.65f : 0.45f; }
    gl::BindVertexArray(vertices);
    gl::BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, to.color, 0);
    glViewport(0, 0, to.width, to.height);
    glEnable(GL_BLEND); glBlendFunc(GL_DST_COLOR, GL_ZERO);
    gl::UseProgram(program);
    gl::ActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, to.depth);
    gl::Uniform4fv(gl::GetUniformLocation(program, "v"), 7, &v[0][0]); gl::Uniform4fv(gl::GetUniformLocation(program, "spot"), 8, &spot[0][0]);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_BLEND);
    gl::BindFramebuffer(GL_FRAMEBUFFER, 0); gl::UseProgram(0);
}
std::vector<char> slurp(const std::string& path, size_t size) {
    std::ifstream f(path, std::ios::binary);
    std::vector<char> data{std::istreambuf_iterator<char>(f), {}};
    if (data.size() != size) throw std::runtime_error(path + " has " + std::to_string(data.size()) + " bytes, expected " + std::to_string(size));
    return data;
}
void open_context() {
    WNDCLASSA c{};
    c.lpfnWndProc = DefWindowProcA; c.hInstance = GetModuleHandleA(nullptr); c.lpszClassName = "cloud_preview"; c.style = CS_OWNDC;
    RegisterClassA(&c);
    const HDC dc = GetDC(CreateWindowA("cloud_preview", "", WS_OVERLAPPED, 0, 0, 64, 64, nullptr, nullptr, c.hInstance, nullptr));
    PIXELFORMATDESCRIPTOR p{};
    p.nSize = sizeof p; p.nVersion = 1; p.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER; p.cColorBits = 32;
    SetPixelFormat(dc, ChoosePixelFormat(dc, &p), &p);
    const HGLRC old = wglCreateContext(dc);
    wglMakeCurrent(dc, old);
    using Create = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
    const auto create = reinterpret_cast<Create>(reinterpret_cast<void*>(wglGetProcAddress("wglCreateContextAttribsARB")));
    const int want[] = {0x2091, 3, 0x2092, 3, 0x9126, 1, 0};
    const HGLRC core = create ? create(dc, nullptr, want) : nullptr;
    if (!core || !wglMakeCurrent(dc, core)) throw std::runtime_error("No OpenGL 3.3 core context");
    wglDeleteContext(old);
}
GLuint picture(int w, int h, GLint format, GLenum parts, GLenum type, const void* data) {
    GLuint id = 0;
    glGenTextures(1, &id); glBindTexture(GL_TEXTURE_2D, id);
    glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, parts, type, data);
    for (const GLenum key : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, key, GL_NEAREST);
    for (const GLenum key : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, key, GL_CLAMP_TO_EDGE);
    return id;
}
}

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("cloud_preview COMMANDS.txt");
        open_context();
        clouds::gl::load();
        clouds::Renderer renderer;
        LARGE_INTEGER begin{}, end{}, rate{};
        QueryPerformanceFrequency(&rate); QueryPerformanceCounter(&begin);
        renderer.create();
        glFinish(); QueryPerformanceCounter(&end);
        std::printf("card %s, start %.0f ms\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)), double(end.QuadPart - begin.QuadPart) * 1000 / double(rate.QuadPart));

        clouds::Target target;
        clouds::Camera camera;
        clouds::Scene scene;
        rings::Set circles;
        rings::Renderer ring_renderer;
        Weather weather;
        float hour = 12, night_light = 1, flash = 0;
        float noon[]{0.31f, 0.92f, 0.11f};
        std::vector<char> color;
        bool lit_ground = false;
        GLuint vertices = 0, framebuffer = 0;
        clouds::gl::GenVertexArrays(1, &vertices); clouds::gl::GenFramebuffers(1, &framebuffer);
        const GLuint ground_program = clouds::Renderer::program(std::string("#version 330 core\n") + world::field_glsl + ground_glsl);
        const std::map<std::string, float Weather::*> fields{{"cover", &Weather::cover}, {"density", &Weather::density}, {"rain", &Weather::rain}, {"snow", &Weather::snow}, {"fog", &Weather::fog}, {"storm", &Weather::storm}, {"wind", &Weather::wind}};
        const GLuint mesh_program = clouds::Renderer::program(std::string("#version 330 core\n") + mesh_fragment, std::string("#version 330 core\n") + mesh_vertex), sea_program = clouds::Renderer::program(std::string("#version 330 core\n") + sea_fragment);
        const auto set_matrix = reinterpret_cast<PFNGLUNIFORMMATRIX4FVPROC>(reinterpret_cast<void*>(wglGetProcAddress("glUniformMatrix4fv")));
        if (!set_matrix) throw std::runtime_error("OpenGL function missing: glUniformMatrix4fv");
        Recorded first, second;
        float share = -1;
        const auto draw_moved = [&] {
            namespace gl = clouds::gl;
            gl::BindVertexArray(vertices); gl::BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
            gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target.color, 0);
            gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, target.depth, 0);
            glViewport(0, 0, target.width, target.height);
            const auto matrix = [&](GLuint program, const char* name, const float* value) { set_matrix(gl::GetUniformLocation(program, name), 1, GL_FALSE, value); };
            glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDepthFunc(GL_ALWAYS);
            gl::UseProgram(sea_program); matrix(sea_program, "toView", camera.view.data()); matrix(sea_program, "toProjection", camera.projection.data());
            glDrawArrays(GL_TRIANGLES, 0, 3);
            gl::UseProgram(mesh_program); matrix(mesh_program, "toView", camera.view.data()); matrix(mesh_program, "toProjection", camera.projection.data());
            glDepthFunc(GL_LEQUAL); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            for (const auto* r : {&first, &second}) {
                if (!r->color || (r == &second && share <= 0)) continue;
                gl::Uniform1f(gl::GetUniformLocation(mesh_program, "share"), r == &second ? share : 1.f);
                matrix(mesh_program, "fromView", r->view); matrix(mesh_program, "fromProjection", r->projection);
                gl::ActiveTexture(GL_TEXTURE0 + 1); glBindTexture(GL_TEXTURE_2D, r->depth); gl::Uniform1i(gl::GetUniformLocation(mesh_program, "depth"), 1);
                gl::ActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, r->color); gl::Uniform1i(gl::GetUniformLocation(mesh_program, "color"), 0);
                const auto draw = [&](float wipe) {
                    gl::Uniform1f(gl::GetUniformLocation(mesh_program, "wipe"), wipe);
                    glDrawArrays(GL_TRIANGLES, 0, (target.width - 1) * (target.height - 1) * 6);
                };
                if (r == &second) {
                    // The closer picture replaces the other one where it lies, also where roofs of the other one stand out.
                    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE); glDepthFunc(GL_ALWAYS);
                    draw(1);
                    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); glDepthFunc(GL_LEQUAL);
                }
                draw(0);
            }
            glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDepthFunc(GL_LESS);
            gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
            gl::BindFramebuffer(GL_FRAMEBUFFER, 0); gl::UseProgram(0);
        };
        const auto ready = [&] {
            if (share >= 0) draw_moved();
            else {
                glBindTexture(GL_TEXTURE_2D, target.color);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, target.width, target.height, GL_RGBA, GL_UNSIGNED_BYTE, color.data());
            }
            const auto light = light_at(hour, weather, night_light);
            clouds::look(scene, light, weather, flash);
            scene.sun = direction_at(hour, noon);
            scene.visible = true;
            if (lit_ground) light_ground(ground_program, vertices, framebuffer, scene, camera, target, light, weather);
        };
        scene.layer_strength = 1;
        std::ifstream in(argv[1]);
        std::string line;
        while (std::getline(in, line)) {
            std::istringstream s(line);
            std::string kind;
            if (!(s >> kind)) continue;
            if (kind == "picture") {
                std::string a, b;
                s >> target.width >> target.height >> a >> b;
                const size_t size = size_t(target.width) * size_t(target.height) * 4;
                color = slurp(a, size);
                const auto depth = slurp(b, size);
                target.color = picture(target.width, target.height, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, color.data());
                target.depth = picture(target.width, target.height, GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
                share = -1; first = second = {};
            } else if (kind == "second") {
                std::string a, b;
                s >> a >> b;
                const auto pixels = slurp(a, color.size()), depth = slurp(b, color.size());
                second.color = picture(target.width, target.height, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                second.depth = picture(target.width, target.height, GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
                for (auto* m : {second.view, second.projection}) for (int i = 0; i < 16; ++i) s >> m[i];
                for (const GLenum key : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) { glBindTexture(GL_TEXTURE_2D, second.color); glTexParameteri(GL_TEXTURE_2D, key, GL_LINEAR); }
            } else if (kind == "move") {
                if (!first.color) {
                    // The recorded picture becomes the surface, and the view is drawn into new textures.
                    first.color = target.color; first.depth = target.depth;
                    std::copy(camera.view.begin(), camera.view.end(), first.view); std::copy(camera.projection.begin(), camera.projection.end(), first.projection);
                    glBindTexture(GL_TEXTURE_2D, first.color);
                    for (const GLenum key : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, key, GL_LINEAR);
                    target.color = picture(target.width, target.height, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
                    target.depth = picture(target.width, target.height, GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
                }
                s >> share;
                for (auto& v : camera.view) s >> v;
                for (auto& v : camera.projection) s >> v;
            } else if (kind == "view") for (auto& v : camera.view) s >> v;
            else if (kind == "projection") for (auto& v : camera.projection) s >> v;
            else if (kind == "weather") { int k = 0; s >> k >> hour >> night_light; weather = weather_of(Kind(k)); }
            else if (kind == "mix") { std::string key; float v = 0; s >> key >> v; weather.*fields.at(key) = v; }
            else if (kind == "target") s >> scene.target[0] >> scene.target[1] >> scene.target[2];
            else if (kind == "noon") s >> noon[0] >> noon[1] >> noon[2];
            else if (kind == "seconds") s >> scene.seconds;
            else if (kind == "drift") s >> scene.drift_x >> scene.drift_z;
            else if (kind == "flash") s >> flash;
            else if (kind == "ground") s >> lit_ground;
            else if (kind == "place") s >> scene.flash_place;
            else if (kind == "layer") s >> scene.layer_strength;
            else if (kind == "quality") { int q = 1; s >> q; scene.quality = clouds::Quality(q); }
            else if (kind == "nobody") scene.bodies = 0;
            else if (kind == "norings") circles.count = 0;
            else if (kind == "ring") {
                rings::Ring r;
                s >> r.x >> r.z >> r.radius >> r.color.r >> r.color.g >> r.color.b >> r.line >> r.fill >> r.dashes;
                circles.add(r);
            }
            else if (kind == "body") {
                int k = 0;
                float x = 0, base = 0, z = 0, radius = 0, strength = 0, seed = 0, spark = 0;
                s >> k >> x >> base >> z >> radius >> strength >> seed >> spark;
                scene.body.at(size_t(scene.bodies++)) = clouds::body_of(Kind(k), x, base, z, radius, strength, seed, spark);
            } else if (kind == "save") {
                std::string path;
                std::getline(s >> std::ws, path);
                ready();
                renderer.draw(scene, camera, target);
                ring_renderer.draw(circles, camera, target);
                std::vector<char> out(color.size());
                glBindTexture(GL_TEXTURE_2D, target.color);
                glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out.data());
                std::ofstream f(path, std::ios::binary);
                f.write(out.data(), std::streamsize(out.size()));
                if (!f) throw std::runtime_error("Cannot write " + path);
            } else if (kind == "time") {
                int count = 0;
                s >> count;
                ready();
                // The first round raises the clocks of the card. A slow card gives up when too many pictures wait.
                const auto round = [&] { for (int i = 0; i < count; ++i) { renderer.draw(scene, camera, target); ring_renderer.draw(circles, camera, target); if (i % 4 == 3) glFinish(); } };
                round();
                glFinish(); QueryPerformanceCounter(&begin);
                round();
                glFinish(); QueryPerformanceCounter(&end);
                std::printf("time %.3f ms\n", double(end.QuadPart - begin.QuadPart) * 1000 / double(rate.QuadPart) / count);
            } else throw std::runtime_error("Unknown command: " + kind);
            if (const GLenum error = glGetError()) throw std::runtime_error("OpenGL error " + std::to_string(error) + " after " + line.substr(0, 80));
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << "\n";
        return 1;
    }
}
