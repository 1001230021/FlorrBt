#include "../game_config.h"

namespace game_config
{

#define REGISTER_CONFIG(name, variable) { name, game_config::MakeConfigEntry(variable) }
#define REGISTER_STARTUP_CONFIG(name, variable) { name, game_config::MakeConfigEntry(variable, true) }
#define REGISTER_SECRET_CONFIG(name, variable) { name, game_config::MakeSecretConfigEntry(variable) }

std::unordered_map<std::string, config_entry>& GetConfigEntries()
{
    static std::unordered_map<std::string, config_entry> entries = {
#include "gameplay_entries.inc"
#include "entities_entries.inc"
#include "world_entries.inc"
#include "runtime_entries.inc"
    };
    return entries;
}

bool SetConfig(const std::string& name, const std::string& value)
{
    auto& entries = GetConfigEntries();
    auto it = entries.find(name);
    if (it == entries.end()) return false;
    if (it->second.startup_only && startup_config_locked) return false;

    if (name == "detachment_field_cell_size")
    {
        std::stringstream stream(value);
        int parsed = 0;
        if (!(stream >> parsed) || parsed < 32 || parsed > 256) return false;
        std::string trailing;
        if (stream >> trailing) return false;
    }

    if (name == "weather_diurnal_day_duration" || name == "weather_diurnal_transition_duration")
    {
        std::stringstream stream(value);
        double parsed = 0.0;
        if (!(stream >> parsed) || !std::isfinite(parsed)) return false;
        std::string trailing;
        if (stream >> trailing) return false;
        const bool allows_zero = name == "weather_diurnal_transition_duration";
        if (allows_zero ? parsed < 0.0
                        : name == "weather_diurnal_day_duration" ? parsed < 0.001 : parsed <= 0.0)
            return false;
    }

    it->second.setter(value);
    return true;
}

std::string GetConfig(const std::string& name)
{
    auto& entries = GetConfigEntries();
    auto it = entries.find(name);
    if (it != entries.end()) return it->second.getter();
    return "Unknown config";
}

std::vector<std::string> ConfigNames()
{
    std::vector<std::string> names;
    auto& entries = GetConfigEntries();
    names.reserve(entries.size());
    for (const auto& [name, entry] : entries)
    {
        (void)entry;
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}
}
