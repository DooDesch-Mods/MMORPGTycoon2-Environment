// Day, night and weather for MMORPG Tycoon 2.
//
// The game keeps a light, a sky and particles for each region. This mod changes what the game makes of them in
// each frame and never the regions themselves, so saves stay as the player has made them.
#include "game.h"
#include "graphics.h"
#include "sky.h"
#include "mouse.h"
#include "mt2environment.h"
#include <mt2fw/plugin.h>
#include <nlohmann/json.hpp>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <optional>
#include <random>
#include <vector>

namespace environment {
namespace {
using Json = nlohmann::json;
constexpr const char* mod_id = "doodesch.environment";
constexpr float cloud_radius = 45, cloud_seconds = 90;
constexpr float sky_day[2][3] = {{0.20f, 0.48f, 1.05f}, {1.05f, 1.15f, 1.25f}};

struct Settings {
    bool day_night = true, weather = true, shadows = true, wet = true, lamps = true, flashes = true, visitors = true, messages = true;
    clouds::Quality cloud_quality = clouds::Quality::Automatic;
    float day_minutes = 24, night_share = 0.35f, night_light = 1, weather_minutes = 6, sky = 1;
    std::array<float, kinds> frequency{};
    bool operator==(const Settings&) const = default;
};
constexpr std::array<std::pair<const char*, double>, kinds> frequencies{{{"clear", 2.5}, {"cloudy", 1.2}, {"rain", 1.0}, {"storm", 0.4}, {"snow", 0.4}, {"fog", 0.5}, {"wind", 0.6}}};

// What the player has chosen for this world. It is stored in the save.
struct Choice {
    double shift = 0.08;              // moves the time of day, in cycles
    std::optional<float> hold;        // stopped at this hour
    std::optional<Kind> kind;         // instead of the changing weather
    double until = 0;                 // world time at which the weather changes again, 0 is never
    uint32_t seed = 0;
};

struct LiveCloud {
    Cloud cloud;
    int id = 0;
    void* manager = nullptr;
    void* effect = nullptr;
    float wet = 0;       // stays behind on the ground
    float next_bolt = 0;
    float seed = 0, seen = 1, bolt_age = 10;
    uint64_t gone = 0;   // time at which the effect was told to stop
};
struct Command {
    enum class What { Weather, Hour, Cloud, Remove, RemoveAt } what;
    int kind = 0;
    float a = 0, b = 0, c = 0, d = 0;
};

const MT2FW_Host* host = nullptr;
uint64_t tokens[6]{};
game::Swap environment_swap, particles_swap, think_swap;
bool hooked = false, world_open = false, window_open = false, window_shown = false, blocked = false, effects_ready = false;
Settings settings;
Choice choice;
std::string last_failure;

// The state of this moment. Everything here belongs to the thread that updates the game.
double world_time = 0, cycle = 0, shown_cycle = 0;
float hour = 12, flash = 0, flash_age = 10, next_flash = 5, drift_x = 0, drift_z = 0, wind_x = 0, wind_z = 0, passed = 0;
double animation = 0;
Kind kind = Kind::Clear;
Weather weather;
Light light;
Ground ground;
std::vector<LiveCloud> live_clouds;
std::vector<std::pair<void*, void*>> old_effects;
game::EffectFile rain_file, falling_file, storm_file, snow_file, sun_file, bolt_file;
Color drawn_sun{1, 1, 1}, drawn_ambient{1, 1, 1};
float camera_ground = 0, flash_place = 0;
std::array<float, 3> sun_way{0.35f, 0.9f, 0.2f};  // to the sun or the moon, as the game draws it
void* lit_environment = nullptr;  // the manager whose sky this mod has changed

// The visitors are read in small parts.
size_t visitor_cursor = 0;
double pass_started = 0, pass_seconds = 0;
struct Count {
    int outside = 0, wet = 0, inside = 0, sunny = 0;
} counting, counted;
DWORD game_thread = 0;
uint64_t next_check = 0;

// The tool in the build bar.
bool buttons_ready = false, tool_held = false, tool_removes = false;
Kind tool_kind = Kind::Rain;

// Shared with other threads.
std::mutex shared_gate;
MT2EnvironmentState shared_state{};
Block shared_block;
std::vector<Command> commands;
std::atomic<bool> shared_world{false};

Json request(const char* operation, const Json& arguments) {
    // Without a buffer, the framework names the size it wants and runs nothing.
    static thread_local std::vector<char> output(host->request(host->context, operation, "{}", nullptr, 0));
    const auto encoded = arguments.dump();
    const auto length = host->request(host->context, operation, encoded.c_str(), output.data(), output.size());
    if (!length || length > output.size()) throw std::runtime_error(std::string("No framework response for ") + operation);
    const auto response = Json::parse(output.data(), output.data() + length - 1);
    if (!response.value("ok", false)) throw std::runtime_error(std::string(operation) + ": " + response.value("error", std::string("failed")));
    return response.at("result");
}
void log(const char* level, const std::string& message) {
    try {
        request("log", {{"level", level}, {"message", message}});
    } catch (const std::exception& error) {
        OutputDebugStringA(("error: Environment: " + message + "; log failed: " + error.what() + "\n").c_str());
    }
}
// A cause that repeats every update is written once.
void failure(const std::string& cause) {
    if (cause == last_failure) return;
    last_failure = cause;
    log("error", cause);
}
bool singleplayer() { return request("patches.status", Json::object()).at("authority").at("api.time.set").at("allowed").get<bool>(); }

// ---- Settings and the choices of the player

void define_settings() {
    // The window of the mods shows the settings in this order, under the heading of their group.
    const char* group = "";
    const auto define = [&group](const std::string& key, Json schema) {
        schema["group"] = group;
        request("config.define", {{"key", key}, {"schema", std::move(schema)}});
    };
    const auto check = [&](const char* key, const char* label) { define(key, {{"type", "boolean"}, {"default", true}, {"label", label}}); };
    const auto number = [&](const std::string& key, double value, double low, double high, double step, const std::string& label) {
        define(key, {{"type", "number"}, {"default", value}, {"min", low}, {"max", high}, {"step", step}, {"label", label}});
    };
    group = "Day and night";
    check("day_night", "Day and night");
    number("day_minutes", 24, 4, 120, 1, "Minutes from one morning to the next");
    number("night_share", 0.35, 0.1, 0.6, 0.05, "Share of the night");
    number("night_light", 1, 0.4, 3, 0.1, "Brightness at night");
    check("lamps", "Lamps and windows shine at night");
    group = "Weather";
    check("weather", "Weather");
    number("weather_minutes", 6, 1, 60, 1, "Minutes until the weather changes");
    check("visitors", "Visitors react to the weather");
    check("messages", "Tell me when a thunderstorm comes");
    group = "How often";
    for (size_t i = 0; i < kinds; ++i) number(std::string("often_") + frequencies[i].first, frequencies[i].second, 0, 5, 0.1, std::string("How often: ") + kind_names[i]);
    group = "Picture";
    number("sky", 1, 0, 1, 0.05, "Clouds in the sky, 0 is none");
    define("cloud_quality", {{"type", "string"}, {"default", "Automatic"}, {"options", {"Automatic", "High", "Fast"}}, {"label", "Quality of clouds"}});
    check("shadows", "Shadows of clouds");
    check("wet", "Wet ground, puddles and snow on the ground");
    check("flashes", "Flashes of lightning");
}
void read_settings() {
    const auto get = [](const std::string& key) { return request("config.get", {{"key", key}}); };
    Settings s;
    s.day_night = get("day_night"); s.weather = get("weather"); s.shadows = get("shadows"); s.wet = get("wet"); s.lamps = get("lamps");
    s.flashes = get("flashes"); s.visitors = get("visitors"); s.messages = get("messages");
    s.day_minutes = get("day_minutes"); s.night_share = get("night_share"); s.night_light = get("night_light"); s.weather_minutes = get("weather_minutes");
    s.sky = get("sky");
    const auto quality = get("cloud_quality").get<std::string>();
    s.cloud_quality = quality == "High" ? clouds::Quality::High : quality == "Fast" ? clouds::Quality::Fast : clouds::Quality::Automatic;
    for (size_t i = 0; i < kinds; ++i) s.frequency[i] = get(std::string("often_") + frequencies[i].first);
    settings = s;
}
double current_cycle() { return choice.hold ? cycle_at(*choice.hold, settings.night_share) : world_time / (settings.day_minutes * 60.0) + choice.shift; }

void store_choice() {
    Json row{{"shift", choice.shift}, {"seed", choice.seed}, {"until", choice.until}};
    if (choice.hold) row["hold"] = *choice.hold;
    if (choice.kind) row["kind"] = int(*choice.kind);
    request("storage.set", {{"key", "choice"}, {"value", row}, {"scope", "world"}});
}
void load_choice() {
    choice = {};
    const auto row = request("storage.get", {{"key", "choice"}, {"default", Json::object()}, {"scope", "world"}});
    choice.shift = row.value("shift", choice.shift);
    choice.until = row.value("until", 0.0);
    choice.seed = row.value("seed", 0u);
    if (row.contains("hold")) choice.hold = std::clamp(row.at("hold").get<float>(), 0.f, 23.99f);
    if (row.contains("kind")) choice.kind = Kind(std::clamp(row.at("kind").get<int>(), 0, int(kinds) - 1));
    // Every world gets its own weather. A shared session keeps the number that came with the save.
    if (!choice.seed && singleplayer()) {
        choice.seed = std::random_device{}() | 1;
        store_choice();
    }
}
void set_hour(float wanted, bool hold) {
    wanted = std::clamp(wanted, 0.f, 23.99f);
    if (hold) {
        choice.hold = wanted;
    } else {
        choice.hold.reset();
        choice.shift = 0;
        const double turn = cycle_at(wanted, settings.night_share) - current_cycle();
        choice.shift = turn - std::floor(turn);
    }
    store_choice();
}
void let_time_run() {
    if (choice.hold) set_hour(*choice.hold, false);
}
void set_weather(std::optional<Kind> wanted, float minutes) {
    choice.kind = wanted;
    choice.until = wanted && minutes > 0 ? world_time + minutes * 60 : 0;
    store_choice();
    log("info", wanted ? std::string("Weather set: ") + kind_names[size_t(*wanted)] : "The weather changes by itself again");
}

// ---- Effects

struct View {
    game::Vec3 position, target, forward;
};
std::optional<View> read_view() {
    void* const main = game::single(game::main);
    void* const camera = main ? game::at<void*>(main, game::main_camera) : nullptr;
    if (!camera) return {};
    View v{game::at<game::Vec3>(camera, game::camera_position), {}, {}};
    game::call<void*>(game::rotate, &v.forward, static_cast<void*>(static_cast<char*>(camera) + game::camera_rotation), *reinterpret_cast<void**>(game::image + game::forward_vector));
    void* const edit = game::at<void*>(camera, game::camera_edit);
    void* const weight = game::at<void*>(camera, game::camera_edit_weight);
    if (edit && weight && game::at<float>(weight, game::weight_value) > 0.99f) v.target = game::at<game::Vec3>(edit, game::edit_focus);
    // A camera that follows someone has no point it looks at.
    else v.target = {v.position.x + v.forward.x * 25, v.position.y + v.forward.y * 25, v.position.z + v.forward.z * 25};
    return v;
}
float ground_height(game::Vec3 where) {
    void* const map = game::single(game::map);
    return map ? game::call<float>(game::ground_at, map, &where) : 0;
}
template <class F> F game_files(const char* name) {
    const auto physfs = GetModuleHandleW(L"libphysfs.dll");
    const auto found = physfs ? reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(physfs, name))) : nullptr;
    if (!found) throw std::runtime_error(std::string("The game has no ") + name);
    return found;
}
std::filesystem::path mod_folder() {
    HMODULE self = nullptr;
    wchar_t path[1024]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&mod_folder), &self) ||
        !GetModuleFileNameW(self, path, 1023))
        throw std::runtime_error("Mod folder unknown: " + std::to_string(GetLastError()));
    return std::filesystem::path(path).parent_path();
}
// The clouds are effect files of this mod, which the game reads through its own file system.
void load_effects() {
    if (effects_ready) return;
    const auto folder = (mod_folder() / "data").generic_u8string();
    if (!game_files<int (*)(const char*, const char*, int)>("PHYSFS_mount")(reinterpret_cast<const char*>(folder.c_str()), nullptr, 1))
        throw std::runtime_error("The game did not open the effects of this mod");
    const auto exists = game_files<int (*)(const char*)>("PHYSFS_exists");
    for (const auto& [name, file] : {std::pair{"effect/environment_raincloud.vrt", &rain_file}, std::pair{"effect/environment_rain.vrt", &falling_file}, std::pair{"effect/environment_thundercloud.vrt", &storm_file},
                                     std::pair{"effect/environment_snowcloud.vrt", &snow_file}, std::pair{"effect/environment_sunspot.vrt", &sun_file},
                                     std::pair{"effect/environment_bolt.vrt", &bolt_file}}) {
        if (!exists(name)) throw std::runtime_error(std::string("Missing file ") + name);
        const game::String text(name);
        game::call<void*>(game::effect_load, file, &text);
        if (!file->prototype) throw std::runtime_error(std::string("The game did not load ") + name);
    }
    effects_ready = true;
}
std::pair<void*, void*> spawn(game::EffectFile& file, void* shard, game::Vec3 where) {
    if (!effects_ready || !shard) return {};
    void* const manager = game::call<void*>(game::effect_manager, shard);
    void* const effect = manager ? game::call<void*>(game::effect_spawn, manager, &file, shard) : nullptr;
    if (effect) game::at<game::Vec3>(effect, game::effect_position) = where;
    return {manager, effect};
}
void stop(void* effect) { game::at<uint8_t>(effect, game::effect_stop) = 1; }
game::EffectFile& file_of(Kind which) { return which == Kind::Storm ? storm_file : which == Kind::Snow ? snow_file : which == Kind::Clear ? sun_file : rain_file; }

void strike(void* shard, float x, float z) {
    if (old_effects.size() > 12) return;
    game::Vec3 where{x, 0, z};
    where.y = ground_height(where);
    if (const auto bolt = spawn(bolt_file, shard, where); bolt.second) {
        stop(bolt.second);
        old_effects.push_back(bolt);
    }
}
float chance() {
    static std::minstd_rand engine{std::random_device{}()};
    return std::uniform_real_distribution<float>(0, 1)(engine);
}
void add_cloud(Kind what, float x, float z, float radius, float seconds) {
    if (what != Kind::Rain && what != Kind::Storm && what != Kind::Snow) what = Kind::Clear;
    // A new cloud takes the place of the oldest one.
    size_t staying = 0;
    for (const auto& row : live_clouds) staying += !row.cloud.leaving();
    if (staying >= size_t(max_spots))
        for (auto& row : live_clouds)
            if (!row.cloud.leaving()) { row.cloud.end(); break; }
    static int number = 0;
    LiveCloud next;
    next.id = ++number;
    next.cloud = {what, x, z, std::clamp(radius, 15.f, 120.f), 0, std::clamp(seconds, 5.f, 600.f)};
    next.next_bolt = 3;
    next.seed = chance() * 6.283f;
    live_clouds.push_back(next);
    log("info", std::string(what == Kind::Clear ? "Sunny spot" : kind_names[size_t(what)]) + " over " + std::to_string(int(x)) + ", " + std::to_string(int(z)));
}
// ---- Placing and removing clouds with the mouse

int32_t ask(Command command) {
    if (!shared_world) return 0;
    const std::lock_guard lock(shared_gate);
    if (commands.size() >= 256) return 0;
    commands.push_back(command);
    return 1;
}
void remove_cloud(int id) {
    for (auto& row : live_clouds)
        if (row.id == id && !row.cloud.leaving()) {
            row.cloud.end();
            return log("info", "Cloud " + std::to_string(id) + " removed");
        }
    log("info", "Cloud " + std::to_string(id) + " is already gone");
}
// The cloud whose circle holds this place. Where circles overlap, the one with the closest middle.
const LiveCloud* cloud_at(float x, float z) {
    const LiveCloud* found = nullptr;
    float nearest = 1;
    for (const auto& row : live_clouds)
        if (const float part = std::hypot(x - row.cloud.x, z - row.cloud.z) / row.cloud.radius; !row.cloud.leaving() && part < nearest) { nearest = part; found = &row; }
    return found;
}
constexpr struct { const char* id; const char* name; Kind kind; } tool_choices[]{{"rain", "Rain", Kind::Rain}, {"storm", "Thunder", Kind::Storm}, {"snow", "Snow", Kind::Snow}, {"sun", "Sun", Kind::Clear}};
// The two buttons in the build bar of the game. The Framework puts the tool into the hand of the player and tells about clicks.
void add_buttons() {
    try {
        Json choices = Json::array();
        for (const auto& row : tool_choices) choices.push_back({{"id", row.id}, {"name", row.name}, {"icon", std::string("assets/") + row.id + ".png"}});
        choices.push_back({{"id", "remove"}, {"name", "Remove"}, {"icon", "assets/remove.png"}});
        request("tools.add", {{"id", "clouds"}, {"name", "Clouds"}, {"description", "Makes a cloud above the place you click. It drifts with the wind for 90 seconds, and subscribers below it react. Choose Remove to take a cloud away."},
                              {"icon", "assets/clouds.png"}, {"tab", "Terrain"}, {"radius", 0}, {"choices", choices}});
        request("tools.add", {{"id", "window"}, {"type", "button"}, {"name", "Day and Weather"}, {"description", "Choose the time of day and the weather."}, {"icon", "assets/weather.png"}, {"tab", "Terrain"}});
        buttons_ready = true;
    } catch (const std::exception& error) {
        log("error", std::string("No buttons in the build bar: ") + error.what());
    }
}
void MT2FW_CALL on_tool(void*, const char* data, size_t length) {
    try {
        const auto event = Json::parse(data, data + length);
        const auto action = event.at("action").get<std::string>();
        if (event.at("tool") == "window") {
            if (action == "click") window_open = !window_open;
            return;
        }
        if (event.contains("choice") && event["choice"].is_string()) {
            tool_removes = event["choice"] == "remove";
            for (const auto& row : tool_choices)
                if (event["choice"] == row.id) tool_kind = row.kind;
        }
        if (action == "selected") tool_held = true;
        else if (action == "put_away") tool_held = false;
        else if (action == "click" && game::open_shard())
            ask({tool_removes ? Command::What::RemoveAt : Command::What::Cloud, int(tool_kind), event.at("x").get<float>(), event.at("z").get<float>(), cloud_radius, cloud_seconds});
        else if (action == "remove") ask({Command::What::Remove, std::stoi(event.at("thing").get<std::string>())});
    } catch (const std::exception& error) {
        failure(std::string("Build bar: ") + error.what());
    }
}
// Tells the demolition tool where the clouds are. They drift, so it needs their places anew while it is in hand.
void share_clouds(bool demolishing) {
    static uint64_t next = 0;
    static std::pair<size_t, int> told;
    if (!buttons_ready) return;
    Json things = Json::array();
    for (const auto& row : live_clouds)
        if (!row.cloud.leaving()) things.push_back({{"id", std::to_string(row.id)}, {"x", row.cloud.x}, {"z", row.cloud.z}, {"radius", row.cloud.radius}});
    const auto now = GetTickCount64();
    const std::pair count{things.size(), live_clouds.empty() ? 0 : live_clouds.back().id};
    if (count == told && (!demolishing || now < next || things.empty())) return;
    next = now + 100;
    told = count;
    try {
        request("tools.things", {{"id", "clouds"}, {"things", things}});
    } catch (const std::exception& error) {
        buttons_ready = false;
        log("error", std::string("The demolition tool does not see the clouds: ") + error.what());
    }
}
Color tone_of(Kind which) {
    switch (which) {
    case Kind::Storm: return {0.72f, 0.50f, 1.00f};
    case Kind::Snow: return {0.92f, 0.97f, 1.00f};
    case Kind::Clear: return {1.00f, 0.84f, 0.30f};
    default: return {0.30f, 0.72f, 1.00f};
    }
}
// While a tool for clouds is in hand, circles on the ground show where they work. The clouds themselves hang too high to see.
rings::Set circles() {
    rings::Set set;
    const bool here = game::open_shard() != nullptr, held = here && tool_held, demolishing = here && !held && mouse::demolishing();
    const bool removing = demolishing || (held && tool_removes);
    share_clouds(demolishing);
    if (!held && !demolishing) return set;
    set.seconds = float(std::fmod(animation, 100000.0));
    const auto aim = mouse::aim();
    constexpr Color red_tone{1.00f, 0.25f, 0.18f};
    const LiveCloud* const marked = removing && aim ? cloud_at(aim->x, aim->z) : nullptr;
    for (const auto& row : live_clouds) {
        if (row.cloud.leaving()) continue;
        const bool red = &row == marked;
        set.add({row.cloud.x, row.cloud.z, row.cloud.radius, red ? red_tone : tone_of(row.cloud.kind), red ? 1.f : 0.75f, red ? 0.4f : 0.f, 0});
    }
    if (held && aim && tool_removes) set.add({aim->x, aim->z, 8, red_tone, 1, 0, 0});
    else if (held && aim) set.add({aim->x, aim->z, cloud_radius, tone_of(tool_kind), 1, 0.35f, 1});
    return set;
}

// The game's own rain falls close to the camera and is hard to see from above. This one falls around the place in view.
std::pair<void*, void*> falling;
void end_rain() {
    if (!falling.second) return;
    stop(falling.second);
    old_effects.push_back(falling);
    falling = {};
}
void update_rain(void* shard, const View& view) {
    const float away = std::hypot(view.position.x - view.target.x, view.position.y - view.target.y, view.position.z - view.target.z);
    const float strength = weather.rain * smooth(25, 60, away) * (1 - smooth(350, 600, away));
    if (!shard || strength < 0.03f || weather.snow > weather.rain) return end_rain();
    game::Vec3 where{view.target.x, 0, view.target.z};
    where.y = ground_height(where);
    if (!falling.second) falling = spawn(falling_file, shard, where);
    if (!falling.second) return;
    game::at<game::Vec3>(falling.second, game::effect_position) = where;
    auto* const tint = &game::at<float>(falling.second, game::effect_color);
    tint[0] = tint[1] = tint[2] = mix(1, 0.50f, light.night);
    tint[3] = strength;
}
void end_clouds(bool world_gone) {
    if (world_gone) falling = {};
    else end_rain();
    for (auto& row : live_clouds) {
        if (row.effect && !world_gone) {
            stop(row.effect);
            old_effects.emplace_back(row.manager, row.effect);
        }
    }
    live_clouds.clear();
    if (world_gone) old_effects.clear();  // the game has removed them with the world
}
void update_clouds(void* shard, const View& view, float seconds) {
    for (auto& row : live_clouds) {
        auto& c = row.cloud;
        c.age += seconds;
        const bool alive = c.age < c.life;
        if (alive && c.kind != Kind::Clear) {
            c.x += wind_x * seconds * 0.35f;
            c.z += wind_z * seconds * 0.35f;
        }
        const float rain = c.kind == Kind::Rain || c.kind == Kind::Storm ? c.strength() : 0;
        row.wet = std::max(rain, std::max(0.f, row.wet - seconds / 60));
        game::Vec3 where{c.x, 0, c.z};
        where.y = ground_height(where);
        if (alive && !row.effect && shard) std::tie(row.manager, row.effect) = spawn(file_of(c.kind), shard, where);
        if (row.effect && !alive) {
            stop(row.effect);
            old_effects.emplace_back(row.manager, row.effect);
            row.effect = nullptr;
        }
        if (!row.effect) continue;
        game::at<game::Vec3>(row.effect, game::effect_position) = where;
        // From above, the view goes through the cloud that lies between the camera and the place that the player looks at.
        const float height = std::max(clouds::body_base, where.y + 250) + 20, camera_height = view.position.y - view.target.y;
        row.seen = 1;
        if (view.position.y > height && camera_height > 1) {
            const float part = (height - view.target.y) / camera_height;
            const float beside = std::hypot(mix(view.target.x, view.position.x, part) - c.x, mix(view.target.z, view.position.z, part) - c.z);
            row.seen = mix(0.50f, 1, smooth(c.radius, c.radius * 2, beside));
        }
        row.bolt_age += seconds;
        const Color shade = c.kind == Kind::Clear ? Color{1, 1, 1} : mix({1, 1, 1}, {0.36f, 0.40f, 0.56f}, light.night);
        auto* const tint = &game::at<float>(row.effect, game::effect_color);
        tint[0] = shade.r; tint[1] = shade.g; tint[2] = shade.b;
        tint[3] = c.strength();
        if (c.kind == Kind::Storm && alive && (row.next_bolt -= seconds) < 0) {
            row.next_bolt = 2 + 5 * chance();
            row.bolt_age = 0;
            const float turn = chance() * 6.283f, away = std::sqrt(chance()) * c.radius * 0.8f;
            strike(shard, c.x + std::cos(turn) * away, c.z + std::sin(turn) * away);
            if (settings.flashes && std::hypot(view.target.x - c.x, view.target.z - c.z) < 250) flash_age = 0;
        }
    }
    update_rain(shard, view);
    std::erase_if(live_clouds, [](const LiveCloud& row) { return row.cloud.age >= row.cloud.life && row.wet <= 0 && !row.effect; });
    std::erase_if(old_effects, [](const auto& row) {
        if (!game::call<bool>(game::effect_done, row.second)) return false;
        game::call<void>(game::effect_remove, row.first, row.second);
        return true;
    });
}

// The game's own clouds are light grey at any hour. They would glow at night and lie as white smears over a storm.
// They make room for the clouds of this mod when those come into view.
void tint_high_clouds(bool normal, float height = 0) {
    void* const scene = game::single(game::scene);
    void* const system = scene ? game::at<void*>(scene, game::scene_clouds) : nullptr;
    if (!system || game::at<uintptr_t>(system, 0) != game::image + game::high_clouds_vtable) return;
    auto* const list = game::at<char*>(system, game::high_cloud_list);
    const auto count = game::at<uint64_t>(system, game::high_cloud_count);
    if (!list || count > 500) return;
    const float bad = std::max({weather.rain, weather.snow, weather.fog});
    const Color shade = normal ? Color{1, 1, 1} : mix({0.12f, 0.15f, 0.24f}, {1, 1, 1}, light.daylight) * (1 - 0.85f * bad) * (settings.weather && settings.sky > 0 ? 1 - smooth(0, 0.5f, clouds::shown_from(height)) : 1.f);
    for (uint64_t i = 0; i < count; ++i) {
        // The game picks a grey between 0.1 and 0.3 for each cloud.
        const float grey = 0.1f + 0.2f * std::fmod(float(i) * 0.618f, 1.f);
        auto* const color = &game::at<float>(list + i * game::high_cloud_size, game::high_cloud_color);
        color[0] = grey * shade.r; color[1] = grey * shade.g; color[2] = grey * shade.b;
    }
}

// The weather at one place, with the clouds of the player.
Weather weather_at(float x, float z, bool* sunny = nullptr) {
    Weather w = weather;
    for (const auto& row : live_clouds) {
        const float inside = row.cloud.at(x, z);
        if (inside <= 0) continue;
        switch (row.cloud.kind) {
        case Kind::Storm: w.storm = std::max(w.storm, inside); [[fallthrough]];
        case Kind::Rain: w.rain = std::max(w.rain, inside); break;
        case Kind::Snow: w.snow = std::max(w.snow, inside); break;
        default:
            w.rain *= 1 - inside; w.snow *= 1 - inside; w.storm *= 1 - inside; w.fog *= 1 - inside;
            if (sunny && inside > 0.4f) *sunny = true;
        }
    }
    return w;
}

// ---- What the game draws

void* sky_of_game() {
    void* const scene = game::single(game::scene);
    return scene ? game::at<void*>(scene, game::scene_sky) : nullptr;
}
// The sky as the game would draw it now.
void read_sky(void* environment, float (&g)[16]) {
    const auto* const next = &game::at<float>(environment, game::env_gradient);
    const auto* const before = &game::at<float>(environment, game::env_gradient_before);
    const float t = clamp01(game::at<float>(environment, game::env_gradient_progress)), step = t * t * (3 - 2 * t);
    for (int i = 0; i < 16; ++i) g[i] = mix(before[i], next[i], step);
}
// The game draws its sky again only when the region changes, so the mod puts it back.
void restore_sky() {
    void* const sky = sky_of_game();
    if (!lit_environment || !sky) return;
    float g[16];
    read_sky(std::exchange(lit_environment, nullptr), g);
    game::call<void>(game::set_sky, sky, static_cast<float*>(g));
}
void change_light(void* environment) {
    if (!game::open_shard()) return;
    if (void* const lamp = game::at<void*>(environment, game::env_light)) {
        auto* const sun = &game::at<float>(lamp, game::light_sun);
        auto* const ambient = &game::at<float>(lamp, game::light_ambient);
        const float sun_factor[]{drawn_sun.r, drawn_sun.g, drawn_sun.b}, ambient_factor[]{drawn_ambient.r, drawn_ambient.g, drawn_ambient.b};
        for (int i = 0; i < 3; ++i) { sun[i] *= sun_factor[i]; ambient[i] *= ambient_factor[i]; }
        if (settings.day_night) {
            auto* const direction = &game::at<float>(lamp, game::light_direction);
            const auto now = direction_at(hour, direction);
            for (int i = 0; i < 3; ++i) direction[i] = now[size_t(i)];
        }
        const auto* const way = &game::at<float>(lamp, game::light_direction);
        const float length = std::max(std::hypot(way[0], way[1], way[2]), 0.001f);
        for (int i = 0; i < 3; ++i) sun_way[size_t(i)] = way[i] / length;
    }
    const float bright = flash * 0.55f;
    if (void* const fog = game::at<void*>(environment, game::env_fog)) {
        auto* const color = &game::at<float>(fog, game::fog_color);
        const float horizon[]{light.horizon.r, light.horizon.g, light.horizon.b}, glow[]{light.glow.r, light.glow.g, light.glow.b};
        for (int i = 0; i < 3; ++i) color[i] = clamp01(color[i] * horizon[i] + glow[i] * 0.7f + bright);
        game::at<float>(fog, game::fog_density) *= 1 + 2.4f * weather.fog + 0.7f * weather.rain + 0.8f * weather.snow;
        game::at<uint8_t>(fog, game::fog_clean) = 0;
    }
    if (weather.fog > 0.02f) {
        game::at<float>(environment, game::env_mist_density) = std::max(game::at<float>(environment, game::env_mist_density), 0.0016f * weather.fog);
        game::at<float>(environment, game::env_mist_height) = camera_ground + 7;
        auto* const color = &game::at<float>(environment, game::env_mist_color);
        const float day[]{0.80f * light.horizon.r, 0.84f * light.horizon.g, 0.88f * light.horizon.b};
        for (int i = 0; i < 3; ++i) color[i] = day[i];
        color[3] = 1;
    }
    // The sky goes from the horizon over a middle to the top. The game stores the points as {A, B - A, C, C - B}.
    void* const sky = sky_of_game();
    if (!sky) return;
    float g[16];
    read_sky(environment, g);
    const float horizon[]{light.horizon.r, light.horizon.g, light.horizon.b}, top[]{light.top.r, light.top.g, light.top.b}, glow[]{light.glow.r, light.glow.g, light.glow.b};
    const float grey = weather.cover * weather.density * 0.75f;
    const auto cloudy = [grey](const float* color, float (&out)[3]) {
        const float level = color[0] * 0.30f + color[1] * 0.55f + color[2] * 0.15f;
        for (int i = 0; i < 3; ++i) out[i] = mix(color[i], level, grey);
    };
    const float middle_in[]{g[0] + g[4], g[1] + g[5], g[2] + g[6]};
    float a[3], b[3], c[3];
    cloudy(g, a); cloudy(middle_in, b); cloudy(g + 8, c);
    for (int i = 0; i < 3; ++i) {
        a[i] = clamp01(a[i] * horizon[i] + glow[i] + bright);
        b[i] = clamp01(b[i] * (horizon[i] + top[i]) * 0.5f + glow[i] * 0.35f + bright);
        c[i] = clamp01(c[i] * top[i] + bright * 0.7f);
        g[i] = a[i]; g[4 + i] = b[i] - a[i]; g[8 + i] = c[i]; g[12 + i] = c[i] - b[i];
    }
    game::call<void>(game::set_sky, sky, static_cast<float*>(g));
    lit_environment = environment;
}
void environment_detour(void* environment, float seconds) {
    environment_swap.original()(environment, seconds);
    if (world_open) change_light(environment);
}

int particles_of(const Weather& w, int own) {
    // Where the player lets it always snow, rain falls as snow.
    if (w.snow > 0.05f && w.snow >= w.rain) return game::snow;
    if (w.rain > 0.05f) return own == game::snow ? game::snow : w.storm > 0.4f ? game::storm : game::rain;
    if (own != game::none) return own;
    if (w.fog > 0.25f) return game::mist;
    if (w.wind > 0.6f) return game::wind;
    if (light.night > 0.75f && w.cover < 0.5f && ground.snow < 0.1f) return game::fireflies;
    return game::none;
}
// The game shows the particles of the region in front of the camera. The kind changes only during this call.
void particles_detour(void* particles, float seconds) {
    const auto original = particles_swap.original();
    void* const map = game::single(game::map);
    const auto view = world_open && map && game::open_shard() ? read_view() : std::nullopt;
    if (!view) return original(particles, seconds);
    game::Vec3 front{view->position.x + view->forward.x * 20, view->position.y + view->forward.y * 20, view->position.z + view->forward.z * 20};
    void* const region = game::call<void*>(game::region_at, map, &front, 0);
    if (!region) return original(particles, seconds);
    auto& shown = game::at<int32_t>(region, game::region_particles);
    auto& color = game::at<std::array<float, 4>>(region, game::region_particle_color);
    const auto own = shown;
    const auto own_color = color;
    const auto here = weather_at(front.x, front.z);
    const int wanted = particles_of(here, own);
    if (wanted != own) {
        const float bright = wanted == game::fireflies ? 1 : mix(1, 0.40f, light.night);
        const float amount = wanted == game::snow ? std::max(here.snow, here.rain) : wanted == game::rain || wanted == game::storm ? here.rain : wanted == game::mist ? here.fog : 1;
        color = {bright, bright, bright, clamp01(0.25f + amount)};
        shown = wanted;
    } else if (own != game::fireflies && light.night > 0) {
        for (int i = 0; i < 3; ++i) color[size_t(i)] *= mix(1, 0.40f, light.night);
    }
    original(particles, seconds);
    shown = own;
    color = own_color;
}

// ---- Visitors

// In the open world of the game, not in a dungeon.
bool in_open_world(void* toon) {
    if (!toon || game::at<uintptr_t>(toon, 0) != game::image + game::toon_vtable || !game::at<uint8_t>(toon, game::toon_logged_in)) return false;
    void* const shard = game::at<void*>(toon, game::toon_shard);
    return shard && game::at<int32_t>(shard, game::shard_kind) == 0;
}
// The game gives a visitor the normal speed back in every step, right before he decides where to go. A walk keeps the speed it starts with.
void think_detour(void* brain, float seconds) {
    if (world_open && settings.visitors && !blocked) {
        void* const toon = game::at<void*>(brain, game::brain_toon);
        if (GetCurrentThreadId() != game_thread) {
            static std::atomic<bool> told = false;
            if (!told.exchange(true)) log("warn", "Visitors think on another thread. They keep their normal speed");
        } else if (in_open_world(toon) && !game::at<void*>(toon, game::toon_building) && !game::at<void*>(toon, game::toon_mount) && !game::at<uint8_t>(toon, game::toon_travel)) {
            auto& speed = game::at<float>(toon, game::toon_speed);
            void* const type = game::at<void*>(toon, game::toon_type);
            const auto& where = game::at<game::Vec3>(toon, game::toon_position);
            // Another speed than the normal one comes from something else.
            if (type && speed == game::at<float>(type, game::type_speed)) speed *= mood_of(weather_at(where.x, where.z), light.night, false, settings.weather).pace;
        }
    }
    think_swap.original()(brain, seconds);
}
void react(void* subscriber, float seconds) {
    void* const toon = game::at<void*>(subscriber, game::subscriber_toon);
    void* const brain = game::at<void*>(subscriber, game::subscriber_brain);
    if (!brain || game::at<uintptr_t>(brain, 0) != game::image + game::brain_vtable || !in_open_world(toon)) return;
    if (game::at<void*>(toon, game::toon_building)) {
        ++counting.inside;
        return;
    }
    ++counting.outside;
    bool sunny = false;
    const auto& where = game::at<game::Vec3>(toon, game::toon_position);
    const auto here = weather_at(where.x, where.z, &sunny);
    const auto mood = mood_of(here, light.night, sunny, settings.weather);
    counting.wet += here.rain > 0.2f || here.snow > 0.2f;
    counting.sunny += sunny;
    auto* const needs = &game::at<float>(brain, game::brain_needs);
    needs[game::scenery] = std::clamp(needs[game::scenery] + mood.scenery * seconds, -100.f, 100.f);
    needs[game::interact] = std::clamp(needs[game::interact] + mood.company * seconds, -100.f, 100.f);
}
void update_visitors() {
    void* const manager = game::single(game::subscribers);
    if (!manager) return;
    auto** const list = game::at<void**>(manager, game::subscriber_list);
    const auto count = size_t(std::max(game::at<int32_t>(manager, game::subscriber_count), 0));
    if (!settings.visitors || blocked) {
        counted = {};
        return;
    }
    if (!list || !count) return;
    if (visitor_cursor >= count) {
        visitor_cursor = 0;
        counted = std::exchange(counting, {});
        pass_seconds = std::clamp(world_time - pass_started, 0.0, 30.0);
        pass_started = world_time;
    }
    for (const size_t end = std::min(count, visitor_cursor + count / 40 + 50); visitor_cursor < end; ++visitor_cursor)
        if (list[visitor_cursor]) react(list[visitor_cursor], float(pass_seconds));
}

// ---- Time

void take_commands() {
    std::vector<Command> taken;
    {
        const std::lock_guard lock(shared_gate);
        taken.swap(commands);
    }
    for (const auto& c : taken) {
        if (c.what == Command::What::Weather) set_weather(c.kind < 0 ? std::nullopt : std::optional(Kind(c.kind)), c.a);
        else if (c.what == Command::What::Hour) set_hour(c.a, c.b != 0);
        else if (c.what == Command::What::Remove) remove_cloud(c.kind);
        else if (c.what == Command::What::RemoveAt) {
            if (const auto* const row = cloud_at(c.a, c.b)) remove_cloud(row->id);
            else log("info", "No cloud over " + std::to_string(int(c.a)) + ", " + std::to_string(int(c.b)));
        }
        else add_cloud(Kind(c.kind), c.a, c.b, c.c, c.d);
    }
}
void choose_weather(bool at_once) {
    if (choice.kind && choice.until > 0 && world_time >= choice.until) set_weather({}, 0);
    const auto period = int64_t(std::floor(world_time / (settings.weather_minutes * 60.0)));
    const Kind next = !settings.weather ? Kind::Clear : choice.kind ? *choice.kind : forecast(choice.seed, period, settings.frequency);
    if (next == kind && !at_once) return;
    const bool storm = next == Kind::Storm && kind != Kind::Storm && !choice.kind;
    kind = next;
    if (at_once) return;
    request("events.emit", {{"name", std::string(mod_id) + ":weather"}, {"data", {{"kind", kind_names[size_t(kind)]}}}});
    if (storm && settings.messages) request("ui.notify", {{"text", "A thunderstorm is coming."}, {"seconds", 5}});
}
void publish(const View& view) {
    MT2EnvironmentState s{};
    s.size = sizeof s;
    s.flags = (settings.day_night ? MT2ENVIRONMENT_DAY_NIGHT : 0) | (settings.weather ? MT2ENVIRONMENT_WEATHER : 0) | (settings.shadows ? MT2ENVIRONMENT_CLOUD_SHADOWS : 0) |
              (settings.wet ? MT2ENVIRONMENT_WETNESS : 0);
    s.hour = hour; s.daylight = light.daylight; s.cloud_cover = weather.cover; s.cloud_density = weather.density; s.wind_x = wind_x; s.wind_z = wind_z;
    s.rain = weather.rain; s.snow = weather.snow; s.fog = weather.fog; s.wetness = settings.wet ? ground.wet : 0; s.puddles = settings.wet ? ground.puddles : 0; s.flash = flash;
    const Color screen[]{light.top, light.horizon}, glow[]{light.glow * 0.2f, light.glow};
    for (int i = 0; i < 2; ++i) {
        const float factor[]{screen[i].r, screen[i].g, screen[i].b}, extra[]{glow[i].r, glow[i].g, glow[i].b};
        for (int k = 0; k < 3; ++k) {
            const float value = sky_day[i][k] * std::pow(factor[k], 2.2f) + std::pow(extra[k], 2.2f) * 2 + flash * 0.25f;
            (i ? s.sky_horizon : s.sky_top)[k] = value;
        }
    }

    Block b;
    if (game::open_shard()) {
        const float shine = settings.lamps && settings.day_night ? light.night : -1;
        b.sun[0] = drawn_sun.r; b.sun[1] = drawn_sun.g; b.sun[2] = drawn_sun.b; b.sun[3] = light.night;
        b.ambient[0] = drawn_ambient.r; b.ambient[1] = drawn_ambient.g; b.ambient[2] = drawn_ambient.b; b.ambient[3] = shine < 0 ? 1 : mix(0.45f, 1.35f, shine);
        if (settings.wet) { b.ground[0] = ground.wet; b.ground[1] = ground.puddles; b.ground[2] = ground.snow; }
        b.ground[3] = float(std::fmod(animation, 3600.0));
        if (settings.shadows) { b.clouds[0] = weather.cover; b.clouds[1] = weather.density * (1 - light.night * 0.6f); }
        // The shadow of a cloud in the sky lies where the sun throws it.
        const float slope = settings.sky > 0 ? (clouds::layer_base + 20) / std::max(sun_way[1], 0.5f) : 0;
        b.clouds[2] = drift_x + sun_way[0] * slope; b.clouds[3] = drift_z + sun_way[2] * slope;
        // The scale of the state is that of the scene before the sky mirrors in it. A mirror shows a little less.
        for (int k = 0; k < 3; ++k) { b.sky_top[k] = std::min(s.sky_top[k] * 0.8f, 1.f); b.sky_horizon[k] = std::min(s.sky_horizon[k] * 0.8f, 1.f); }
        b.sky_horizon[3] = shine < 0 ? 0 : smooth(0.25f, 0.8f, shine);
        b.glow[0] = shine < 0 ? 1 : mix(0.6f, 2.8f, shine);
        b.glow[1] = weather.rain;
        int count = 0;
        for (const auto& row : live_clouds) {
            if (count >= max_spots) break;
            const auto& c = row.cloud;
            if (std::hypot(c.x - view.target.x, c.z - view.target.z) > 3000) continue;
            const float strength = c.strength();
            auto& spot = b.spots[count];
            auto& info = b.spot_info[count];
            spot[0] = c.x; spot[1] = c.z; spot[2] = c.radius; spot[3] = settings.wet ? row.wet : 0;
            info[0] = settings.shadows && c.kind != Kind::Clear ? strength * (c.kind == Kind::Storm ? 0.65f : 0.45f) : 0;
            info[1] = settings.wet && c.kind == Kind::Snow ? std::min(strength, c.age / 25) : 0;
            info[2] = c.kind == Kind::Clear ? strength : 0;
            ++count;
        }
        b.glow[2] = float(count);
    }
    const std::lock_guard lock(shared_gate);
    shared_state = s;
    shared_block = b;
}
void show_clouds(const View& view) {
    clouds::Scene s;
    s.visible = game::open_shard() != nullptr;
    if (s.visible) {
        clouds::look(s, light, weather, flash);
        s.seconds = float(std::fmod(animation, 100000.0));
        s.flash_place = flash_place;
        s.sun = sun_way;
        s.target = {view.target.x, view.target.y, view.target.z};
        s.layer_strength = settings.weather && settings.sky > 0 ? 1.f : 0.f;
        s.cover = weather.cover * settings.sky;
        s.drift_x = drift_x; s.drift_z = drift_z;
        s.quality = settings.cloud_quality;
        for (const auto& row : live_clouds) {
            const auto& c = row.cloud;
            if (c.kind == Kind::Clear || c.age >= c.life || s.bodies >= max_spots) continue;
            const float spark = settings.flashes && c.kind == Kind::Storm ? std::exp(-row.bolt_age * 7) : 0;
            auto& body = s.body[size_t(s.bodies++)] = clouds::body_of(c.kind, c.x, ground_height({c.x, 0, c.z}), c.z, c.radius, c.strength(), row.seed, spark);
            body.strength *= row.seen;
        }
    }
    graphics::show(s, circles());
    if (graphics::talks.exchange(false)) {
        std::string ready, failed;
        {
            const std::lock_guard lock(graphics::shared.gate);
            ready.swap(graphics::shared.ready); failed.swap(graphics::shared.failure);
        }
        if (!ready.empty()) log("info", ready);
        if (!failed.empty()) log("error", "No clouds in the picture: " + failed);
    }
}
void advance(float real_seconds) {
    const double now = game::world_seconds();
    const double elapsed = std::clamp(now - world_time, 0.0, 5.0);
    world_time = now;
    passed = float(elapsed);
    animation += real_seconds;
    take_commands();
    // A jump in the time of day runs through the hours between.
    const double target = settings.day_night ? current_cycle() : cycle_at(12, settings.night_share);
    double way = target - shown_cycle;
    way -= std::floor(way);
    if (way > 0.9999 || way < elapsed / (settings.day_minutes * 60.0) + 0.002) shown_cycle = target;
    else shown_cycle += way * (1 - std::exp(-double(real_seconds) * 2.2)) + 0.0005;
    hour = settings.day_night ? hour_at(shown_cycle, settings.night_share) : 12;

    choose_weather(false);
    const auto goal = weather_of(kind);
    const float seconds = std::max(passed, std::min(real_seconds, 0.1f));
    approach(weather, settings.weather ? goal : Weather{0, 0, 0, 0, 0, 0, 0}, seconds);
    ground.step(weather, passed, settings.day_night ? smooth(-0.15f, 0.25f, std::sin((hour - 6) / 12 * std::numbers::pi_v<float>)) : 1);
    const float force = 1.5f + 9 * weather.wind, turn = float(world_time / 900) + float(choice.seed % 628) / 100;
    wind_x = std::cos(turn) * force; wind_z = std::sin(turn) * force;
    // The noise repeats nowhere, but large numbers lose their fraction on the graphics card.
    drift_x = std::fmod(drift_x - wind_x * passed, 60000.f); drift_z = std::fmod(drift_z - wind_z * passed, 60000.f);

    flash_age += real_seconds;
    if (weather.storm > 0.5f && settings.flashes && passed > 0 && (next_flash -= real_seconds) < 0) {
        next_flash = 5 + 14 * chance();
        flash_age = 0;
        flash_place = chance();
        if (const auto view = read_view()) strike(game::open_shard(), view->target.x + (chance() - 0.5f) * 260, view->target.z + (chance() - 0.5f) * 260);
    }
    flash = settings.flashes ? std::exp(-flash_age * 14) + (flash_age > 0.16f ? 0.7f * std::exp(-(flash_age - 0.16f) * 7) : 0) : 0;
    if (flash < 0.004f) flash = 0;
    flash = std::min(flash, 1.f);

    light = light_at(hour, weather, settings.night_light);
    drawn_sun = light.sun;
    drawn_ambient = light.ambient + Color{0.55f, 0.62f, 0.85f} * flash;
}
// The game keeps the light of all regions in two textures and draws them again only when it is told to. It draws them
// before on_render hands the new light to the graphics card, so each drawing shows the light of the picture before.
// Without the drawings after the last change, a jump in the time of day would leave the land in the old light.
int light_drawings = 0;  // still to do after the last change, or after a world opens
void redraw_region_light() {
    static Color sun{-1, 0, 0}, ambient;
    static uint64_t last = 0;
    const auto differs = [](Color a, Color b) { return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b)}) > 0.004f; };
    const auto now = GetTickCount64();
    const bool changed = differs(sun, drawn_sun) || differs(ambient, drawn_ambient);
    if ((!changed && !light_drawings) || (now < last + (changed ? 66 : 250) && flash == 0)) return;
    void* const main = game::single(game::main);
    if (!main) return;
    light_drawings = changed ? 4 : light_drawings - 1;
    last = now;
    sun = drawn_sun; ambient = drawn_ambient;
    game::at<uint8_t>(main, game::main_redraw_region_light) = 1;
}

void uninstall() {
    if (!hooked) return;
    if (!environment_swap.restore()) log("warn", "Another mod uses the light of the game. This mod stays in front of it");
    if (!particles_swap.restore()) log("warn", "Another mod uses the particles of the game. This mod stays in front of it");
    if (!think_swap.restore()) log("warn", "Another mod uses the decisions of visitors. This mod stays in front of it");
    hooked = false;
}
void MT2FW_CALL on_update(void*, const char*, size_t) {
    static auto before = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    const float real_seconds = std::clamp(std::chrono::duration<float>(now - before).count(), 0.f, 0.5f);
    before = now;
    game_thread = GetCurrentThreadId();
    if (!world_open) return;
    try {
        if (const auto tick = GetTickCount64(); tick >= next_check) {
            next_check = tick + 1000;
            blocked = !singleplayer();
        }
        const auto view = read_view();
        if (!view) return;
        camera_ground = ground_height(view->target);
        advance(real_seconds);
        update_clouds(game::open_shard(), *view, passed);
        tint_high_clouds(!settings.weather && !settings.day_night, view->position.y);
        redraw_region_light();
        publish(*view);
        show_clouds(*view);
        update_visitors();
        static unsigned told = 0;
        if (const unsigned missed = graphics::missed; missed != told) {
            told = missed;
            log("warn", std::to_string(missed) + " shaders have another structure and stay as they are");
        }
        last_failure.clear();
    } catch (const std::exception& error) {
        failure(error.what());
    }
}

// ---- The window

std::string clock_text(float at) {
    char text[8];
    const int minutes = int(at * 60);
    sprintf_s(text, "%02d:%02d", minutes / 60 % 24, minutes % 60);
    return text;
}
std::string weather_text() {
    if (!settings.weather) return "Off in the settings of this mod";
    const std::string now = kind_names[size_t(kind)];
    if (!choice.kind) return now;
    return choice.until > 0 ? now + ", chosen for " + std::to_string(std::max(1, int(std::ceil((choice.until - world_time) / 60)))) + " more minutes" : now + ", chosen by you";
}
constexpr int window_width = 660, window_height = 508;
constexpr std::pair<float, const char*> hours[]{{7.f, "Morning"}, {12.f, "Noon"}, {17.4f, "Sunset"}, {0.f, "Midnight"}};
// The game keeps the layout of the window. Only texts and states change while it is open.
Json window_widgets() {
    Json list = Json::array();
    const bool open = world_open;
    const auto panel = [&](const char* id, int y, int height) {
        list.push_back({{"type", "panel"}, {"id", id}, {"x", 16}, {"y", y}, {"width", 628}, {"height", height}, {"tone", "subtle"}, {"visible", open}});
    };
    const auto text = [&](const char* id, int x, int y, int width, int height, const std::string& value, int size, const char* tone, bool visible) {
        list.push_back({{"type", "text"}, {"id", id}, {"x", x}, {"y", y}, {"width", width}, {"height", height}, {"text", value}, {"size", size}, {"tone", tone}, {"visible", visible}});
    };
    const auto button = [&](const std::string& id, int x, int y, int width, const std::string& value, const char* style, bool selected, bool disabled) {
        list.push_back({{"type", "button"}, {"id", id}, {"x", x}, {"y", y}, {"width", width}, {"height", 34}, {"text", value}, {"size", 15}, {"style", style},
                        {"selected", selected}, {"disabled", disabled}, {"visible", open}});
    };
    const auto column = [](size_t i) { return 32 + int(i) * 150; };

    panel("time_area", 14, 108);
    text("time_title", 32, 24, 200, 26, "Time of day", 19, "", open);
    text("time_now", 240, 26, 384, 24, settings.day_night ? clock_text(hour) + (choice.hold ? ", stopped" : "") : "Off in the settings of this mod", 16, "muted", open);
    for (size_t i = 0; i < std::size(hours); ++i) button("hour_" + std::to_string(i), 32 + int(i) * 120, 68, 112, hours[i].second, "button", false, !settings.day_night);
    button("time", 512, 68, 112, choice.hold ? "Go on" : "Stop", "button", choice.hold.has_value(), !settings.day_night);

    panel("weather_area", 132, 150);
    text("weather_title", 32, 142, 200, 26, "Weather", 19, "", open);
    text("weather_now", 240, 144, 384, 24, weather_text(), 16, "muted", open);
    button("weather_changing", column(0), 186, 142, "Changing", "tab", settings.weather && !choice.kind, !settings.weather);
    for (size_t i = 0; i < kinds; ++i) button("weather_" + std::to_string(i), column((i + 1) % 4), 186 + int((i + 1) / 4) * 42, 142, kind_names[i], "tab", settings.weather && choice.kind == Kind(i), !settings.weather);

    panel("cloud_area", 292, 78);
    text("cloud_title", 32, 302, 300, 26, "Your own clouds", 19, "", open);
    text("cloud_help", 32, 332, 440, 30, "Make and remove them with the Clouds tool in the build bar.", 15, "muted", open);
    button("clouds_off", column(3), 314, 142, "Remove all", "button", false, live_clouds.empty());

    panel("visitor_area", 380, 114);
    text("visitor_title", 32, 390, 592, 26, "Visitors", 19, "", open);
    std::string now, meaning;
    if (blocked) now = "In co-op, time and weather are only a picture, and what you choose here is seen by you alone.";
    else if (!settings.visitors) now = "Their reactions are off in the settings of this mod.";
    else {
        now = std::to_string(counted.outside) + " outside, " + std::to_string(counted.inside) + " in buildings, " + std::to_string(counted.wet) + " in rain or snow, " + std::to_string(counted.sunny) + " in sunny spots";
        meaning = "Rain makes them hurry and want company. Snow slows them down but looks nice. A sunny spot lifts their mood.";
    }
    text("visitor_now", 32, 420, 592, 24, now, 15, "", open);
    text("visitor_meaning", 32, 444, 592, 44, meaning, 15, "muted", open);

    text("no_world", 32, 220, 592, 40, "Load a world first.", 22, "", !open);
    return list;
}
void click(const std::string& id) {
    if (id == "time") return choice.hold ? let_time_run() : set_hour(hour, true);
    if (id == "clouds_off") {
        for (auto& row : live_clouds) row.cloud.end();
        return;
    }
    if (id == "weather_changing") return set_weather(std::nullopt, 0);
    const auto split = id.find('_');
    if (split == std::string::npos) return log("warn", "Unknown button " + id);
    const auto action = id.substr(0, split);
    const auto value = size_t(std::stoul(id.substr(split + 1)));
    if (action == "hour" && value < std::size(hours)) set_hour(hours[value].first, choice.hold.has_value());
    else if (action == "weather" && value < kinds) set_weather(Kind(value), 0);
    else log("warn", "Unknown button " + id);
}
void MT2FW_CALL on_render(void*, const char*, size_t) {
    try {
        Block block;
        if (world_open) {
            const std::lock_guard lock(shared_gate);
            block = shared_block;
        }
        graphics::upload(block);
        if (request("ui.app", {{"id", "main"}, {"title", "Day and Weather"}}).at("open_requested").get<bool>()) window_open = true;
        if (!window_open && !window_shown) return;  // the Framework has to hear once that the window closes
        const auto result = request("ui.native", {{"id", "main"}, {"open", window_open}, {"width", window_width}, {"height", window_height}, {"widgets", window_widgets()}});
        if (!result.value("ready", false)) return;  // the game changes its screen
        window_shown = window_open = result.value("open", window_open);
        for (const auto& id : result.value("clicked", Json::array())) click(id.get<std::string>());
    } catch (const std::exception& error) {
        window_shown = window_open = false;
        failure(std::string("Window: ") + error.what());
    }
}

// ---- Start and end

void MT2FW_CALL on_config(void*, const char*, size_t) {
    try {
        const double before = current_cycle();
        const bool keep = world_open && !choice.hold;
        const auto old = settings;
        read_settings();
        // Another length of the day does not change the hour of this moment.
        if (keep && (old.day_minutes != settings.day_minutes || old.night_share != settings.night_share)) set_hour(hour_at(before, old.night_share), false);
    } catch (const std::exception& error) {
        failure(std::string("Settings: ") + error.what());
    }
}
void close_world() {
    world_open = false;
    shared_world = false;
    lit_environment = nullptr;
    tool_held = false;
    end_clouds(true);
    share_clouds(false);
    if (!graphics::uninstall_clouds()) log("warn", "Another mod uses glClear or glUseProgram. This mod stays in front of it");
    visitor_cursor = 0;
    counted = counting = {};
}
void MT2FW_CALL on_world_leave(void*, const char*, size_t) { close_world(); }
void MT2FW_CALL on_world_ready(void*, const char*, size_t) {
    close_world();
    last_failure.clear();
    try {
        world_time = pass_started = game::world_seconds();
        load_choice();
        shown_cycle = current_cycle();
        choose_weather(true);
        weather = settings.weather ? weather_of(kind) : Weather{};
        ground = {};
        ground.settle(weather);
        blocked = !singleplayer();
        try {
            load_effects();
        } catch (const std::exception& error) {
            log("error", std::string("No clouds to make: ") + error.what());
        }
        if (buttons_ready) {
            try {
                request("tools.update", {{"id", "clouds"}, {"changes", {{"enabled", effects_ready}}}});
            } catch (const std::exception& error) {
                log("error", std::string("The button for clouds keeps its state: ") + error.what());
            }
        }
        try {
            graphics::install_clouds();
        } catch (const std::exception& error) {
            log("error", std::string("No clouds in the picture: ") + error.what());
        }
        next_check = 0;
        world_open = true;
        light_drawings = 4;
        shared_world = true;
        log("info", "World time " + clock_text(hour_at(shown_cycle, settings.night_share)) + ", " + kind_names[size_t(kind)] + ", " + std::to_string(graphics::changed.load()) + " shaders changed, " +
                        std::to_string(graphics::missed.load()) + " left alone" + (blocked ? ", co-op: visitors do not react" : ""));
    } catch (const std::exception& error) {
        close_world();
        failure(std::string("World: ") + error.what());
    }
}
void release() {
    for (auto& token : tokens)
        if (token) host->unsubscribe(host->context, std::exchange(token, 0));
    if (world_open) {
        end_clouds(false);
        tint_high_clouds(true);
        restore_sky();
        if (void* const main = game::single(game::main)) game::at<uint8_t>(main, game::main_redraw_region_light) = 1;
    }
    close_world();
    uninstall();
    graphics::upload(Block{});
    if (!graphics::uninstall()) log("warn", "Another mod uses glShaderSource. This mod stays in front of it");
}

bool finite(std::initializer_list<float> values) {
    return std::all_of(values.begin(), values.end(), [](float v) { return std::isfinite(v); });
}
}
}

extern "C" MT2FW_EXPORT int32_t MT2Environment_Get(MT2EnvironmentState* state) {
    using namespace environment;
    if (!state || state->size < 2 * sizeof(uint32_t) || !shared_world) return 0;
    const uint32_t size = state->size;
    const std::lock_guard lock(shared_gate);
    if (!shared_state.size) return 0;
    std::memcpy(state, &shared_state, std::min<size_t>(size, sizeof shared_state));
    state->size = size;
    return 1;
}
extern "C" MT2FW_EXPORT int32_t MT2Environment_SetWeather(int32_t kind, float minutes) {
    using namespace environment;
    if (kind < -1 || kind >= int32_t(kinds) || !finite({minutes})) return 0;
    return ask({Command::What::Weather, kind, minutes});
}
extern "C" MT2FW_EXPORT int32_t MT2Environment_SetHour(float hour, int32_t hold) {
    using namespace environment;
    if (!finite({hour}) || hour < 0 || hour > 24) return 0;
    return ask({Command::What::Hour, 0, hour, hold ? 1.f : 0.f});
}
extern "C" MT2FW_EXPORT int32_t MT2Environment_AddCloud(int32_t kind, float x, float z, float radius, float seconds) {
    using namespace environment;
    if (kind < 0 || kind >= int32_t(kinds) || !finite({x, z, radius, seconds})) return 0;
    return ask({Command::What::Cloud, kind, x, z, radius, seconds});
}

extern "C" MT2FW_EXPORT int MT2FW_CALL MT2FW_PluginQuery(MT2FW_PluginInfo* info) {
    if (!info || info->size < sizeof *info || info->abi_version != MT2FW_ABI_VERSION) return 0;
    info->id = environment::mod_id;
    info->version = ENVIRONMENT_VERSION;
    return 1;
}
extern "C" MT2FW_EXPORT int MT2FW_CALL MT2FW_PluginLoad(const MT2FW_Host* api) {
    using namespace environment;
    if (!api || api->size < sizeof *api || api->abi_version != MT2FW_ABI_VERSION) return 0;
    host = api;
    try {
        define_settings();
        read_settings();
        game::check_build();
        graphics::install();
        environment_swap.install(game::environment_slot, game::update_environment, environment_detour);
        hooked = true;
        particles_swap.install(game::particles_slot, game::update_particles, particles_detour);
        think_swap.install(game::think_slot, game::think, think_detour);
        add_buttons();
        tokens[0] = host->subscribe(host->context, "update", on_update, nullptr);
        tokens[1] = host->subscribe(host->context, "render", on_render, nullptr);
        tokens[2] = host->subscribe(host->context, "world_ready", on_world_ready, nullptr);
        tokens[3] = host->subscribe(host->context, "world_leave", on_world_leave, nullptr);
        tokens[4] = host->subscribe(host->context, "config_changed", on_config, nullptr);
        tokens[5] = host->subscribe(host->context, "tool", on_tool, nullptr);
        for (const auto token : tokens)
            if (!token) throw std::runtime_error("Event subscription failed");
        log("info", "Day, night and weather are ready");
        return 1;
    } catch (const std::exception& error) {
        failure(std::string("Load: ") + error.what());
        release();
        host = nullptr;
        return 0;
    }
}
extern "C" MT2FW_EXPORT void MT2FW_CALL MT2FW_PluginShutdown() {
    using namespace environment;
    if (!host) return;
    release();
    host = nullptr;
}
