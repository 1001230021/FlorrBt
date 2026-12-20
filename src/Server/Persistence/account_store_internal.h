#pragma once
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif

#include "account_store.h"
#include "mysql_account_backend.h"
#include "economy_codec.h"
#include "account_identity_codec.h"
#include "character_state_codec.h"
#include "../../Engine/json_value.h"
#include "../../Shared/game_config.h"
#include "../../Shared/immutable_snapshot.h"
#include "../../Shared/petal_type.h"
#include "../../Shared/rarity.h"
#include "../../Shared/tools.h"
#include <algorithm>
#include <array>
#include <argon2.h>
#include <charconv>
#include <climits>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace account_store_detail
{
struct SAccountSaveSnapshot
{
    std::filesystem::path path;
    SAccountSnapshot accounts;
    std::vector<std::string> invitations;
    std::uint64_t generation = 0;
    bool unique_ledger_initialized = false;
};
inline constexpr auto save_coalesce_delay = std::chrono::milliseconds(50);
inline constexpr auto save_max_coalesce_delay = std::chrono::milliseconds(250);
inline constexpr auto shutdown_retry_delay = std::chrono::milliseconds(25);
inline constexpr int shutdown_flush_attempts = 3;
extern std::filesystem::path g_account_path;
extern std::vector<SPlayerAccount> g_accounts;
extern std::set<std::string> g_invitations;
extern std::map<std::string, std::uint64_t> g_registration_fences;
extern florrbt::ImmutableSnapshotCache<SPlayerAccount> g_snapshot_cache;
extern int g_save_batch_depth;
extern bool g_save_batch_dirty;
extern bool g_backend_is_mysql;
extern bool g_unique_ledger_initialized;
extern bool g_unique_migration_pending;
extern std::vector<SUniquePetalOwner> g_unique_owners;
extern bool g_economy_operation_active;
extern std::vector<std::string> g_economy_accounts;
extern std::mutex g_save_mutex;
extern std::condition_variable g_save_condition;
extern std::thread g_save_worker;
extern std::optional<SAccountSaveSnapshot> g_pending_save;
extern std::uint64_t g_next_save_generation;
extern std::uint64_t g_finished_save_generation;
extern std::uint64_t g_persisted_save_generation;
extern std::uint64_t g_flush_generation;
extern std::string g_last_save_error;
extern bool g_save_worker_running;
extern bool g_accept_saves;
extern bool g_stop_save_worker;
std::string NormalizeInvitation(const std::string& code);
bool ValidInvitationFormat(const std::string& code);
bool ValidateInvitationPool(const std::vector<std::string>& codes, std::string* error);
bool RegistrationPending(const SPlayerAccount& account, std::string* error);
void TouchInventory(SPlayerAccount& account);
std::int64_t UtcNowSeconds();
bool IsLowerHex(const std::string& value, size_t length);
bool ValidRecoveryCredential(const SAccountRecoveryCredential& credential);
bool ValidateRecoveryCredentials(const std::vector<SPlayerAccount>& accounts, std::string* error);
bool IssueRecoveryCredential(SAccountAuthResult& result, const std::string& password_hash);
bool ValidateUniqueOwnership(const std::vector<SPlayerAccount>& accounts, std::string* error);
void RebuildUniqueOwners();
std::string TrimAsciiWhitespace(const std::string& text);
bool NormalizeEmailAddress(const std::string& input, std::string& normalized);
bool IsValidClientIp(const std::string& client_ip);
const SPlayerAccount* FindAccountByEmail(const std::string& normalized_email,
                                         const std::string* excluded_account_name = nullptr);
std::int64_t JsonExpToInt64(const CJsonValue& value);
std::uint64_t JsonGenerationToUint64(const CJsonValue* value);
std::string EscapeJsonString(const std::string& text);
std::string JsonToString(const CJsonValue& value);
std::vector<SInventoryItem> ParseInventory(const CJsonValue* value);
std::vector<SInventoryItem> ParseSlots(const CJsonValue* value);
std::vector<SAccountTalent> ParseTalents(const CJsonValue* value);
std::vector<SInventoryItem> DefaultSlots();
int CalculateTalentPointsForLevel(int level);
int TotalTalentPointsForLevel(int level);
uint8_t CalculateCraftResultRarity(uint8_t rarity);
float CalculateCraftSuccessChance(uint8_t rarity);
void AddInventoryStack(std::vector<SInventoryItem>& inventory, uint8_t petal_type, uint8_t rarity, uint32_t count);
bool AddInventoryStackExact(std::vector<SInventoryItem>& inventory, uint8_t petal_type, uint8_t rarity,
                            uint32_t count);
bool TakeStoredPetals(SPlayerAccount& account, uint8_t petal_type, uint8_t rarity, uint32_t count,
                      SAccountPetalMutation& mutation);
SAccountPetalMutation& FindOrAddMutation(SUniquePetalExchangeResult& result, const std::string& account_name);
void WriteItemsJson(std::ofstream& file, const std::vector<SInventoryItem>& items);
void WriteTalentsJson(std::ofstream& file, const std::vector<SAccountTalent>& talents);
void NormalizeInventory(std::vector<SInventoryItem>& inventory);
bool BackupCorruptAccountData(const std::filesystem::path& path, const std::string& reason, std::string* warning);
void AccountSaveWorkerMain();
bool StartSaveWorker(std::uint64_t initial_generation, std::string* error);
bool QueueAccountSave(std::uint64_t* generation, std::string* error);
bool WriteAccountData(const SAccountSaveSnapshot& snapshot, std::string* error);
}
