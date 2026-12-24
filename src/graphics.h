// The way to the graphics driver: changes shaders on their way to it and keeps the uniform block they read.
#pragma once
#include "clouds.h"
#include "ground_ring.h"
#include <windows.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <atomic>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <vector>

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
inline std::atomic<bool> new_programs{true};

template <class F> void find(F& target, const char* name) {
    target = reinterpret_cast<F>(reinterpret_cast<void*>(wglGetProcAddress(name)));
    if (!target) throw std::runtime_error(std::string("OpenGL function missing: ") + name);
}
inline PFNGLSHADERSOURCEPROC* slot() { return reinterpret_cast<PFNGLSHADERSOURCEPROC*>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + shader_source_slot); }

inline void APIENTRY shader_source(GLuint shader, GLsizei count, const GLchar* const* parts, const GLint* lengths) {
    new_programs = true;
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

// ---- The clouds in the picture
// The game draws the world and smooths its edges. Then it clears only the depth and draws its user interface into the
// same picture. The clouds go in right before that. Other mods may let the game draw on a second thread, so nothing
// here calls the framework.
constexpr uintptr_t use_program_slot = 0x1c4e518, clear_slot = 0x1c522c8;
using Clear = void(APIENTRY*)(GLbitfield);
inline PFNGLUSEPROGRAMPROC use_original = nullptr;
inline Clear clear_original = nullptr;
struct Shared {
    std::mutex gate;
    clouds::Scene scene;
    rings::Set rings;
    std::string failure;   // waits for the log
    std::string ready;
} inline shared;
inline std::atomic<bool> talks{false};
inline clouds::Renderer renderer;
inline rings::Renderer ring_renderer;
inline bool created = false, broken = false, shown = false;
inline std::vector<signed char> lit;   // by program: 1 draws the lit world, -1 does not, 0 is not known
inline GLuint world_program = 0;       // the last one of this picture

template <class F> F& entry(uintptr_t rva) { return *reinterpret_cast<F*>(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + rva); }

inline void APIENTRY use_program(GLuint program) {
    use_original(program);
    if (!program) return;
    if (new_programs.exchange(false)) lit.assign(lit.size(), 0);
    if (program >= lit.size()) lit.resize(program + 64);
    auto& state = lit[program];
    if (!state) {
        const auto has = [program](const char* name) { return clouds::gl::GetUniformLocation(program, name) >= 0; };
        state = has("worldToView") && has("viewToProjection") && has("directionalLightTexture") && has("lightSource[0].position") ? 1 : -1;
    }
    if (state > 0) world_program = program;
}
inline GLuint attached(GLenum place) {
    GLint kind = GL_NONE, id = 0;
    clouds::gl::GetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, place, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &kind);
    if (kind == GL_TEXTURE) clouds::gl::GetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, place, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &id);
    return GLuint(id);
}
inline void draw_clouds(GLuint program) {
    clouds::Scene scene;
    rings::Set circles;
    {
        const std::lock_guard lock(shared.gate);
        scene = shared.scene;
        circles = shared.rings;
    }
    GLint framebuffer = 0, before = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    if (!scene.visible || !framebuffer) return;
    clouds::Target to;
    to.color = attached(GL_COLOR_ATTACHMENT0); to.depth = attached(GL_DEPTH_ATTACHMENT);
    // Only the picture of the world has a third color, the normals. Small pictures in the interface do not.
    if (!to.color || !to.depth || !attached(GL_COLOR_ATTACHMENT0 + 2)) return;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &before);
    glBindTexture(GL_TEXTURE_2D, to.color);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &to.width); glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &to.height);
    glBindTexture(GL_TEXTURE_2D, GLuint(before));
    if (to.width < 64 || to.height < 64) return;
    clouds::Camera camera;
    clouds::gl::GetUniformfv(program, clouds::gl::GetUniformLocation(program, "worldToView"), camera.view.data());
    clouds::gl::GetUniformfv(program, clouds::gl::GetUniformLocation(program, "viewToProjection"), camera.projection.data());
    if (!created) { renderer.create(); created = true; }
    if (renderer.draw(scene, camera, to) && !std::exchange(shown, true)) {
        const std::lock_guard lock(shared.gate);
        shared.ready = "Clouds are drawn at " + std::to_string(to.width) + "x" + std::to_string(to.height);
        talks = true;
    }
    ring_renderer.draw(circles, camera, to);
}
inline void APIENTRY clear(GLbitfield mask) {
    const GLuint program = mask == GL_DEPTH_BUFFER_BIT ? std::exchange(world_program, 0) : 0;
    if (program && !broken) {
        // Another mod may finish the light of the world in this call. Without depth writes, the depth stays for the clouds.
        GLboolean writes = GL_TRUE;
        glGetBooleanv(GL_DEPTH_WRITEMASK, &writes);
        glDepthMask(GL_FALSE);
        clear_original(mask);
        glDepthMask(writes);
        try {
            draw_clouds(program);
        } catch (const std::exception& error) {
            broken = true;
            const std::lock_guard lock(shared.gate);
            shared.failure = error.what();
            talks = true;
        }
    }
    clear_original(mask);
}
inline void show(const clouds::Scene& scene, const rings::Set& circles = {}) {
    const std::lock_guard lock(shared.gate);
    shared.scene = scene;
    shared.rings = circles;
}
// Runs when a world opens. By then every mod has loaded and has found the pointers of the game as the driver gave them.
inline void install_clouds() {
    if (use_original) return;
    clouds::gl::load();
    use_original = entry<PFNGLUSEPROGRAMPROC>(use_program_slot);
    clear_original = entry<Clear>(clear_slot);
    if (!use_original || !clear_original) { use_original = nullptr; throw std::runtime_error("The game has no OpenGL pointers yet"); }
    entry<PFNGLUSEPROGRAMPROC>(use_program_slot) = use_program;
    entry<Clear>(clear_slot) = clear;
}
// Returns false when another mod came later. Then the functions stay and draw nothing.
inline bool uninstall_clouds() {
    show({});
    if (!use_original) return true;
    if (entry<PFNGLUSEPROGRAMPROC>(use_program_slot) != use_program || entry<Clear>(clear_slot) != clear) return false;
    entry<PFNGLUSEPROGRAMPROC>(use_program_slot) = use_original;
    entry<Clear>(clear_slot) = clear_original;
    use_original = nullptr;
    return true;
}
}
