#include "hot_reload_snapshot_internal.h"

namespace hot_reload_snapshot_detail
{
// 本地快照也可能被截断或修改，限制数组长度以防损坏数据触发无界分配。
bool ReadKnownRarity(const CSnapshotReader& reader, std::string_view key, ERarity& rarity,
                     std::string_view context, std::string& error, bool allow_null)
{
    const int value = reader.Int(key, std::numeric_limits<int>::min());
    const ERarity candidate = static_cast<ERarity>(value);
    if ((allow_null && candidate == ERarity::Null) || IsKnownRarity(candidate))
    {
        rarity = candidate;
        return true;
    }
    error = std::string(context) + " has invalid rarity " + std::to_string(value);
    return false;
}

bool ReadEntityRarity(const CSnapshotReader& reader, std::string_view key, ERarity& rarity,
                      bool& expensive, std::string_view context, std::string& error)
{
    if (!ReadKnownRarity(reader, key, rarity, context, error)) return false;

    const json_t* current = reader.Node("expensive");
    const json_t* legacy = reader.Node("exotic");
    if ((current && !json_is_boolean(current)) || (legacy && !json_is_boolean(legacy)))
    {
        error = std::string(context) + " has a non-boolean expensive marker";
        return false;
    }
    if (current && legacy && json_is_true(current) != json_is_true(legacy))
    {
        error = std::string(context) + " has conflicting expensive and legacy exotic markers";
        return false;
    }

    // Old snapshots used either the legacy field or the unchanged numeric rarity value 12.
    expensive = current ? json_is_true(current) : legacy ? json_is_true(legacy) : rarity == ERarity::Expensive;
    return true;
}

bool ValidateDeferredDetachment(const CSnapshotReader& reader, std::string& error)
{
    const json_t* deferred_value = reader.Node("detachment_deferred_delta");
    const double deferred = deferred_value && json_is_number(deferred_value)
        ? json_number_value(deferred_value) : 0.0;
    const int slot = reader.Int("detachment_lock_slot", -1);
    const std::uint32_t rarity = reader.UInt32("detachment_lock_rarity", 0);
    if ((deferred_value && (!json_is_number(deferred_value) || !std::isfinite(deferred))) ||
        std::abs(deferred) > 1.0e9 || slot < -1 || slot > 255 ||
        (reader.Has("detachment_lock_slot") && !json_is_integer(reader.Node("detachment_lock_slot"))) ||
        (reader.Has("detachment_lock_rarity") && !json_is_integer(reader.Node("detachment_lock_rarity"))) ||
        (reader.Has("detachment_lock_slot_epoch") && !json_is_string(reader.Node("detachment_lock_slot_epoch"))))
    {
        error = "Invalid deferred detachment lock fields";
        return false;
    }
    if (slot < 0)
    {
        if (deferred != 0.0 || reader.UInt64("detachment_lock_slot_epoch") != 0 || rarity != 0)
        {
            error = "Detached lock contains Phantom Bandage source metadata";
            return false;
        }
    }
    else if (!reader.UInt64("detachment_lock_slot_epoch") || rarity > UINT8_MAX ||
             !IsKnownRarity(static_cast<ERarity>(rarity)))
    {
        error = "Deferred detachment lock has invalid rarity";
        return false;
    }
    return true;
}

bool ReadKnownMobType(const CSnapshotReader& reader, std::string_view key, EMobType& type,
                      std::string_view context, std::string& error)
{
    const int value = reader.Int(key, std::numeric_limits<int>::min());
    if (IsKnownMobTypeId(value))
    {
        type = static_cast<EMobType>(value);
        return true;
    }
    error = std::string(context) + " has invalid mob type " + std::to_string(value);
    return false;
}

bool ReadKnownPetalType(const CSnapshotReader& reader, std::string_view key, EPetalType& type,
                        std::string_view context, std::string& error, bool allow_none)
{
    const int value = reader.Int(key, std::numeric_limits<int>::min());
    if ((allow_none && value == static_cast<int>(EPetalType::None)) || IsKnownPetalTypeId(value))
    {
        type = static_cast<EPetalType>(value);
        return true;
    }
    error = std::string(context) + " has invalid petal type " + std::to_string(value);
    return false;
}

bool CheckSnapshotArrayLimit(const json_t* value, std::size_t limit, std::string_view label, std::string& error)
{
    if (!json_is_array(value))
    {
        error = std::string(label) + " is not an array";
        return false;
    }
    if (json_array_size(value) > limit)
    {
        error = std::string(label) + " exceeds the restore limit of " + std::to_string(limit);
        return false;
    }
    return true;
}

void CaptureDetachmentKey(const CSnapshotWriter& writer, const SDetachmentSourceKey& key)
{
    writer.UInt64("key_id", key.id);
    CaptureHandle(writer, "owner", key.owner);
}

bool RestoreDetachmentKey(const CSnapshotReader& reader, SDetachmentSourceKey& key, CGameWorld* world,
                          std::string& error)
{
    if (!reader.Has("key_id") || !reader.Has("owner_id") || !reader.Has("owner_generation") ||
        !reader.Has("owner_world_id") || !reader.Has("owner_world_instance_generation"))
    {
        error = "Detachment field key is incomplete";
        return false;
    }
    key.id = reader.UInt64("key_id");
    key.owner = RestoreHandle(reader, "owner", world);
    if (key.id == 0 || (key.owner.IsValid() && !key.owner.HasWorldIdentity()) ||
        (!key.owner.IsValid() && (key.owner.id != -1 || key.owner.generation != 0 || key.owner.world_id != 0 ||
                                 key.owner.world_instance_generation != 0)))
    {
        error = "Detachment field key has invalid identity";
        return false;
    }
    return true;
}

CJsonOwner CaptureDetachmentField(const CDetachmentField& field, std::string& error)
{
    const SDetachmentFieldSnapshot snapshot = field.CaptureSnapshot();
    if (!snapshot.valid)
    {
        error = "Detachment field exceeds snapshot limits or contains invalid state";
        return {};
    }
    CJsonOwner object = MakeJsonObject();
    CSnapshotWriter writer(object.get());
    writer.Field("version", static_cast<int>(snapshot.version));
    writer.Field("revision", snapshot.revision == 0 ? 1 : static_cast<std::uint32_t>(snapshot.revision));
    writer.UInt64("revision_u64", snapshot.revision);
    writer.Field("accumulator_seconds", snapshot.accumulator_seconds);
    auto backgrounds = MakeJsonArray();
    for (double background : snapshot.backgrounds) json_array_append_new(backgrounds.get(), json_real(background));
    writer.Node("backgrounds", backgrounds.release());

    auto chunks = MakeJsonArray();
    for (const SDetachmentFieldChunkState& chunk : snapshot.chunks)
    {
        auto item = MakeJsonObject();
        CSnapshotWriter entry(item.get());
        entry.Field("plane", static_cast<int>(chunk.plane));
        entry.Field("x", chunk.chunk_x);
        entry.Field("y", chunk.chunk_y);
        entry.UInt64("revision", chunk.revision);
        constexpr char digits[] = "0123456789abcdef";
        std::string cells;
        cells.reserve(chunk.deviations.size() * 4);
        for (const std::int16_t deviation : chunk.deviations)
        {
            const auto encoded = static_cast<std::uint16_t>(deviation);
            for (int shift = 12; shift >= 0; shift -= 4)
                cells.push_back(digits[(encoded >> shift) & 0x0f]);
        }
        entry.Field("deviations_hex", cells);
        AppendJson(chunks.get(), item.release());
    }
    writer.Node("chunks", chunks.release());

    auto sources = MakeJsonArray();
    for (const SDetachmentFieldSourceState& source : snapshot.sources)
    {
        auto item = MakeJsonObject();
        CSnapshotWriter entry(item.get());
        CaptureDetachmentKey(entry, source.key);
        entry.Field("plane", static_cast<int>(source.source.plane));
        entry.Field("position", source.source.position);
        entry.Field("radius", source.source.radius);
        entry.Field("source_rate", source.source.source_rate);
        entry.Field("sink_rate", source.source.sink_rate);
        entry.Field("duration_seconds", source.source.duration_seconds);
        entry.Field("remaining_seconds", source.remaining_seconds);
        AppendJson(sources.get(), item.release());
    }
    writer.Node("sources", sources.release());

    auto pulses = MakeJsonArray();
    for (const SDetachmentFieldPulseState& pulse : snapshot.pending_pulses)
    {
        auto item = MakeJsonObject();
        CSnapshotWriter entry(item.get());
        CaptureDetachmentKey(entry, pulse.key);
        entry.Field("plane", static_cast<int>(pulse.plane));
        entry.Field("position", pulse.position);
        entry.Field("radius", pulse.radius);
        entry.Field("impulse", pulse.impulse);
        AppendJson(pulses.get(), item.release());
    }
    writer.Node("pending_pulses", pulses.release());

    auto history = MakeJsonArray();
    for (const SDetachmentSourceKey& key : snapshot.recent_pulse_keys)
    {
        auto item = MakeJsonObject();
        CSnapshotWriter entry(item.get());
        CaptureDetachmentKey(entry, key);
        AppendJson(history.get(), item.release());
    }
    writer.Node("recent_pulse_keys", history.release());
    return object;
}

bool RestoreDetachmentField(const CSnapshotReader& reader, CDetachmentField& field, CGameWorld* world,
                            std::string& error)
{
    const std::uint32_t field_version = reader.UInt32("version", 0);
    if (!reader.IsValid() || field_version < 1 || field_version > SDetachmentFieldSnapshot::current_version)
    {
        error = "Unsupported detachment field snapshot version";
        return false;
    }
    SDetachmentFieldSnapshot snapshot;
    snapshot.version = field_version >= 4 ? 4 : 3;
    snapshot.revision = reader.UInt64("revision_u64");
    snapshot.accumulator_seconds = reader.Double("accumulator_seconds", -1.0);
    const json_t* backgrounds = reader.Node("backgrounds");
    if (!json_is_array(backgrounds) || json_array_size(backgrounds) != 2)
    {
        error = "Detachment field backgrounds are invalid";
        return false;
    }
    for (size_t i = 0; i < 2; ++i)
    {
        const json_t* value = json_array_get(backgrounds, i);
        if (!json_is_number(value) || !std::isfinite(json_number_value(value)) ||
            json_number_value(value) < 0.0 || json_number_value(value) > 1.0)
        {
            error = "Detachment field background is not finite";
            return false;
        }
        snapshot.backgrounds[i] = json_number_value(value);
    }

    const json_t* chunks = reader.Node("chunks");
    if (!CheckSnapshotArrayLimit(chunks, CDetachmentField::maximum_snapshot_chunks,
                                 "Detachment field chunk list", error)) return false;
    snapshot.chunks.reserve(json_array_size(chunks));
    for (size_t i = 0; i < json_array_size(chunks); ++i)
    {
        CSnapshotReader entry(json_array_get(chunks, i));
        const int plane = entry.Int("plane", -1);
        const json_t* cells = entry.Node("cells");
        const json_t* cells_hex = entry.Node(field_version >= 3 ? "deviations_hex" : "cells_hex");
        if (!entry.IsValid() || plane < 0 || plane > 1 ||
            (field_version == 1 && (!json_is_array(cells) || json_array_size(cells) != 256)) ||
            (field_version >= 2 && (!json_is_string(cells_hex) ||
                json_string_length(cells_hex) != (field_version >= 3 ? 1024 : 512))))
        {
            error = "Detachment field chunk is malformed";
            return false;
        }
        SDetachmentFieldChunkState chunk;
        chunk.plane = static_cast<EWorldPlane>(plane);
        chunk.chunk_x = entry.Int("x", std::numeric_limits<int>::min());
        chunk.chunk_y = entry.Int("y", std::numeric_limits<int>::min());
        chunk.revision = entry.UInt64("revision");
        for (size_t cell = 0; cell < chunk.deviations.size(); ++cell)
        {
            int encoded = 0;
            if (field_version == 1)
            {
                const json_t* value = json_array_get(cells, cell);
                if (!json_is_integer(value) || json_integer_value(value) < 0 || json_integer_value(value) > 255)
                { error = "Detachment field chunk concentration is invalid"; return false; }
                encoded = static_cast<int>(json_integer_value(value));
            }
            else
            {
                const auto digit = [](char value) -> int {
                    if (value >= '0' && value <= '9') return value - '0';
                    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
                    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
                    return -1;
                };
                const auto* hex = json_string_value(cells_hex);
                const size_t width = field_version >= 3 ? 4 : 2;
                for (size_t character = 0; character < width; ++character)
                {
                    const int value = digit(hex[cell * width + character]);
                    if (value < 0) { error = "Detachment field chunk hex is invalid"; return false; }
                    encoded = (encoded << 4) | value;
                }
            }
            if (field_version >= 3)
                chunk.deviations[cell] = static_cast<std::int16_t>(encoded >= 32768 ? encoded - 65536 : encoded);
            else
            {
                const double background = snapshot.backgrounds[plane];
                // Legacy snapshots quantized absolute values, including empty cells.
                // Preserve their background sentinel when converting to signed deviations.
                const double deviation = encoded == std::lround(background * 255.0)
                    ? 0.0 : encoded / 255.0 - background;
                chunk.deviations[cell] = static_cast<std::int16_t>(std::lround(
                    std::clamp(deviation, -1.0, 1.0) * 32767.0));
            }
        }
        snapshot.chunks.push_back(std::move(chunk));
    }

    const json_t* sources = reader.Node("sources");
    if (!CheckSnapshotArrayLimit(sources, CDetachmentField::maximum_sources, "Detachment field source list", error))
        return false;
    snapshot.sources.reserve(json_array_size(sources));
    for (size_t i = 0; i < json_array_size(sources); ++i)
    {
        CSnapshotReader entry(json_array_get(sources, i));
        const int plane = entry.Int("plane", -1);
        if (!entry.IsValid() || plane < 0 || plane > 1)
        {
            error = "Detachment field source is malformed";
            return false;
        }
        SDetachmentFieldSourceState state;
        if (!RestoreDetachmentKey(entry, state.key, world, error)) return false;
        state.source.plane = static_cast<EWorldPlane>(plane);
        state.source.position = entry.Vector2("position", {std::numeric_limits<float>::quiet_NaN(), 0.f});
        state.source.radius = entry.Float("radius", std::numeric_limits<float>::quiet_NaN());
        state.source.source_rate = entry.Float("source_rate", std::numeric_limits<float>::quiet_NaN());
        state.source.sink_rate = entry.Float("sink_rate", std::numeric_limits<float>::quiet_NaN());
        state.source.duration_seconds = entry.Float("duration_seconds", std::numeric_limits<float>::quiet_NaN());
        state.remaining_seconds = entry.Double("remaining_seconds", -1.0);
        snapshot.sources.push_back(std::move(state));
    }

    const json_t* pulses = reader.Node("pending_pulses");
    if (!CheckSnapshotArrayLimit(pulses, CDetachmentField::maximum_pending_pulses,
                                 "Detachment field pending pulse list", error)) return false;
    snapshot.pending_pulses.reserve(json_array_size(pulses));
    for (size_t i = 0; i < json_array_size(pulses); ++i)
    {
        CSnapshotReader entry(json_array_get(pulses, i));
        const int plane = entry.Int("plane", -1);
        if (!entry.IsValid() || plane < 0 || plane > 1)
        {
            error = "Pending detachment pulse is malformed";
            return false;
        }
        SDetachmentFieldPulseState pulse;
        if (!RestoreDetachmentKey(entry, pulse.key, world, error)) return false;
        pulse.plane = static_cast<EWorldPlane>(plane);
        pulse.position = entry.Vector2("position", {std::numeric_limits<float>::quiet_NaN(), 0.f});
        pulse.radius = entry.Float("radius", std::numeric_limits<float>::quiet_NaN());
        pulse.impulse = entry.Float("impulse", std::numeric_limits<float>::quiet_NaN());
        snapshot.pending_pulses.push_back(std::move(pulse));
    }

    const json_t* history = reader.Node("recent_pulse_keys");
    if (!CheckSnapshotArrayLimit(history, CDetachmentField::maximum_pulse_history,
                                 "Detachment pulse history", error)) return false;
    snapshot.recent_pulse_keys.reserve(json_array_size(history));
    for (size_t i = 0; i < json_array_size(history); ++i)
    {
        CSnapshotReader entry(json_array_get(history, i));
        SDetachmentSourceKey key;
        if (!entry.IsValid() || !RestoreDetachmentKey(entry, key, world, error)) return false;
        snapshot.recent_pulse_keys.push_back(key);
    }
    return field.RestoreSnapshot(snapshot, error);
}

std::vector<SSnapshotSectionCodec>& SectionCodecs()
{
    static std::vector<SSnapshotSectionCodec> codecs;
    return codecs;
}

std::mutex& SectionCodecMutex()
{
    static std::mutex mutex;
    return mutex;
}

const SSnapshotSectionCodec* FindSectionCodec(std::string_view key)
{
    for (const SSnapshotSectionCodec& codec : SectionCodecs())
        if (codec.key == key) return &codec;
    return nullptr;
}

CJsonOwner FloatArray(const std::vector<float>& values)
{
    CJsonOwner array = MakeJsonArray();
    for (float value : values)
        AppendJson(array.get(), json_real(std::isfinite(value) ? value : 0.f));
    return array;
}

CJsonOwner ByteArray(const std::vector<std::uint8_t>& values)
{
    CJsonOwner array = MakeJsonArray();
    for (std::uint8_t value : values)
        AppendJson(array.get(), json_integer(value));
    return array;
}

std::vector<float> ReadFloatArray(const json_t* value)
{
    std::vector<float> result;
    if (!json_is_array(value)) return result;
    const size_t count = std::min(json_array_size(value), max_snapshot_array_entries);
    result.reserve(count);
    for (size_t i = 0; i < count; ++i)
    {
        const json_t* item = json_array_get(value, i);
        if (!json_is_number(item))
        {
            result.push_back(0.f);
            continue;
        }
        const double parsed = json_number_value(item);
        const float converted = static_cast<float>(parsed);
        result.push_back(std::isfinite(parsed) && std::isfinite(converted) ? converted : 0.f);
    }
    return result;
}

std::vector<std::uint8_t> ReadByteArray(const json_t* value)
{
    std::vector<std::uint8_t> result;
    if (!json_is_array(value)) return result;
    const size_t count = std::min(json_array_size(value), max_snapshot_array_entries);
    result.reserve(count);
    for (size_t i = 0; i < count; ++i)
    {
        const json_t* item = json_array_get(value, i);
        const json_int_t parsed = json_is_integer(item) ? json_integer_value(item) : 0;
        result.push_back(static_cast<std::uint8_t>(std::clamp<json_int_t>(parsed, 0, 255)));
    }
    return result;
}

} // namespace hot_reload_snapshot_detail
