// Layout of MT2.exe, Steam build 26719430, as far as this mod needs it.
#pragma once
#include <windows.h>
#include <bcrypt.h>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <string_view>

namespace environment::game {
inline uintptr_t image = 0;
template <class T> T& at(void* object, size_t offset) { return *reinterpret_cast<T*>(static_cast<char*>(object) + offset); }

struct Vec3 {
    float x = 0, y = 0, z = 0;
};

// Functions of the game that this mod calls or wraps. Their content proves the build.
enum Function : uintptr_t {
    update_environment = 0x26eb50,  // (manager, seconds)
    update_particles = 0x271640,    // (particles, seconds)
    set_sky = 0x209220,             // (sky, gradient of 16 floats)
    region_at = 0x32ea20,           // (map, position, 0)
    rotate = 0xa06140,              // (result, rotation, vector)
    ground_at = 0x32ec10,           // (map, position)
    update_high_clouds = 0x2075c0,  // (cloud system, seconds), never called here, its content proves the layout of the clouds
    effect_load = 0x17e620, effect_manager = 0x50e7f0, effect_spawn = 0x189b90, effect_remove = 0x189cc0, effect_done = 0x188960,
};
struct Pin {
    uintptr_t rva;
    size_t length;
    const char* sha256;
};
constexpr Pin pins[] = {
    {update_environment, 634, "cf871b3b79a28910adb391e209d8cb012749023593cfce2971cd0fc8d9b4ce8d"},
    {update_particles, 3142, "342d2a846bf4bd181209d5c73e7f1deac9c92a5df713c3135d0910b1dec2c7b5"},
    {set_sky, 249, "023baf9f3086e8cb3c7524a2802039b215df2200e84c6b133d1e22512c70c31e"},
    {region_at, 123, "5f3f010882cb4b38f2edf07b3a4d57f879ad5619c89f471901883c4c548b5226"},
    {rotate, 339, "74093020512b2f1c2f2d6173d3ccdaf80b100aef9aa41a9b32c7560515553972"},
    {ground_at, 47, "9951307543ab6383ba615cd02bffcdf2b1413a66091378db2a5a5a1d474d7a1f"},
    {update_high_clouds, 1870, "83e64885358c18cca2b51f736a63f2b10816e8965ecd5cc215f31310c1a71483"},
    {effect_load, 1885, "0867a853c3025567c7add0bf7dadb23bdc4f34faccd523aadab99db10f1ba88c"},
    {effect_manager, 119, "c49a300b456027b802e74a84b62b0ff87ec474488288e5269e09271f07a8c0f2"},
    {effect_spawn, 292, "9a4688ec0d6dfb6a8e391e3373964647d00bc141070002b8e75e6a303aeab2d0"},
    {effect_remove, 110, "a6284cc9525282e228b2048026983913e121d908ef6de43ac9c83d51847377c9"},
    {effect_done, 555, "e9ce24579accf30fd6b0978022533e896952b129830293f125d2ff07dadf5290"},
};
constexpr uintptr_t environment_slot = 0x1732a58, particles_slot = 0x1738f20;  // update functions in the vtables

enum Singleton : uintptr_t { shards = 0x13eb440, map = 0x13eb8c0, scene = 0x13eb8d0, main = 0x13eb8f0, clock = 0x13eb9a0, subscribers = 0x13eb690 };
inline void* single(Singleton which) { return *reinterpret_cast<void**>(image + which); }
constexpr uintptr_t forward_vector = 0x16506c0;  // pointer to it

constexpr size_t shard_current = 0x60, shard_dungeon = 0x18, shard_instance = 0x20, shard_kind = 0x48;
constexpr size_t map_regions = 0x238, map_region_count = 0x240;
constexpr size_t main_camera = 0x90, main_redraw_region_light = 0x439;
constexpr size_t camera_rotation = 0x08, camera_position = 0x18, camera_edit = 0x128, camera_edit_weight = 0x130;
constexpr size_t edit_focus = 0x98, weight_value = 0x08;
constexpr size_t clock_day = 0x44, clock_seconds = 0x48, clock_milliseconds = 0x54, clock_speed = 0x58, clock_pause = 0x5c;
constexpr size_t scene_sky = 0x148, scene_clouds = 0x140;
// The clouds of the game drift 400 to 500 units above the ground and add their color to the picture below them.
constexpr uintptr_t high_clouds_vtable = 0x1700cc0;
constexpr size_t high_cloud_list = 0x90, high_cloud_count = 0x98, high_cloud_size = 64, high_cloud_color = 0x1c;

constexpr size_t env_light = 0x90, env_fog = 0xa0, env_gradient = 0xfc, env_gradient_progress = 0x13c, env_gradient_before = 0x144;
constexpr size_t env_mist_density = 0x474, env_mist_height = 0x478, env_mist_color = 0x47c;
constexpr size_t light_direction = 0x14, light_sun = 0x20, light_ambient = 0x30;
constexpr size_t fog_color = 0x00, fog_density = 0x10, fog_clean = 0x1c;

constexpr size_t region_particles = 0x900, region_particle_color = 0x904;
enum Particles : int { none = 0, snow = 1, fireflies = 2, rain = 3, storm = 4, wind = 5, mist = 6 };

constexpr uintptr_t toon_vtable = 0x174b230, brain_vtable = 0x1704100;
constexpr size_t subscriber_list = 0x40, subscriber_count = 0x48, subscriber_toon = 0x80, subscriber_brain = 0x88;
constexpr size_t brain_needs = 0x198;  // seven floats, -100 to 100
enum Need : size_t { health, interact, advance, danger, loot, scenery, inventory };
constexpr size_t toon_position = 0x110, toon_shard = 0x170, toon_building = 0x338, toon_speed = 0x364, toon_travel = 0x478, toon_type = 0x498,
                 toon_mount = 0x628, toon_logged_in = 0x825;
constexpr size_t type_speed = 0x120;

constexpr size_t effect_position = 0x18, effect_color = 0x40, effect_fade = 0x50, effect_stop = 0x60;
// A counted reference to an effect file.
struct EffectFile {
    void* vtable = nullptr;
    void* prototype = nullptr;
};
// The part of a libstdc++ std::string that a function reads from a const reference.
struct String {
    const char* data;
    size_t size;
    char local[16]{};
    explicit String(std::string_view text) : data(text.data()), size(text.size()) {}
};

using Update = void (*)(void*, float);
template <class R, class... A> R call(uintptr_t rva, A... arguments) { return reinterpret_cast<R (*)(A...)>(image + rva)(arguments...); }

inline std::string sha256(const void* data, size_t length) {
    unsigned char hash[32]{};
    const auto status = BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, static_cast<PUCHAR>(const_cast<void*>(data)), ULONG(length), hash, sizeof hash);
    if (status < 0) throw std::runtime_error("SHA-256 failed: " + std::to_string(status));
    std::string text;
    for (const auto byte : hash) {
        text += "0123456789abcdef"[byte >> 4];
        text += "0123456789abcdef"[byte & 15];
    }
    return text;
}
inline void check_build() {
    image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    for (const auto& pin : pins)
        if (sha256(reinterpret_cast<const void*>(image + pin.rva), pin.length) != pin.sha256) {
            char where[32];
            sprintf_s(where, "%llx", static_cast<unsigned long long>(pin.rva));
            throw std::runtime_error(std::string("This MT2.exe build is not supported, or another mod changed the function at ") + where);
        }
}

// Puts a function of this mod in front of one entry of a vtable.
class Swap {
public:
    void install(uintptr_t slot, uintptr_t expected, Update detour) {
        auto* const entry = reinterpret_cast<Update*>(image + slot);
        if (reinterpret_cast<uintptr_t>(*entry) != image + expected) throw std::runtime_error("Another mod already replaced a function that this mod needs");
        write(entry, detour);
        original_ = reinterpret_cast<Update>(image + expected);
        entry_ = entry;
        detour_ = detour;
    }
    // Returns false when another mod came later. Then the function has to stay.
    bool restore() {
        if (!entry_) return true;
        if (*entry_ != detour_) return false;
        write(entry_, original_);
        entry_ = nullptr;
        return true;
    }
    Update original() const { return original_; }

private:
    static void write(Update* entry, Update value) {
        DWORD before = 0;
        if (!VirtualProtect(entry, sizeof *entry, PAGE_READWRITE, &before)) throw std::runtime_error("VirtualProtect failed: " + std::to_string(GetLastError()));
        *entry = value;
        VirtualProtect(entry, sizeof *entry, before, &before);
    }
    Update* entry_ = nullptr;
    Update original_ = nullptr, detour_ = nullptr;
};

// The sounds of the game that fit to things that the player builds.
enum class Sound : int { Remove = 31, Place = 32 };
constexpr uintptr_t play_sound = 0x5149b0, sounds = 0x13eb450, sounds_vtable = 0x1709140;
constexpr size_t sound_count = 0x18;
inline bool play(Sound which) {
    void* const manager = *reinterpret_cast<void**>(image + sounds);
    if (!manager || at<uintptr_t>(manager, 0) != image + sounds_vtable || at<int32_t>(manager, sound_count) != 107) return false;
    call<void>(play_sound, manager, int(which));
    return true;
}

// The world outside of dungeons and buildings that are open in the view, or null.
inline void* open_shard() {
    void* const manager = single(shards);
    void* const shard = manager ? at<void*>(manager, shard_current) : nullptr;
    return shard && !at<void*>(shard, shard_dungeon) && !at<void*>(shard, shard_instance) ? shard : nullptr;
}
// Real seconds at normal speed since the first day of the world.
inline double world_seconds() {
    void* const c = single(clock);
    if (!c) return 0;
    return (double(at<int32_t>(c, clock_day)) * 86400 + at<int32_t>(c, clock_seconds) + at<int32_t>(c, clock_milliseconds) / 1000.0) / 12;
}
}
