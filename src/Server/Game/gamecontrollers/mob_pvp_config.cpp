#include "mob_pvp_config.h"
#include <jansson.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

namespace
{
std::string Escape(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (const char ch : text)
    {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if (ch == '"' || ch == '\\') { out += '\\'; out += ch; }
        else if (byte < 0x20)
        {
            constexpr char hex[] = "0123456789abcdef";
            out += "\\u00";
            out += hex[(byte >> 4) & 0xf];
            out += hex[byte & 0xf];
        }
        else out += ch;
    }
    return out;
}

// 读取有长度上限的字符串；超长或类型错误返回 false，避免静默丢字段。
bool ReadText(const json_t* object, const char* key, std::size_t limit, std::string& out)
{
    const json_t* value = json_object_get(object, key);
    out.clear();
    if (!value || json_is_null(value)) return true;
    if (!json_is_string(value)) return false;
    const char* text = json_string_value(value);
    if (!text || std::strlen(text) > limit) return false;
    out = text;
    return true;
}

std::string EntryError(std::size_t index, const std::string& message)
{
    return "生物 #" + std::to_string(index + 1) + "：" + message;
}
}

std::vector<EMobType> SpawnableMobTypes()
{
    std::vector<EMobType> types;
    for (int id = 1; id < kMobIdCapacity; ++id)
    {
        const EMobType type = static_cast<EMobType>(id);
        if (!IsMobTypeSpawnable(type)) continue;
        const std::string_view name = GetMobTypeName(type);
        if (name.empty() || name == "None" || name == "UnknownMob") continue;
        types.push_back(type);
    }
    return types;
}

bool FindSpawnableMobType(std::string_view name, EMobType& out)
{
    if (name.empty()) return false;
    for (const EMobType type : SpawnableMobTypes())
        if (name == GetMobTypeName(type) || MatchMobTypeAlias(name, type))
        {
            out = type;
            return true;
        }
    return false;
}

bool ParseRarityName(std::string_view name, ERarity& out)
{
    // Exotic 是生成时统一附加的标记，实际品质只能取真实品质。
    for (int value = static_cast<int>(ERarity::Common); value < static_cast<int>(ERarity::Exotic); ++value)
    {
        const auto rarity = static_cast<ERarity>(value);
        if (name == GetRarityName(rarity)) { out = rarity; return true; }
    }
    return false;
}

bool ParseMobPvpEntries(const std::string& json_text, std::vector<SMobPvpEntry>& out, std::string& error)
{
    out.clear();
    error.clear();
    if (json_text.empty()) return true;
    if (json_text.size() > kMobPvpMaxEntryJson) { error = "生成表过大"; return false; }

    json_error_t parse_error{};
    std::unique_ptr<json_t, decltype(&json_delete)> root(
        json_loadb(json_text.data(), json_text.size(), JSON_REJECT_DUPLICATES, &parse_error), json_delete);
    if (!root || !json_is_array(root.get())) { error = "生成表必须是 JSON 数组"; return false; }
    const std::size_t count = json_array_size(root.get());
    if (count > kMobPvpMaxEntries) { error = "生成表最多 " + std::to_string(kMobPvpMaxEntries) + " 项"; return false; }

    for (std::size_t index = 0; index < count; ++index)
    {
        const json_t* item = json_array_get(root.get(), index);
        if (!json_is_object(item)) { error = EntryError(index, "必须是对象"); return false; }
        SMobPvpEntry entry;
        if (!ReadText(item, "player", 64, entry.player)) { error = EntryError(index, "玩家名过长"); return false; }

        const json_t* team = json_object_get(item, "team");
        if (team && !json_is_integer(team)) { error = EntryError(index, "队伍必须是整数"); return false; }
        entry.team = team ? static_cast<int>(json_integer_value(team)) : 0;

        std::string mob_name;
        if (!ReadText(item, "mob", 32, mob_name) || !FindSpawnableMobType(mob_name, entry.mob))
        { error = EntryError(index, "未知或不可生成的生物"); return false; }

        std::string rarity_name;
        if (!ReadText(item, "rarity", 32, rarity_name) || !ParseRarityName(rarity_name, entry.rarity))
        { error = EntryError(index, "未知品质"); return false; }

        const json_t* x = json_object_get(item, "x");
        const json_t* y = json_object_get(item, "y");
        if ((x && !json_is_number(x)) || (y && !json_is_number(y)))
        { error = EntryError(index, "坐标必须是数字"); return false; }
        entry.x = static_cast<float>(x ? json_number_value(x) : 0.0);
        entry.y = static_cast<float>(y ? json_number_value(y) : 0.0);
        out.push_back(std::move(entry));
    }
    return true;
}

std::string SerializeMobPvpEntries(const std::vector<SMobPvpEntry>& entries)
{
    std::string out = "[";
    for (std::size_t index = 0; index < entries.size(); ++index)
    {
        if (index) out += ',';
        const SMobPvpEntry& entry = entries[index];
        char buffer[96];
        std::snprintf(buffer, sizeof(buffer), "{\"player\":\"%s\",\"team\":%d,\"mob\":\"%s\",\"rarity\":\"%s\",\"x\":%.2f,\"y\":%.2f}",
                      Escape(entry.player).c_str(), entry.team,
                      std::string(GetMobTypeName(entry.mob)).c_str(),
                      std::string(GetRarityName(entry.rarity)).c_str(),
                      static_cast<double>(entry.x), static_cast<double>(entry.y));
        out += buffer;
    }
    out += ']';
    return out;
}

bool ValidateMobPvpEntries(const std::vector<SMobPvpEntry>& entries, std::string& error)
{
    error.clear();
    if (entries.size() > static_cast<std::size_t>(kMobPvpMaxEntries))
    { error = "生成表最多 " + std::to_string(kMobPvpMaxEntries) + " 项"; return false; }
    for (std::size_t index = 0; index < entries.size(); ++index)
    {
        const SMobPvpEntry& entry = entries[index];
        if (entry.team < 0 || entry.team > kMobPvpMaxTeam)
        { error = EntryError(index, "队伍必须在 0–" + std::to_string(kMobPvpMaxTeam) + " 之间"); return false; }
        if (!IsMobTypeSpawnable(entry.mob))
        { error = EntryError(index, "该生物不可生成"); return false; }
        if (!IsKnownRarity(entry.rarity) || entry.rarity == ERarity::Exotic || entry.rarity == ERarity::Null)
        { error = EntryError(index, "品质必须是真实品质"); return false; }
        if (!std::isfinite(entry.x) || !std::isfinite(entry.y) || entry.x < 0.f || entry.y < 0.f ||
            entry.x > 1.0e6f || entry.y > 1.0e6f)
        { error = EntryError(index, "坐标超出允许范围"); return false; }
    }
    return true;
}
