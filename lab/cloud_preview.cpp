// cloud_preview COMMANDS.txt   draws the clouds of this mod over a recorded picture of the game, without the game.
//   picture W H COLOR.rgba8 DEPTH.f32     raw pixels, the lowest row first
//   view 16 values | projection 16 values
//   weather KIND HOUR NIGHT_LIGHT         as in the mod
//   mix FIELD VALUE                       changes one value of the weather
//   target X Y Z | noon X Y Z | seconds S | drift X Z | flash F | layer STRENGTH | quality Q
//   body KIND X BASE Z RADIUS STRENGTH SEED FLASH | nobody
//   ground 1                              also lights the ground like the hour and the weather, with shadows of clouds
//   quality 0 fast, 1 high, 2 automatic
//   save FILE.rgba8 | time COUNT
#include "../src/clouds.h"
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
	float shadow = mt2env_field(p.xz + v[6].xy, v[6].z) * v[6].w * 0.62;
	for (int i = 0; i < 8; i++) if (spot[i].z > 0.0)
	{
		float d = distance(p.xz, spot[i].xy) / spot[i].z + (mt2env_noise(p.xz / 14.0) - 0.5) * 0.35;
		shadow = max(shadow, (1.0 - smoothstep(0.55, 1.05, d)) * spot[i].w);
	}
	if (raw >= 1.0) shadow = 0.0;
	result = vec4(pow(v[4].rgb * 0.72 * (1.0 - shadow) + v[5].rgb * 0.28, vec3(1.0 / 2.2)), 1.0);
}
)glsl";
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
    for (int i = 0; i < s.bodies; ++i) { const auto& b = s.body[size_t(i)]; spot[i][0] = b.x; spot[i][1] = b.z; spot[i][2] = b.radius; spot[i][3] = 0.55f * b.strength; }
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
        Weather weather;
        float hour = 12, night_light = 1, flash = 0;
        float noon[]{0.31f, 0.92f, 0.11f};
        std::vector<char> color;
        bool lit_ground = false;
        GLuint vertices = 0, framebuffer = 0;
        clouds::gl::GenVertexArrays(1, &vertices); clouds::gl::GenFramebuffers(1, &framebuffer);
        const GLuint ground_program = clouds::Renderer::program(std::string("#version 330 core\n") + world::field_glsl + ground_glsl);
        const std::map<std::string, float Weather::*> fields{{"cover", &Weather::cover}, {"density", &Weather::density}, {"rain", &Weather::rain}, {"snow", &Weather::snow}, {"fog", &Weather::fog}, {"storm", &Weather::storm}, {"wind", &Weather::wind}};
        const auto ready = [&] {
            glBindTexture(GL_TEXTURE_2D, target.color);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, target.width, target.height, GL_RGBA, GL_UNSIGNED_BYTE, color.data());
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
                const auto round = [&] { for (int i = 0; i < count; ++i) { renderer.draw(scene, camera, target); if (i % 4 == 3) glFinish(); } };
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
