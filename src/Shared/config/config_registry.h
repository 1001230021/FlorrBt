#pragma once

#include "server_config.h"
#include "world_config.h"

struct config_entry
{
    std::function<void(const std::string&)> setter;
    std::function<std::string()> getter;
    bool startup_only = false;
};

namespace game_config
{

template <typename T> inline void SetConfigValue(T& variable, const std::string& value)
{
    std::stringstream stream(value);
    if constexpr (std::is_same_v<T, uint8_t>)
    {
        int parsed = 0;
        stream >> parsed;
        std::string trailing;
        if (!stream.fail() && !(stream >> trailing) && parsed >= 0 && parsed <= 255)
            variable = static_cast<uint8_t>(parsed);
    } else if constexpr (std::is_same_v<T, bool>)
    {
        std::string normalized = value;
        std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (normalized == "1" || normalized == "true" || normalized == "yes" || normalized == "on")
            variable = true;
        else if (normalized == "0" || normalized == "false" || normalized == "no" || normalized == "off")
            variable = false;
    } else if constexpr (std::is_same_v<T, std::string>)
    {
        variable = value;
    } else if constexpr (std::is_floating_point_v<T>)
    {
        T parsed{};
        stream >> parsed;
        std::string trailing;
        if (!stream.fail() && !(stream >> trailing) && std::isfinite(parsed)) variable = parsed;
    } else if constexpr (std::is_integral_v<T>)
    {
        using wide_type = std::conditional_t<std::is_signed_v<T>, long long, unsigned long long>;
        wide_type parsed{};
        stream >> parsed;
        std::string trailing;
        if (stream.fail() || (stream >> trailing)) return;
        if constexpr (std::is_signed_v<T>)
        {
            if (parsed < static_cast<wide_type>(std::numeric_limits<T>::min()) ||
                parsed > static_cast<wide_type>(std::numeric_limits<T>::max()))
                return;
        } else if (parsed > static_cast<wide_type>(std::numeric_limits<T>::max()))
        {
            return;
        }
        variable = static_cast<T>(parsed);
    } else
    {
        T parsed{};
        stream >> parsed;
        if (!stream.fail()) variable = parsed;
    }
}

template <typename T> inline std::string GetConfigValue(const T& variable)
{
    if constexpr (std::is_same_v<T, uint8_t>) return std::to_string(static_cast<int>(variable));
    else if constexpr (std::is_same_v<T, std::string>) return variable;
    else return std::to_string(variable);
}

template <typename T> inline config_entry MakeConfigEntry(T& variable, bool startup_only = false)
{
    return { [&variable](const std::string& value) {
                const T old_value = variable;
                SetConfigValue(variable, value);
                if (variable != old_value) AdvanceConfigRevision();
            },
             [&variable]() -> std::string { return GetConfigValue(variable); }, startup_only };
}

inline config_entry MakeEmailPolicyConfigEntry()
{
    return { [](const std::string& value) {
                std::string normalized = value;
                std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                               [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });

                int parsed = email_enabled;
                if (normalized == "disabled" || normalized == "false" || normalized == "no" ||
                    normalized == "off")
                    parsed = static_cast<int>(EEmailPolicy::Disabled);
                else if (normalized == "optional")
                    parsed = static_cast<int>(EEmailPolicy::Optional);
                else if (normalized == "required" || normalized == "true" || normalized == "yes" ||
                         normalized == "on")
                    parsed = static_cast<int>(EEmailPolicy::Required);
                else
                {
                    std::stringstream stream(value);
                    stream >> parsed;
                    if (stream.fail()) return;
                }

                parsed = std::clamp(parsed, static_cast<int>(EEmailPolicy::Disabled),
                                    static_cast<int>(EEmailPolicy::Required));
                if (email_enabled == parsed) return;
                email_enabled = parsed;
                AdvanceConfigRevision();
            },
             []() -> std::string { return std::to_string(email_enabled); } };
}

inline config_entry MakeSecretConfigEntry(std::string& variable)
{
    return { [&variable](const std::string& value) {
                if (variable == value) return;
                variable = value;
                AdvanceConfigRevision();
            },
             []() -> std::string { return "<redacted>"; } };
}

inline bool IsSensitiveConfig(const std::string& name)
{
    return name == "email_password" || name == "rcon_password" || name == "report_deepseek_api_key" ||
           name == "mysql_password";
}

std::unordered_map<std::string, config_entry>& GetConfigEntries();
bool SetConfig(const std::string& name, const std::string& value);
std::string GetConfig(const std::string& name);
std::vector<std::string> ConfigNames();
}
