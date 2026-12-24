// shader_check FILE.frag ...   compiles complete shaders of the game with the changes of this mod.
// A line "// variant NAME" in a file stands for one more shader with NAME defined.
#include "../src/world_shaders.h"
#include <windows.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#ifdef WITH_RADIANCE
#include "src/world_shaders.h"
#endif
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
PFNGLCREATESHADERPROC create_shader;
PFNGLSHADERSOURCEPROC shader_source;
PFNGLCOMPILESHADERPROC compile_shader;
PFNGLGETSHADERIVPROC get_shader;
PFNGLGETSHADERINFOLOGPROC get_log;
PFNGLDELETESHADERPROC delete_shader;

template <class F> void find(F& target, const char* name) {
    target = reinterpret_cast<F>(reinterpret_cast<void*>(wglGetProcAddress(name)));
    if (!target) throw std::runtime_error(std::string("OpenGL function missing: ") + name);
}
void open_context() {
    WNDCLASSA c{};
    c.lpfnWndProc = DefWindowProcA; c.hInstance = GetModuleHandleA(nullptr); c.lpszClassName = "environment_check"; c.style = CS_OWNDC;
    RegisterClassA(&c);
    const HWND window = CreateWindowA("environment_check", "", WS_OVERLAPPED, 0, 0, 64, 64, nullptr, nullptr, c.hInstance, nullptr);
    const HDC dc = GetDC(window);
    PIXELFORMATDESCRIPTOR p{};
    p.nSize = sizeof p; p.nVersion = 1; p.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER; p.cColorBits = 32;
    SetPixelFormat(dc, ChoosePixelFormat(dc, &p), &p);
    const HGLRC old = wglCreateContext(dc);
    wglMakeCurrent(dc, old);
    using Create = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
    Create create = nullptr;
    find(create, "wglCreateContextAttribsARB");
    const int want[] = {0x2091, 3, 0x2092, 3, 0x9126, 1, 0};
    const HGLRC core = create(dc, nullptr, want);
    if (!core || !wglMakeCurrent(dc, core)) throw std::runtime_error("No OpenGL 3.3 core context");
    wglDeleteContext(old);
    find(create_shader, "glCreateShader"); find(shader_source, "glShaderSource"); find(compile_shader, "glCompileShader");
    find(get_shader, "glGetShaderiv"); find(get_log, "glGetShaderInfoLog"); find(delete_shader, "glDeleteShader");
}
std::string compile(const std::string& text) {
    const GLuint id = create_shader(GL_FRAGMENT_SHADER);
    const char* const p = text.c_str();
    GLint good = 0;
    char log[4096]{};
    shader_source(id, 1, &p, nullptr);
    compile_shader(id);
    get_shader(id, GL_COMPILE_STATUS, &good);
    get_log(id, sizeof log, nullptr, log);
    delete_shader(id);
    return good ? "" : std::string(" ") + log;
}
}

int main(int argc, char** argv) {
    try {
        open_context();
        std::cout << glGetString(GL_RENDERER) << "\n";
        int bad = 0, changed = 0, same = 0;
        for (int i = 1; i < argc; ++i) {
            std::ifstream file(argv[i], std::ios::binary);
            if (!file) throw std::runtime_error(std::string("Cannot read ") + argv[i]);
            const std::string whole{std::istreambuf_iterator<char>(file), {}};
            std::vector<std::pair<std::string, std::string>> variants{{argv[i], whole}};
            constexpr std::string_view mark = "// variant ";
            for (size_t at = 0; (at = whole.find(mark, at)) != std::string::npos; at += mark.size()) {
                const auto end = whole.find_first_of("\r\n", at);
                std::string text = whole;
                text.replace(at, mark.size(), "#define ");
                variants.emplace_back(std::string(argv[i]) + " " + whole.substr(at + mark.size(), end - at - mark.size()), text);
            }
            for (const auto& [name, plain] : variants) {
                if (!compile(plain).empty()) { std::cout << name << " fails without the mod too\n"; continue; }
                std::string text = plain;
                if (!environment::world::change(text)) { ++same; std::cout << name << " unchanged\n"; continue; }
                ++changed;
                if (const auto error = compile(text); !error.empty()) { ++bad; std::cout << name << " FAILED\n" << error << "\n"; continue; }
                std::string parts;
                for (const auto* const part : {"MT2ENV_TERRAIN", "MT2ENV_LIQUID", "MT2ENV_BODY"})
                    if (text.find(std::string("#define ") + part) != std::string::npos) parts += std::string(" ") + part;
                if (text.find("vec2 home = worldPosition") != std::string::npos) parts += " windows";
                if (text.find("mt2env.glow.x;") != std::string::npos) parts += " glow";
#ifdef WITH_RADIANCE
                // Radiance writes its changes into the shader files, so they are there first.
                if (plain.find("vec3 ambient_brdf(") != std::string::npos) {
                    std::string both = plain;
                    try {
                        if (both.find("float calculate_shadow_illumination(") != std::string::npos) both = radiance::world::shadow(both);
                        both = radiance::world::shade(both);
                    } catch (const std::exception& error) { ++bad; std::cout << name << " Radiance: " << error.what() << "\n"; continue; }
                    if (!environment::world::change(both)) { ++bad; std::cout << name << " unchanged with Radiance\n"; continue; }
                    if (const auto error = compile(both); !error.empty()) { ++bad; std::cout << name << " FAILED with Radiance\n" << error << "\n"; continue; }
                    parts += " +Radiance";
                }
#endif
                std::cout << name << " ok" << parts << "\n";
            }
        }
        std::cout << changed << " changed, " << same << " unchanged, " << bad << " failed\n";
        return bad ? 1 : 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << "\n";
        return 2;
    }
}
