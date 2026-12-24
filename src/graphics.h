// The way to the graphics driver: changes shaders on their way to it and keeps the uniform block they read.
#pragma once
#include "world_shaders.h"
#include <windows.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <atomic>
#include <cstring>
#include <stdexcept>

namespace environment::graphics {
// The pointer through which the game calls glShaderSource. MT2.exe, Steam build 26719430.
constexpr uintptr_t shader_source_slot = 0x1c4f020;
inline PFNGLSHADERSOURCEPROC original = nullptr;
inline PFNGLGENBUFFERSPROC gen_buffers = nullptr;
inline PFNGLBINDBUFFERPROC bind_buffer = nullptr;
inline PFNGLBUFFERDATAPROC buffer_data = nullptr;
inline PFNGLBUFFERSUBDATAPROC buffer_sub_data = nullptr;
inline PFNGLBINDBUFFERBASEPROC bind_buffer_base = nullptr;
inline GLuint buffer = 0;
inline std::atomic<unsigned> changed{0}, missed{0};

template <class F> void find(F& target, const char* name) {
    target = reinterpret_cast<F>(reinterpret_cast<void*>(wglGetProcAddress(name)));
    if (!target) throw std::runtime_error(std::string("OpenGL function missing: ") + name);
}
inline PFNGLSHADERSOURCEPROC* slot() { return reinterpret_cast<PFNGLSHADERSOURCEPROC*>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + shader_source_slot); }

inline void APIENTRY shader_source(GLuint shader, GLsizei count, const GLchar* const* parts, const GLint* lengths) {
    std::string text;
    for (GLsizei i = 0; i < count; ++i) {
        if (lengths && lengths[i] >= 0) text.append(parts[i], size_t(lengths[i]));
        else text.append(parts[i]);
    }
    if (!world::change(text)) {
        // Only shaders that light the world matter here.
        if (text.find("sRGB2Linear(color.rgb);") != std::string::npos) ++missed;
        return original(shader, count, parts, lengths);
    }
    ++changed;
    const GLchar* const whole = text.c_str();
    original(shader, 1, &whole, nullptr);
}
inline bool supports(const char* extension) {
    PFNGLGETSTRINGIPROC get = nullptr;
    find(get, "glGetStringi");
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; ++i)
        if (const auto name = reinterpret_cast<const char*>(get(GL_EXTENSIONS, GLuint(i))); name && !std::strcmp(name, extension)) return true;
    return false;
}
// The buffer keeps its binding, because the game uses no uniform blocks.
inline void upload(const Block& block) {
    if (!buffer) return;
    GLint before = 0;
    glGetIntegerv(GL_UNIFORM_BUFFER_BINDING, &before);
    bind_buffer_base(GL_UNIFORM_BUFFER, block_binding, buffer);
    buffer_sub_data(GL_UNIFORM_BUFFER, 0, sizeof block, &block);
    bind_buffer(GL_UNIFORM_BUFFER, GLuint(before));
}
inline void install() {
    if (!wglGetCurrentContext()) throw std::runtime_error("The game has no OpenGL context yet");
    if (!supports("GL_ARB_shading_language_420pack")) throw std::runtime_error("The graphics driver has no GL_ARB_shading_language_420pack. Update it to see day, night and weather");
    find(gen_buffers, "glGenBuffers"); find(bind_buffer, "glBindBuffer"); find(buffer_data, "glBufferData");
    find(buffer_sub_data, "glBufferSubData"); find(bind_buffer_base, "glBindBufferBase");
    PFNGLSHADERSOURCEPROC driver = nullptr;
    find(driver, "glShaderSource");
    if (*slot() != driver) throw std::runtime_error("The game's pointer for glShaderSource is not where this build has it, or another mod uses it");
    gen_buffers(1, &buffer);
    GLint before = 0;
    glGetIntegerv(GL_UNIFORM_BUFFER_BINDING, &before);
    bind_buffer(GL_UNIFORM_BUFFER, buffer);
    buffer_data(GL_UNIFORM_BUFFER, sizeof(Block), nullptr, GL_DYNAMIC_DRAW);
    bind_buffer(GL_UNIFORM_BUFFER, GLuint(before));
    upload(Block{});
    original = driver;
    *slot() = shader_source;
}
// Shaders that are already changed stay so and see the neutral block.
inline bool uninstall() {
    if (!original) return true;
    if (*slot() != shader_source) return false;
    *slot() = original;
    return true;
}
}
