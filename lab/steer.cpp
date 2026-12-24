// Lab plugin: steers MT2Environment.dll through its public interface, as another mod would.
// It reads lines from the file named by ENVIRONMENT_STEER and writes the state next to it.
//   weather KIND MINUTES | hour HOUR HOLD | cloud KIND X Z RADIUS SECONDS
#include "mt2environment.h"
#include <mt2fw/plugin.h>
#include <windows.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {
const MT2FW_Host* host = nullptr;
uint64_t token = 0, next = 0;
std::filesystem::path file;

template <class F> F entry(const char* name) {
    const auto module = GetModuleHandleW(L"MT2Environment.dll");
    return module ? reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(module, name))) : nullptr;
}
int run(const std::string& line) {
    std::istringstream in(line);
    std::string action;
    in >> action;
    int kind = 0, hold = 0;
    float a = 0, b = 0, c = 0, d = 0;
    if (action == "weather" && in >> kind >> a) {
        const auto f = entry<MT2Environment_SetWeatherFn>("MT2Environment_SetWeather");
        return f ? f(kind, a) : -1;
    }
    if (action == "hour" && in >> a >> hold) {
        const auto f = entry<MT2Environment_SetHourFn>("MT2Environment_SetHour");
        return f ? f(a, hold) : -1;
    }
    if (action == "cloud" && in >> kind >> a >> b >> c >> d) {
        const auto f = entry<MT2Environment_AddCloudFn>("MT2Environment_AddCloud");
        return f ? f(kind, a, b, c, d) : -1;
    }
    return -2;
}
void MT2FW_CALL on_update(void*, const char*, size_t) {
    const auto now = GetTickCount64();
    if (now < next) return;
    next = now + 200;
    std::string answers;
    if (std::ifstream in(file); in) {
        for (std::string line; std::getline(in, line);)
            if (!line.empty()) answers += line + " -> " + std::to_string(run(line)) + "\n";
        in.close();
        std::error_code error;
        std::filesystem::remove(file, error);
        if (error) answers += "remove failed: " + error.message() + "\n";
    }
    if (!answers.empty()) std::ofstream(file.string() + ".answers", std::ios::app) << answers;
    const auto get = entry<MT2Environment_GetFn>("MT2Environment_Get");
    MT2EnvironmentState s{};
    s.size = sizeof s;
    const int good = get ? get(&s) : -1;
    char text[512];
    sprintf_s(text, "got %d flags %u hour %.2f daylight %.2f cover %.2f density %.2f wind %.1f %.1f rain %.2f snow %.2f fog %.2f wet %.2f puddles %.2f top %.2f %.2f %.2f horizon %.2f %.2f %.2f\n", good, s.flags, s.hour,
              s.daylight, s.cloud_cover, s.cloud_density, s.wind_x, s.wind_z, s.rain, s.snow, s.fog, s.wetness, s.puddles, s.sky_top[0], s.sky_top[1], s.sky_top[2], s.sky_horizon[0], s.sky_horizon[1], s.sky_horizon[2]);
    std::ofstream(file.string() + ".state", std::ios::trunc) << text;
}
}

extern "C" MT2FW_EXPORT int MT2FW_CALL MT2FW_PluginQuery(MT2FW_PluginInfo* info) {
    if (!info || info->size < sizeof *info || info->abi_version != MT2FW_ABI_VERSION) return 0;
    info->id = "doodesch.environment-steer";
    info->version = "0.0.1";
    return 1;
}
extern "C" MT2FW_EXPORT int MT2FW_CALL MT2FW_PluginLoad(const MT2FW_Host* api) {
    char path[MAX_PATH]{};
    if (!api || !GetEnvironmentVariableA("ENVIRONMENT_STEER", path, MAX_PATH)) return 0;
    file = path;
    host = api;
    token = host->subscribe(host->context, "update", on_update, nullptr);
    return token != 0;
}
extern "C" MT2FW_EXPORT void MT2FW_CALL MT2FW_PluginShutdown() {
    if (host && token) host->unsubscribe(host->context, token);
    host = nullptr;
}
