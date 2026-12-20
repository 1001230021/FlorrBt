#include "account_store_internal.h"

using namespace account_store_detail;

namespace account_store_detail
{
std::filesystem::path g_account_path;

std::vector<SPlayerAccount> g_accounts;

std::set<std::string> g_invitations;

std::map<std::string, std::uint64_t> g_registration_fences;

florrbt::ImmutableSnapshotCache<SPlayerAccount> g_snapshot_cache;

int g_save_batch_depth = 0;

bool g_save_batch_dirty = false;

// 启动保存线程前固定后端配置，工作线程不读取可变配置字符串；切换后端需重启。
bool g_backend_is_mysql = false;

bool g_unique_ledger_initialized = false;

bool g_unique_migration_pending = false;

std::vector<SUniquePetalOwner> g_unique_owners;

bool g_economy_operation_active = false;

std::vector<std::string> g_economy_accounts;

std::mutex g_save_mutex;

std::condition_variable g_save_condition;

std::thread g_save_worker;

std::optional<SAccountSaveSnapshot> g_pending_save;

std::uint64_t g_next_save_generation = 0;

std::uint64_t g_finished_save_generation = 0;

std::uint64_t g_persisted_save_generation = 0;

std::uint64_t g_flush_generation = 0;

std::string g_last_save_error;

bool g_save_worker_running = false;

bool g_accept_saves = false;

bool g_stop_save_worker = false;

std::string NormalizeInvitation(const std::string& code)
{
    std::string normalized = TrimAsciiWhitespace(code);
    for (char& ch : normalized) if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
    return normalized;
}

bool ValidInvitationFormat(const std::string& code)
{
    return code.size() == 6 && std::all_of(code.begin(), code.end(), [](char ch) {
        return (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9');
    });
}

bool ValidateInvitationPool(const std::vector<std::string>& codes, std::string* error)
{
    std::set<std::string> unique;
    for (const auto& code : codes)
        if (!ValidInvitationFormat(code) || !unique.insert(code).second)
        { if (error) *error = "Invalid or duplicate unused registration invitation"; return false; }
    return true;
}

bool RegistrationPending(const SPlayerAccount& account, std::string* error)
{
    const auto pending = g_registration_fences.find(account.account_id);
    if (pending == g_registration_fences.end()) return false;
    if (CAccountDataStore::IsSaveCommitted(pending->second)) { g_registration_fences.erase(pending); return false; }
    if (error) *error = "Registration is still being saved; try again shortly";
    return true;
}

void TouchInventory(SPlayerAccount& account)
{
    if (account.economy.inventory_revision == (std::numeric_limits<std::uint64_t>::max)())
        throw std::overflow_error("Inventory revision exhausted");
    ++account.economy.inventory_revision;
}

std::int64_t UtcNowSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

bool IsLowerHex(const std::string& value, size_t length)
{
    return value.size() == length && std::all_of(value.begin(), value.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

bool ValidRecoveryCredential(const SAccountRecoveryCredential& credential)
{
    return IsLowerHex(credential.device_id, 32) && credential.verifier.starts_with("$argon2id$") &&
        credential.verifier.size() <= 128 && credential.expires_at > 0 && credential.expires_at <= 9007199254740991LL;
}

bool ValidateRecoveryCredentials(const std::vector<SPlayerAccount>& accounts, std::string* error)
{
    for (const auto& account : accounts)
    {
        std::vector<std::string> devices;
        if (account.recovery_credentials.size() > CAccountDataStore::max_recovery_credentials)
        { if (error) *error = "Too many account recovery credentials"; return false; }
        for (const auto& credential : account.recovery_credentials)
        {
            if (!ValidRecoveryCredential(credential) || std::find(devices.begin(), devices.end(), credential.device_id) != devices.end())
            { if (error) *error = "Invalid or duplicate account recovery credential"; return false; }
            devices.push_back(credential.device_id);
        }
    }
    return true;
}

bool IssueRecoveryCredential(SAccountAuthResult& result, const std::string& password_hash)
{
    if (result.device_id.empty()) return true; // 内部调用可仅验证密码。
    std::array<uint8_t, 32> random;
    std::array<uint8_t, 16> salt;
    if (!PlatformRandomBytes(random.data(), random.size()) || !PlatformRandomBytes(salt.data(), salt.size()))
    { result.error = "Failed to generate recovery credential"; return false; }
    constexpr char hex[] = "0123456789abcdef";
    result.recovery_token.clear(); result.recovery_token.reserve(64);
    for (auto byte : random) { result.recovery_token += hex[byte >> 4]; result.recovery_token += hex[byte & 15]; }
    // 验证信息绑定密码哈希，重置密码或导入后旧凭据自动失效。
    const auto secret = result.recovery_token + ":" + password_hash;
    char verifier[128];
    if (argon2id_hash_encoded(2, 65536, 1, secret.data(), secret.size(), salt.data(), salt.size(), 32,
                              verifier, sizeof(verifier)) != ARGON2_OK)
    { result.recovery_token.clear(); result.error = "Failed to prepare recovery credential"; return false; }
    result.recovery_credential = {result.device_id, verifier, UtcNowSeconds() + CAccountDataStore::recovery_token_lifetime_seconds};
    return true;
}

bool ValidateUniqueOwnership(const std::vector<SPlayerAccount>& accounts, std::string* error)
{
    std::array<const SPlayerAccount*, 256> owners{};
    std::array<std::uint64_t, 256> counts{};
    auto fail = [&](const std::string& message) { if (error) *error = message; return false; };
    for (const auto& account : accounts)
    {
        if (account.name.rfind("@sandbox:", 0) == 0) continue;
        for (const auto& record : account.unique_petals)
        {
            if (!IsKnownPetalTypeId(record.petal_type) || record.petal_type == 0 || record.cost < 0 ||
                owners[record.petal_type])
                return fail("Invalid or duplicate Unique ownership for petal " + std::to_string(record.petal_type));
            owners[record.petal_type] = &account;
        }
    }
    for (const auto& account : accounts)
    {
        if (account.name.rfind("@sandbox:", 0) == 0) continue;
        for (const auto* items : { &account.inventory, &account.slots, &account.secondary_slots })
            for (const auto& item : *items)
                if (item.rarity == static_cast<uint8_t>(ERarity::Unique) && item.count > 0)
                {
                    if (owners[item.petal_type] != &account)
                        return fail("Unique item/owner mismatch for petal " + std::to_string(item.petal_type) +
                                    " in account '" + account.name + "'");
                    counts[item.petal_type] += item.count;
                }
    }
    for (size_t type = 0; type < owners.size(); ++type)
        if (owners[type] && counts[type] != 1)
            return fail("Unique petal " + std::to_string(type) + " must exist exactly once across inventory and slots");
    return true;
}

void RebuildUniqueOwners()
{
    std::vector<SUniquePetalOwner> owners;
    for (const auto& account : g_accounts)
        if (account.name.rfind("@sandbox:", 0) != 0)
            for (const auto& record : account.unique_petals)
                owners.push_back({static_cast<EPetalType>(record.petal_type), record.cost, account.name});
    std::sort(owners.begin(), owners.end(), [](const auto& a, const auto& b) { return a.type < b.type; });
    g_unique_owners = std::move(owners);
}

std::string TrimAsciiWhitespace(const std::string& text)
{
    size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;

    size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

bool NormalizeEmailAddress(const std::string& input, std::string& normalized)
{
    normalized = TrimAsciiWhitespace(input);
    if (normalized.size() < 3 || normalized.size() > 254) return false;

    const size_t at = normalized.find('@');
    if (at == std::string::npos || at == 0 || at > 64 || at + 1 >= normalized.size() ||
        normalized.find('@', at + 1) != std::string::npos)
        return false;

    const std::string local = normalized.substr(0, at);
    const std::string domain = normalized.substr(at + 1);
    if (local.front() == '.' || local.back() == '.' || local.find("..") != std::string::npos ||
        domain.front() == '.' || domain.back() == '.' || domain.find("..") != std::string::npos ||
        domain.find('.') == std::string::npos)
        return false;

    size_t label_length = 0;
    for (size_t i = 0; i < normalized.size(); ++i)
    {
        const unsigned char ch = static_cast<unsigned char>(normalized[i]);
        if (ch <= 0x20 || ch >= 0x7f) return false;
        if (i < at)
        {
            constexpr std::string_view allowed_local_specials = "!#$%&'*+-/=?^_`{|}~.";
            if (!(std::isalnum(ch) || allowed_local_specials.find(static_cast<char>(ch)) != std::string_view::npos))
                return false;
            continue;
        }
        if (i == at) continue;

        if (ch == '.')
        {
            if (label_length == 0 || label_length > 63 || normalized[i - 1] == '-') return false;
            label_length = 0;
            continue;
        }
        if (!(std::isalnum(ch) || ch == '-')) return false;
        if (label_length == 0 && ch == '-') return false;
        ++label_length;
    }
    if (label_length == 0 || label_length > 63 || normalized.back() == '-') return false;

    std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return true;
}

bool IsValidClientIp(const std::string& client_ip)
{
    if (client_ip.size() > 64) return false;
    return std::none_of(client_ip.begin(), client_ip.end(),
                        [](unsigned char ch) { return ch <= 0x20 || ch == 0x7f; });
}

const SPlayerAccount* FindAccountByEmail(const std::string& normalized_email,
                                         const std::string* excluded_account_name)
{
    for (const SPlayerAccount& account : g_accounts)
    {
        if (excluded_account_name && account.name == *excluded_account_name) continue;
        std::string existing_email;
        if (!NormalizeEmailAddress(account.email, existing_email)) continue;
        if (existing_email == normalized_email) return &account;
    }
    return nullptr;
}

std::int64_t JsonExpToInt64(const CJsonValue& value)
{
    if (value.IsString()) {
        const auto& text = value.AsString();
        std::int64_t experience = 0;
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), experience);
        return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size()
            ? std::max<std::int64_t>(0, experience) : 0;
    }
    long double number = static_cast<long double>(value.AsNumber(0.0));
    if (!std::isfinite(static_cast<double>(number)) || number <= 0.0L) return 0;
    const long double max_exp = static_cast<long double>(std::numeric_limits<std::int64_t>::max());
    if (number >= max_exp) return std::numeric_limits<std::int64_t>::max();
    return static_cast<std::int64_t>(std::llround(number));
}

std::uint64_t JsonGenerationToUint64(const CJsonValue* value)
{
    if (!value) return 0;
    if (value->IsString())
    {
        const std::string& text = value->AsString();
        std::uint64_t generation = 0;
        const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), generation);
        if (ec == std::errc{} && end == text.data() + text.size()) return generation;
        return 0;
    }
    if (!value->IsNumber()) return 0;

    const long double number = static_cast<long double>(value->AsNumber(0.0));
    if (!std::isfinite(static_cast<double>(number)) || number <= 0.0L) return 0;
    const long double max_generation = static_cast<long double>((std::numeric_limits<std::uint64_t>::max)());
    if (number >= max_generation) return (std::numeric_limits<std::uint64_t>::max)();
    return static_cast<std::uint64_t>(number);
}

std::string EscapeJsonString(const std::string& text)
{
    std::ostringstream out;
    for (char ch : text)
    {
        switch (ch)
        {
        case '"':
            out << "\\\"";
            break;
        case '\\':
            out << "\\\\";
            break;
        case '\b':
            out << "\\b";
            break;
        case '\f':
            out << "\\f";
            break;
        case '\n':
            out << "\\n";
            break;
        case '\r':
            out << "\\r";
            break;
        case '\t':
            out << "\\t";
            break;
        default:
            if (static_cast<unsigned char>(ch) < 0x20)
                out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(ch);
            else out << ch;
            break;
        }
    }
    return out.str();
}

std::string JsonToString(const CJsonValue& value)
{
    if (value.IsNull()) return "null";
    if (value.IsBool()) return value.AsBool() ? "true" : "false";
    if (value.IsNumber())
    {
        std::ostringstream out;
        out << value.AsNumber();
        return out.str();
    }
    if (value.IsString()) return "\"" + EscapeJsonString(value.AsString()) + "\"";
    if (value.IsArray())
    {
        std::string result = "[";
        bool first = true;
        for (const CJsonValue& child : value.AsArray())
        {
            if (!first) result += ",";
            result += JsonToString(child);
            first = false;
        }
        result += "]";
        return result;
    }
    if (value.IsObject())
    {
        std::string result = "{";
        bool first = true;
        for (const auto& [key, child] : value.AsObject())
        {
            if (!first) result += ",";
            result += "\"" + EscapeJsonString(key) + "\":" + JsonToString(child);
            first = false;
        }
        result += "}";
        return result;
    }
    return "{}";
}

std::vector<SInventoryItem> ParseInventory(const CJsonValue* value)
{
    std::vector<SInventoryItem> inventory;
    if (!value || !value->IsArray()) return inventory;

    for (const CJsonValue& item_value : value->AsArray())
    {
        if (!item_value.IsObject()) continue;

        SInventoryItem item;
        if (const CJsonValue* type = item_value.Find("type")) item.petal_type = static_cast<uint8_t>(type->AsInt());
        if (const CJsonValue* rarity = item_value.Find("rarity")) item.rarity = static_cast<uint8_t>(rarity->AsInt());
        if (const CJsonValue* count = item_value.Find("count"))
            item.count =
                std::min<uint32_t>(static_cast<uint32_t>((std::max)(0, count->AsInt())), max_inventory_item_count);
        if (item.petal_type != 0 && item.rarity != 0 && item.count > 0) inventory.push_back(item);
    }
    return inventory;
}

std::vector<SInventoryItem> ParseSlots(const CJsonValue* value)
{
    std::vector<SInventoryItem> slots;
    if (!value || !value->IsArray()) return slots;

    for (const CJsonValue& item_value : value->AsArray())
    {
        SInventoryItem item;
        if (item_value.IsObject())
        {
            if (const CJsonValue* type = item_value.Find("type")) item.petal_type = static_cast<uint8_t>(type->AsInt());
            if (const CJsonValue* rarity = item_value.Find("rarity"))
                item.rarity = static_cast<uint8_t>(rarity->AsInt());
            if (const CJsonValue* count = item_value.Find("count"))
                item.count =
                    std::min<uint32_t>(static_cast<uint32_t>((std::max)(0, count->AsInt())), max_inventory_item_count);
        }
        slots.push_back(item);
    }
    return slots;
}

std::vector<SAccountTalent> ParseTalents(const CJsonValue* value)
{
    std::vector<SAccountTalent> talents;
    if (!value || !value->IsArray()) return talents;

    for (const CJsonValue& talent_value : value->AsArray())
    {
        if (!talent_value.IsObject()) continue;

        SAccountTalent talent;
        if (const CJsonValue* id = talent_value.Find("id")) talent.id = static_cast<ETalentId>(id->AsInt());
        if (const CJsonValue* rarity = talent_value.Find("rarity"))
            talent.rarity = static_cast<ERarity>(rarity->AsInt());
        if (const CJsonValue* rank = talent_value.Find("rank")) talent.rank = std::max(0, rank->AsInt());

        if (talent.id == ETalentId::None) continue;
        if (!IsKnownRarity(talent.rarity)) continue;

        auto it = std::find_if(talents.begin(), talents.end(), [&talent](const SAccountTalent& existing) {
            return existing.id == talent.id && existing.rarity == talent.rarity && existing.rank == talent.rank;
        });
        if (it == talents.end()) talents.push_back(talent);
    }
    return talents;
}

std::vector<SInventoryItem> DefaultSlots()
{
    std::vector<SInventoryItem> slots(5);
    for (size_t i = 0; i < 4; ++i)
        slots[i] = { static_cast<uint8_t>(EPetalType::Basic), static_cast<uint8_t>(ERarity::Common), 1 };
    slots[4] = { static_cast<uint8_t>(EPetalType::Rose), static_cast<uint8_t>(ERarity::Common), 1 };
    return slots;
}

int CalculateTalentPointsForLevel(int level)
{
    if (level <= 1) return 0;

    int gain = 1;
    if (level % 5 == 0) gain += 5;
    if (level % 10 == 0) gain += 10;
    return gain;
}

int TotalTalentPointsForLevel(int level)
{
    int total = 0;
    for (int current_level = 2; current_level <= std::max(1, level); ++current_level)
        total += CalculateTalentPointsForLevel(current_level);
    return total;
}

uint8_t CalculateCraftResultRarity(uint8_t rarity)
{
    if (rarity == static_cast<uint8_t>(ERarity::Super)) return static_cast<uint8_t>(ERarity::Eternal);
    if (rarity == static_cast<uint8_t>(ERarity::Eternal)) return static_cast<uint8_t>(ERarity::Primordial);
    if (rarity >= static_cast<uint8_t>(ERarity::Common) && rarity < static_cast<uint8_t>(ERarity::Super))
        return static_cast<uint8_t>(rarity + 1);
    return 0;
}

float CalculateCraftSuccessChance(uint8_t rarity)
{
    if (rarity == static_cast<uint8_t>(ERarity::Super)) return 0.0033f;
    if (rarity == static_cast<uint8_t>(ERarity::Eternal)) return 0.001f;
    if (rarity >= static_cast<uint8_t>(ERarity::Common) && rarity < static_cast<uint8_t>(ERarity::Super))
    {
        int level = GetLevel(static_cast<ERarity>(rarity));
        return 0.64f / std::pow(2.f, static_cast<float>(level - 1));
    }
    return 0.f;
}

void AddInventoryStack(std::vector<SInventoryItem>& inventory, uint8_t petal_type, uint8_t rarity, uint32_t count)
{
    if (petal_type == 0 || rarity == 0 || count == 0) return;

    auto it = std::find_if(inventory.begin(), inventory.end(), [petal_type, rarity](const SInventoryItem& item) {
        return item.petal_type == petal_type && item.rarity == rarity;
    });
    if (it == inventory.end())
    {
        inventory.push_back({ petal_type, rarity, std::min(count, max_inventory_item_count) });
        return;
    }

    uint64_t total = static_cast<uint64_t>(it->count) + count;
    it->count = static_cast<uint32_t>(std::min<uint64_t>(total, max_inventory_item_count));
}

bool AddInventoryStackExact(std::vector<SInventoryItem>& inventory, uint8_t petal_type, uint8_t rarity,
                            uint32_t count)
{
    if (count == 0) return true;
    if (petal_type == 0 || rarity == 0 || count > max_inventory_item_count) return false;

    auto it = std::find_if(inventory.begin(), inventory.end(), [petal_type, rarity](const SInventoryItem& item) {
        return item.petal_type == petal_type && item.rarity == rarity;
    });
    if (it == inventory.end())
    {
        inventory.push_back({ petal_type, rarity, count });
        return true;
    }
    if (it->count > max_inventory_item_count - count) return false;

    it->count += count;
    return true;
}

bool TakeStoredPetals(SPlayerAccount& account, uint8_t petal_type, uint8_t rarity, uint32_t count,
                      SAccountPetalMutation& mutation)
{
    if (count == 0) return true;

    auto inventory_it = std::find_if(
        account.inventory.begin(), account.inventory.end(), [petal_type, rarity](const SInventoryItem& item) {
            return item.petal_type == petal_type && item.rarity == rarity && item.count > 0;
        });
    if (inventory_it != account.inventory.end())
    {
        const uint32_t taken = std::min(inventory_it->count, count);
        inventory_it->count -= taken;
        count -= taken;
        if (inventory_it->count == 0) account.inventory.erase(inventory_it);
    }

    for (size_t index = 0; count > 0 && index < account.slots.size(); ++index)
    {
        SInventoryItem& slot = account.slots[index];
        if (slot.petal_type != petal_type || slot.rarity != rarity || slot.count == 0) continue;

        slot = {};
        --count;
        mutation.cleared_primary_slots.push_back(static_cast<uint8_t>(index));
    }

    for (SInventoryItem& slot : account.secondary_slots)
    {
        if (count == 0) break;
        if (slot.petal_type != petal_type || slot.rarity != rarity || slot.count == 0) continue;

        slot = {};
        --count;
        mutation.secondary_slots_changed = true;
    }
    return count == 0;
}

SAccountPetalMutation& FindOrAddMutation(SUniquePetalExchangeResult& result, const std::string& account_name)
{
    auto found = std::find_if(result.account_mutations.begin(), result.account_mutations.end(),
                              [&account_name](const SAccountPetalMutation& mutation) {
                                  return mutation.account_name == account_name;
                              });
    if (found != result.account_mutations.end()) return *found;

    result.account_mutations.push_back({ account_name });
    return result.account_mutations.back();
}

void WriteItemsJson(std::ofstream& file, const std::vector<SInventoryItem>& items)
{
    file << "[";
    for (size_t j = 0; j < items.size(); ++j)
    {
        const SInventoryItem& item = items[j];
        if (j != 0) file << ", ";
        file << "{\"type\": " << static_cast<int>(item.petal_type) << ", \"rarity\": " << static_cast<int>(item.rarity)
             << ", \"count\": " << item.count << "}";
    }
    file << "]";
}

void WriteTalentsJson(std::ofstream& file, const std::vector<SAccountTalent>& talents)
{
    file << "[";
    bool first = true;
    for (const SAccountTalent& talent : talents)
    {
        if (talent.id == ETalentId::None || static_cast<int>(talent.rarity) <= static_cast<int>(ERarity::Null))
            continue;
        if (!first) file << ", ";
        file << "{\"id\": " << static_cast<int>(talent.id) << ", \"rarity\": " << static_cast<int>(talent.rarity)
             << ", \"rank\": " << std::max(0, talent.rank) << "}";
        first = false;
    }
    file << "]";
}

void NormalizeInventory(std::vector<SInventoryItem>& inventory)
{
    std::vector<SInventoryItem> normalized;
    for (const SInventoryItem& item : inventory)
    {
        if (item.petal_type == 0 || item.rarity == 0 || item.count == 0) continue;

        auto it = std::find_if(normalized.begin(), normalized.end(), [&item](const SInventoryItem& existing) {
            return existing.petal_type == item.petal_type && existing.rarity == item.rarity;
        });
        if (it == normalized.end())
        {
            normalized.push_back(item);
            continue;
        }

        uint64_t total = static_cast<uint64_t>(it->count) + item.count;
        it->count = static_cast<uint32_t>(std::min<uint64_t>(total, max_inventory_item_count));
    }
    inventory = std::move(normalized);
}

bool BackupCorruptAccountData(const std::filesystem::path& path, const std::string& reason, std::string* warning)
{
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);

    std::filesystem::path backup = path.string() + ".corrupt";
    for (int i = 1; i < 1000 && std::filesystem::exists(backup, ec); ++i)
    {
        ec.clear();
        backup = path.string() + ".corrupt." + std::to_string(i);
    }

    ec.clear();
    std::filesystem::rename(path, backup, ec);
    if (ec)
    {
        if (warning) *warning = "Failed to move corrupted account data " + path.string() + ": " + ec.message();
        return false;
    }

    if (warning)
        *warning = "Account data parse failed (" + reason + "); moved corrupted file to " + backup.string() + ".";
    return true;
}

} // namespace account_store_detail

CAccountDataStore::CSaveBatch::CSaveBatch() { ++g_save_batch_depth; }

CAccountDataStore::CSaveBatch::~CSaveBatch()
{
    if (g_save_batch_depth <= 0) return;
    --g_save_batch_depth;
    if (g_save_batch_depth != 0 || !g_save_batch_dirty) return;
    g_save_batch_dirty = false;
    if (!CAccountDataStore::Save()) g_save_batch_dirty = true;
}
