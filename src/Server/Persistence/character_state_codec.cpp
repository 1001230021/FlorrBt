#include "character_state_codec.h"
#include "account_store.h"
#include "../../Engine/json_value.h"
#include "../../Shared/game_config.h"
#include "../../Shared/petal_type.h"
#include "../../Shared/rarity.h"
#include "../../Shared/tools.h"
#include "../../Shared/utf8.h"
#include <algorithm>
#include <charconv>
#include <climits>
#include <cmath>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>

namespace
{
bool Fail(std::string* error, const char* message) { if (error) *error = message; return false; }
std::string Quote(std::string_view value)
{
    std::string out = "\"";
    for (unsigned char ch : value) {
        if (ch == '"' || ch == '\\') { out += '\\'; out += char(ch); }
        else if (ch < 32) { constexpr char hex[] = "0123456789abcdef"; out += "\\u00"; out += hex[ch >> 4]; out += hex[ch & 15]; }
        else out += char(ch);
    }
    return out + '"';
}
bool Counter(const CJsonValue* value, std::uint64_t& result)
{
    if (!value || !value->IsString()) return false;
    const auto& text = value->AsString();
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
    return !text.empty() && parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
}
bool Integer(const CJsonValue* value, std::uint64_t maximum, std::uint64_t& result)
{
    if (!value || !value->IsNumber() || !std::isfinite(value->AsNumber()) || value->AsNumber() < 0 ||
        value->AsNumber() > static_cast<double>(maximum) || std::floor(value->AsNumber()) != value->AsNumber()) return false;
    result = static_cast<std::uint64_t>(value->AsNumber()); return true;
}
bool Number(const CJsonValue* value, double& result)
{
    if (!value || !value->IsNumber() || !std::isfinite(value->AsNumber())) return false;
    result = value->AsNumber(); return true;
}
bool HexId(const std::string& value)
{
    return value.size() == 32 && std::all_of(value.begin(), value.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}
}

std::int64_t RequiredCharacterExperience(int level)
{
    const long double base = std::max(1.0L, static_cast<long double>(game_config::player_level_exp_base));
    const long double growth = std::max(1.0L, static_cast<long double>(game_config::player_level_exp_growth));
    const long double legacy = std::max(1.0L, static_cast<long double>(game_config::player_level_exp_legacy_growth));
    const long double cost = base * std::pow(legacy, 49.0L) / std::pow(growth, 49.0L);
    const long double required = cost * std::pow(growth, static_cast<long double>(std::max(1, level) - 1)) * (7.0L / 8.0L) - 24.0L;
    if (!std::isfinite(static_cast<double>(required)) || required >= static_cast<long double>(INT64_MAX)) return INT64_MAX;
    return std::max<std::int64_t>(1, static_cast<std::int64_t>(std::llround(required)));
}

int CharacterTalentPointsForLevel(int level)
{
    if (level <= 1) return 0;
    std::int64_t gain = game_config::player_talent_point_base_gain;
    if (game_config::player_talent_point_minor_level_interval > 0 && level % game_config::player_talent_point_minor_level_interval == 0)
        gain += game_config::player_talent_point_minor_bonus;
    if (game_config::player_talent_point_major_level_interval > 0 && level % game_config::player_talent_point_major_level_interval == 0)
        gain += game_config::player_talent_point_major_bonus;
    return static_cast<int>(std::clamp<std::int64_t>(gain, 0, INT_MAX));
}

bool ValidateCharacterLocation(const SCharacterLocation& location, std::string* error)
{
    if (location.map_key.size() > 128 || !IsValidUtf8(location.map_key) ||
        std::any_of(location.map_key.begin(), location.map_key.end(), [](unsigned char c) { return c < 32 || c == 127; }) ||
        (location.has_position && location.map_key.empty()) || static_cast<unsigned>(location.plane) > 1 ||
        !std::isfinite(location.x) || !std::isfinite(location.y) || std::abs(location.x) > 1e9 || std::abs(location.y) > 1e9 ||
        !std::isfinite(location.detachment) || location.detachment < 0 || location.detachment > 1 ||
        !std::isfinite(location.detachment_lock_remaining) || location.detachment_lock_remaining < 0 ||
        location.detachment_lock_remaining > 1e9 ||
        !std::isfinite(location.detachment_deferred_delta) ||
        std::abs(location.detachment_deferred_delta) > 1e9 ||
        location.detachment_lock_slot < -1 || location.detachment_lock_slot > 255 ||
        location.detachment_phase > 2 || location.checkpoints.size() > 64)
        return Fail(error, "Invalid persistent character location");
    if (location.detachment_lock_slot < 0)
    {
        if (location.detachment_deferred_delta != 0.0 || location.detachment_lock_slot_epoch != 0 ||
            location.detachment_lock_rarity != 0)
            return Fail(error, "Detached Phantom Bandage lock has source metadata");
    }
    else if (!location.detachment_lock_slot_epoch ||
             !IsKnownRarity(static_cast<ERarity>(location.detachment_lock_rarity)))
        return Fail(error, "Invalid Phantom Bandage lock rarity");
    for (const auto& checkpoint : location.checkpoints)
        if (checkpoint.level < 0 || checkpoint.level > 1000000) return Fail(error, "Invalid character checkpoint");
    return true;
}

bool ReadCharacterState(const CJsonValue* value, SCharacterState& destination, std::string* error)
{
    if (!value) { destination = {}; return true; }
    SCharacterState state;
    const auto* version = value->Find("version"), *id = value->Find("id"), *location = value->Find("location");
    if (!value->IsObject() || !version || !version->IsNumber() || version->AsNumber() != 1 || !id || !id->IsString() ||
        !HexId(id->AsString()) || !location || !location->IsObject()) return Fail(error, "Invalid character state/version");
    state.character_id = id->AsString();
    auto& loc = state.location;
    const auto* map = location->Find("map_key"), *position = location->Find("has_position"), *alive = location->Find("alive"),
        *checkpoints = location->Find("checkpoints");
    std::uint64_t plane = 0, phase = 0;
    if (!map || !map->IsString() || !position || !position->IsBool() || !alive || !alive->IsBool() ||
        !checkpoints || !checkpoints->IsArray() || checkpoints->AsArray().size() > 64 ||
        !Integer(location->Find("plane"), 1, plane) || !Integer(location->Find("detachment_phase"), 2, phase) ||
        !Number(location->Find("x"), loc.x) || !Number(location->Find("y"), loc.y) ||
        !Number(location->Find("detachment"), loc.detachment) ||
        !Number(location->Find("detachment_lock_remaining"), loc.detachment_lock_remaining))
        return Fail(error, "Invalid persisted character location fields");
    loc.map_key = map->AsString(); loc.has_position = position->AsBool(); loc.alive = alive->AsBool();
    loc.plane = static_cast<ECharacterPlane>(plane); loc.detachment_phase = static_cast<std::uint8_t>(phase);
    if (const auto* deferred = location->Find("detachment_deferred_delta"))
        if (!Number(deferred, loc.detachment_deferred_delta))
            return Fail(error, "Invalid persisted detachment debt");
    if (const auto* slot = location->Find("detachment_lock_slot"))
    {
        if (!slot->IsNumber() || !std::isfinite(slot->AsNumber()) || std::floor(slot->AsNumber()) != slot->AsNumber() ||
            slot->AsNumber() < -1 || slot->AsNumber() > 255)
            return Fail(error, "Invalid persisted Phantom Bandage slot");
        loc.detachment_lock_slot = static_cast<int>(slot->AsNumber());
    }
    if (const auto* epoch = location->Find("detachment_lock_slot_epoch"))
        if (!Counter(epoch, loc.detachment_lock_slot_epoch))
            return Fail(error, "Invalid persisted Phantom Bandage slot epoch");
    if (const auto* rarity = location->Find("detachment_lock_rarity"))
    {
        std::uint64_t parsed = 0;
        if (!Integer(rarity, UINT8_MAX, parsed))
            return Fail(error, "Invalid persisted Phantom Bandage rarity");
        loc.detachment_lock_rarity = static_cast<std::uint8_t>(parsed);
    }
    for (const auto& item : checkpoints->AsArray()) {
        std::uint64_t checkpoint = 0, level = 0, count = 0;
        if (!item.IsArray() || item.AsArray().size() != 3 || !Integer(&item.AsArray()[0], UINT32_MAX, checkpoint) ||
            !Integer(&item.AsArray()[1], 1000000, level) || !Integer(&item.AsArray()[2], UINT8_MAX, count))
            return Fail(error, "Invalid persisted character checkpoint");
        loc.checkpoints.push_back({static_cast<std::uint32_t>(checkpoint), static_cast<int>(level), static_cast<std::uint8_t>(count)});
    }
    if (!ValidateCharacterLocation(loc, error)) return false;
    destination = std::move(state); return true;
}

std::string CharacterStateJson(const SCharacterState& state)
{
    const auto& loc = state.location;
    std::ostringstream out; out << std::setprecision(17) << "{\"version\":1,\"id\":" << Quote(state.character_id)
        << ",\"location\":{\"map_key\":" << Quote(loc.map_key) << ",\"plane\":" << unsigned(loc.plane)
        << ",\"x\":" << loc.x << ",\"y\":" << loc.y << ",\"has_position\":" << (loc.has_position ? "true" : "false")
        << ",\"alive\":" << (loc.alive ? "true" : "false") << ",\"detachment\":" << loc.detachment
        << ",\"detachment_phase\":" << unsigned(loc.detachment_phase)
        << ",\"detachment_lock_remaining\":" << loc.detachment_lock_remaining
        << ",\"detachment_deferred_delta\":" << loc.detachment_deferred_delta
        << ",\"detachment_lock_slot\":" << loc.detachment_lock_slot
        << ",\"detachment_lock_slot_epoch\":\"" << loc.detachment_lock_slot_epoch << "\""
        << ",\"detachment_lock_rarity\":" << unsigned(loc.detachment_lock_rarity) << ",\"checkpoints\":[";
    for (size_t i = 0; i < loc.checkpoints.size(); ++i) {
        if (i) out << ',';
        const auto& cp = loc.checkpoints[i]; out << '[' << cp.checkpoint_id << ',' << cp.level << ',' << unsigned(cp.count) << ']';
    }
    return out.str() + "]}}";
}

bool ReadCharacterRewards(const CJsonValue* value, SCharacterRewardState& destination, std::string* error)
{
    if (!value) { destination = {}; return true; }
    SCharacterRewardState state;
    const auto* version = value->Find("version"), *receipts = value->Find("receipts");
    if (!value->IsObject() || !version || !version->IsNumber() || version->AsNumber() != 1 ||
        !Counter(value->Find("last_sequence"), state.last_sequence) || !receipts || !receipts->IsArray() ||
        receipts->AsArray().size() > SCharacterRewardState::receipt_limit) return Fail(error, "Invalid character reward state");
    for (const auto& entry : receipts->AsArray()) {
        SRewardGrantReceipt receipt;
        std::uint64_t delta = 0, exp = 0, level = 0, talent = 0;
        const auto* items = entry.Find("items");
        if (!entry.IsObject() || !Counter(entry.Find("sequence"), receipt.sequence) || !receipt.sequence ||
            receipt.sequence > state.last_sequence || (!state.receipts.empty() && receipt.sequence != state.receipts.back().sequence + 1) ||
            !Counter(entry.Find("experience_delta"), delta) || delta > INT64_MAX ||
            !Counter(entry.Find("result_exp"), exp) || exp > INT64_MAX ||
            !Integer(entry.Find("result_level"), INT_MAX, level) || level < 1 ||
            !Integer(entry.Find("result_talent_points"), INT_MAX, talent) ||
            !Counter(entry.Find("result_revision"), receipt.result_revision) ||
            !items || !items->IsArray() || items->AsArray().size() > 32) return Fail(error, "Invalid reward receipt");
        receipt.experience_delta = static_cast<std::int64_t>(delta); receipt.result_exp = static_cast<std::int64_t>(exp);
        receipt.result_level = static_cast<int>(level); receipt.result_talent_points = static_cast<int>(talent);
        for (const auto& item : items->AsArray()) {
            std::uint64_t type = 0, rarity = 0, count = 0;
            if (!item.IsArray() || item.AsArray().size() != 3 || !Integer(&item.AsArray()[0], 255, type) ||
                !Integer(&item.AsArray()[1], 255, rarity) || !Integer(&item.AsArray()[2], max_inventory_item_count, count) ||
                !count || !IsKnownPetalTypeId(static_cast<int>(type)) || !IsKnownRarity(static_cast<ERarity>(rarity)) ||
                rarity == static_cast<unsigned>(ERarity::Unique)) return Fail(error, "Invalid reward item");
            receipt.items.push_back({static_cast<std::uint8_t>(type), static_cast<std::uint8_t>(rarity), static_cast<std::uint32_t>(count)});
        }
        state.receipts.push_back(std::move(receipt));
    }
    if ((state.last_sequence == 0) != state.receipts.empty() ||
        (!state.receipts.empty() && state.receipts.back().sequence != state.last_sequence)) return Fail(error, "Invalid reward high-watermark");
    destination = std::move(state); return true;
}

std::string CharacterRewardsJson(const SCharacterRewardState& state)
{
    std::ostringstream out; out << "{\"version\":1,\"last_sequence\":\"" << state.last_sequence << "\",\"receipts\":[";
    for (size_t i = 0; i < state.receipts.size(); ++i) {
        if (i) out << ',';
        const auto& receipt = state.receipts[i];
        out << "{\"sequence\":\"" << receipt.sequence << "\",\"experience_delta\":\"" << receipt.experience_delta
            << "\",\"result_exp\":\"" << receipt.result_exp << "\",\"result_level\":" << receipt.result_level
            << ",\"result_talent_points\":" << receipt.result_talent_points << ",\"result_revision\":\""
            << receipt.result_revision << "\",\"items\":[";
        for (size_t j = 0; j < receipt.items.size(); ++j) {
            if (j) out << ','; const auto& item = receipt.items[j];
            out << '[' << unsigned(item.petal_type) << ',' << unsigned(item.rarity) << ',' << item.count << ']';
        }
        out << "]}";
    }
    return out.str() + "]}";
}

bool ValidateAccountCharacters(std::vector<SPlayerAccount>& accounts, bool& migrated, std::string* error)
{
    std::set<std::string> ids, account_ids;
    for (const auto& account : accounts) if (!account.account_id.empty()) account_ids.insert(account.account_id);
    for (auto& account : accounts) {
        if (account.name.starts_with("@sandbox:")) {
            if (!account.character.character_id.empty() || account.server_rewards.last_sequence || !account.server_rewards.receipts.empty())
                return Fail(error, "Temporary inventories cannot own persistent characters or rewards");
            continue;
        }
        auto& id = account.character.character_id;
        if (id.empty()) {
            do { if (!GenerateOpaqueId(id)) return Fail(error, "Cannot allocate character identity"); }
            while (account_ids.contains(id) || ids.contains(id));
            migrated = true;
        }
        if (!HexId(id) || account_ids.contains(id) || !ids.insert(id).second)
            return Fail(error, "Invalid or duplicate character identity");
        if (!ValidateCharacterLocation(account.character.location, error)) return false;
        const auto parsed = CJsonValue::Parse(CharacterRewardsJson(account.server_rewards), error);
        SCharacterRewardState rewards;
        if (!parsed || !ReadCharacterRewards(&*parsed, rewards, error)) return false;
        for (const auto& receipt : rewards.receipts)
            if (receipt.result_revision > account.economy.inventory_revision) return Fail(error, "Reward revision exceeds inventory revision");
    }
    return true;
}
