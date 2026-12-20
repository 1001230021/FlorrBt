#pragma once
#include "../../Shared/inventory.h"
#include <cstdint>
#include <string>
#include <vector>

enum class ECharacterPlane : std::uint8_t { Material = 0, Pallid = 1 };

struct SCharacterCheckpoint
{
    std::uint32_t checkpoint_id = 0;
    int level = 1;
    std::uint8_t count = 0;
    bool operator==(const SCharacterCheckpoint&) const = default;
};

// Stable map names only: process-local world IDs and entity handles never enter this record.
// An empty map/has_position=false is a legacy/new character requiring the configured initial spawn.
// alive=false must be restored through the normal respawn policy, never as a living saved position.
struct SCharacterLocation
{
    std::string map_key;
    ECharacterPlane plane = ECharacterPlane::Material;
    double x = 0, y = 0;
    bool has_position = false;
    bool alive = true;
    std::vector<SCharacterCheckpoint> checkpoints;
    double detachment = 0;
    std::uint8_t detachment_phase = 0;
    double detachment_lock_remaining = 0;
    double detachment_deferred_delta = 0;
    int detachment_lock_slot = -1;
    std::uint64_t detachment_lock_slot_epoch = 0;
    std::uint8_t detachment_lock_rarity = 0;
    bool operator==(const SCharacterLocation&) const = default;
};

struct SCharacterState
{
    std::string character_id;
    SCharacterLocation location;
    bool operator==(const SCharacterState&) const = default;
};

enum class ERewardGrantOutcome : std::uint8_t
{
    Completed, Invalid, StorageBusy, ConflictingRequest, OutcomeExpired, OutOfOrder,
};

struct SRewardGrantReceipt
{
    std::uint64_t sequence = 0;
    std::vector<SInventoryItem> items;
    std::int64_t experience_delta = 0;
    int result_level = 1;
    std::int64_t result_exp = 0;
    int result_talent_points = 0;
    std::uint64_t result_revision = 0;
    // Runtime durability fence; reset when loading a published snapshot.
    std::uint64_t save_generation = 0;
    bool operator==(const SRewardGrantReceipt&) const = default;
};

struct SCharacterRewardState
{
    static constexpr std::size_t receipt_limit = 64;
    static constexpr std::size_t pending_limit = 8;
    // Server-owned account-local stream, independent of client economy request IDs.
    // Evicted sequences remain permanently spent: a retry returns OutcomeExpired.
    std::uint64_t last_sequence = 0;
    std::vector<SRewardGrantReceipt> receipts;
    bool operator==(const SCharacterRewardState&) const = default;
};

struct SRewardGrantResult
{
    ERewardGrantOutcome outcome = ERewardGrantOutcome::Invalid;
    bool accepted = false;
    bool newly_applied = false;
    SRewardGrantReceipt receipt;
};

std::int64_t RequiredCharacterExperience(int level);
int CharacterTalentPointsForLevel(int level);
