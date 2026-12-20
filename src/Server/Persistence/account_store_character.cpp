#include "account_store_internal.h"

using namespace account_store_detail;

std::vector<SInventoryItem> CAccountDataStore::GetInventory(const std::string& name)
{
    const SPlayerAccount* account = FindAccountConst(name);
    return account ? account->inventory : std::vector<SInventoryItem>{};
}

std::vector<SInventoryItem> CAccountDataStore::GetSlots(const std::string& name)
{
    const SPlayerAccount* account = FindAccountConst(name);
    return account ? account->slots : std::vector<SInventoryItem>{};
}

std::vector<SInventoryItem> CAccountDataStore::GetSecondarySlots(const std::string& name)
{
    const SPlayerAccount* account = FindAccountConst(name);
    return account ? account->secondary_slots : std::vector<SInventoryItem>{};
}

bool CAccountDataStore::GetProgress(const std::string& name, int& level, std::int64_t& exp)
{
    const SPlayerAccount* account = FindAccountConst(name);
    if (!account) return false;

    level = std::max(1, account->level);
    exp = std::max<std::int64_t>(0, account->exp);
    return true;
}

bool CAccountDataStore::GetCharacterId(const std::string& name, std::string& character_id)
{
    if (name.starts_with("@sandbox:")) return false;
    const auto* account = FindAccountConst(name);
    if (!account || account->character.character_id.empty()) return false;
    character_id = account->character.character_id; return true;
}

bool CAccountDataStore::LoadCharacterLocation(const std::string& name, SCharacterLocation& location)
{
    if (name.starts_with("@sandbox:")) return false;
    const auto* account = FindAccountConst(name);
    if (!account || account->character.character_id.empty()) return false;
    location = account->character.location; return true;
}

bool CAccountDataStore::SaveCharacterLocation(const std::string& name, const SCharacterLocation& location, std::string* error)
{
    if (error) error->clear();
    if (g_economy_operation_active || name.starts_with("@sandbox:")) {
        if (error) *error = "Persistent character scope is unavailable"; return false;
    }
    if (!ValidateCharacterLocation(location, error)) return false;
    SCharacterLocation next = location;
    auto* account = FindAccount(name);
    if (!account || account->character.character_id.empty()) { if (error) *error = "Character does not exist"; return false; }
    // Queue directly: Save() inside a batch only marks dirty and cannot prove acceptance.
    auto before = std::move(account->character.location);
    account->character.location = std::move(next);
    if (QueueAccountSave(nullptr, error)) return true;
    account->character.location = std::move(before);
    g_snapshot_cache.MarkDirty(name); return false;
}

bool CAccountDataStore::GetNextRewardSequence(const std::string& name, std::uint64_t& sequence)
{
    if (name.starts_with("@sandbox:")) return false;
    const auto* account = FindAccountConst(name);
    if (!account || account->character.character_id.empty() || account->server_rewards.last_sequence == UINT64_MAX) return false;
    sequence = account->server_rewards.last_sequence + 1; return true;
}

SRewardGrantResult CAccountDataStore::GrantReward(const std::string& name, std::uint64_t sequence,
    std::span<const SInventoryItem> items, std::int64_t experience_delta)
{
    SRewardGrantResult result;
    const auto reject = [&](ERewardGrantOutcome outcome) { result.outcome = outcome; return result; };
    const auto* current = FindAccountConst(name);
    if (!current || name.starts_with("@sandbox:") || current->character.character_id.empty() || !sequence ||
        experience_delta < 0 || items.size() > 32 || (items.empty() && !experience_delta)) return reject(ERewardGrantOutcome::Invalid);
    std::vector<SInventoryItem> canonical;
    for (const auto& item : items) {
        if (!item.count || !item.petal_type || !IsKnownPetalTypeId(item.petal_type) ||
            !IsKnownRarity(static_cast<ERarity>(item.rarity)) || item.rarity == static_cast<unsigned>(ERarity::Unique) ||
            !AddInventoryStackExact(canonical, item.petal_type, item.rarity, item.count)) return reject(ERewardGrantOutcome::Invalid);
    }
    std::sort(canonical.begin(), canonical.end(), [](const auto& a, const auto& b) {
        return a.petal_type != b.petal_type ? a.petal_type < b.petal_type : a.rarity < b.rarity;
    });
    if (sequence <= current->server_rewards.last_sequence) {
        const auto prior = std::find_if(current->server_rewards.receipts.begin(), current->server_rewards.receipts.end(),
            [sequence](const auto& receipt) { return receipt.sequence == sequence; });
        if (prior == current->server_rewards.receipts.end()) return reject(ERewardGrantOutcome::OutcomeExpired);
        if (prior->items != canonical || prior->experience_delta != experience_delta) return reject(ERewardGrantOutcome::ConflictingRequest);
        result.outcome = ERewardGrantOutcome::Completed; result.accepted = true; result.receipt = *prior; return result;
    }
    if (current->server_rewards.last_sequence == UINT64_MAX || sequence != current->server_rewards.last_sequence + 1)
        return reject(ERewardGrantOutcome::OutOfOrder);
    if (g_economy_operation_active || current->economy.inventory_revision == UINT64_MAX) return reject(ERewardGrantOutcome::StorageBusy);
    std::uint64_t generation = 0;
    {
        std::lock_guard<std::mutex> lock(g_save_mutex);
        if (!g_accept_saves || !g_save_worker_running || g_next_save_generation == UINT64_MAX)
            return reject(ERewardGrantOutcome::StorageBusy);
        const auto pending = std::count_if(current->server_rewards.receipts.begin(), current->server_rewards.receipts.end(), [&](const auto& receipt) {
            return receipt.save_generation > g_persisted_save_generation;
        });
        if (pending >= SCharacterRewardState::pending_limit) return reject(ERewardGrantOutcome::StorageBusy);
        generation = g_next_save_generation + 1;
    }
    // Prepare the entire new account before publishing it: a refused queue leaves resources and sequence untouched.
    SPlayerAccount next = *current;
    for (const auto& item : canonical)
        if (!AddInventoryStackExact(next.inventory, item.petal_type, item.rarity, item.count)) return reject(ERewardGrantOutcome::Invalid);
    if (experience_delta > 0) {
        next.exp = std::max<std::int64_t>(0, next.exp);
        next.exp = experience_delta > INT64_MAX - next.exp ? INT64_MAX : next.exp + experience_delta;
        const int maximum_level = std::max(1, game_config::player_level_max);
        while (next.level < maximum_level) {
            const auto required = RequiredCharacterExperience(next.level);
            if (next.exp < required) break;
            next.exp -= required; ++next.level;
            next.talent_points = static_cast<int>(std::min<std::int64_t>(INT_MAX,
                static_cast<std::int64_t>(std::max(0, next.talent_points)) + CharacterTalentPointsForLevel(next.level)));
        }
        if (next.level >= maximum_level) next.exp = 0;
    }
    TouchInventory(next);
    SRewardGrantReceipt receipt{sequence, std::move(canonical), experience_delta, next.level, next.exp,
        next.talent_points, next.economy.inventory_revision, generation};
    auto& rewards = next.server_rewards;
    rewards.last_sequence = sequence;
    if (rewards.receipts.size() >= SCharacterRewardState::receipt_limit) rewards.receipts.erase(rewards.receipts.begin());
    rewards.receipts.push_back(receipt);
    result.receipt = receipt;
    auto* account = FindAccount(name);
    SPlayerAccount before = std::move(*account);
    *account = std::move(next);
    if (!QueueAccountSave(nullptr, nullptr)) {
        *account = std::move(before); g_snapshot_cache.MarkDirty(name);
        result.receipt = {}; return reject(ERewardGrantOutcome::StorageBusy);
    }
    result.outcome = ERewardGrantOutcome::Completed; result.accepted = true; result.newly_applied = true;
    return result;
}

void CAccountDataStore::SetProgress(const std::string& name, int level, std::int64_t exp)
{
    SPlayerAccount* account = FindAccount(name);
    if (!account) return;

    account->level = std::max(1, level);
    account->exp = std::max<std::int64_t>(0, exp);
    Save();
}

int CAccountDataStore::GetTalentPoints(const std::string& name)
{
    const SPlayerAccount* account = FindAccountConst(name);
    return account ? std::max(0, account->talent_points) : 0;
}

void CAccountDataStore::SetTalentPoints(const std::string& name, int talent_points)
{
    SPlayerAccount* account = FindAccount(name);
    if (!account) return;

    account->talent_points = std::max(0, talent_points);
    Save();
}

void CAccountDataStore::AddTalentPoints(const std::string& name, int talent_points)
{
    if (talent_points == 0) return;

    SPlayerAccount* account = FindAccount(name);
    if (!account) return;

    account->talent_points = std::max(0, account->talent_points + talent_points);
    Save();
}

std::vector<SAccountTalent> CAccountDataStore::GetTalents(const std::string& name)
{
    const SPlayerAccount* account = FindAccountConst(name);
    return account ? account->talents : std::vector<SAccountTalent>{};
}

void CAccountDataStore::SetTalents(const std::string& name, const std::vector<SAccountTalent>& talents)
{
    SPlayerAccount* account = FindAccount(name);
    if (!account) return;

    account->talents = talents;
    Save();
}

std::vector<SAccountCodexEntry> CAccountDataStore::GetCodex(const std::string& name)
{
    const SPlayerAccount* account = FindAccountConst(name);
    return account ? account->codex : std::vector<SAccountCodexEntry>{};
}

void CAccountDataStore::AddCodexKill(const std::string& name, uint8_t mob_type, uint8_t rarity)
{
    if (name.empty() || mob_type == 0 || rarity == 0) return;

    SPlayerAccount* account = FindAccount(name);
    if (!account) return;

    for (SAccountCodexEntry& entry : account->codex)
    {
        if (entry.mob_type == mob_type && entry.rarity == rarity)
        {
            entry.count = std::min<uint32_t>(UINT32_MAX, entry.count + 1);
            Save();
            return;
        }
    }
    account->codex.push_back({ mob_type, rarity, 1 });
    Save();
}

void CAccountDataStore::SetSlot(const std::string& name, uint8_t slot_index, uint8_t petal_type, uint8_t rarity)
{
    SPlayerAccount* account = FindAccount(name);
    if (!account) return;

    if (account->slots.size() <= slot_index) account->slots.resize(static_cast<size_t>(slot_index) + 1);
    account->slots[slot_index] = { petal_type, rarity, 1 };
    TouchInventory(*account);
    Save();
}

void CAccountDataStore::ClearSlot(const std::string& name, uint8_t slot_index)
{
    SPlayerAccount* account = FindAccount(name);
    if (!account || slot_index >= account->slots.size()) return;

    account->slots[slot_index] = {};
    TouchInventory(*account);
    Save();
}

bool CAccountDataStore::SetSecondarySlot(const std::string& name, uint8_t slot_index, uint8_t petal_type,
                                         uint8_t rarity)
{
    if (petal_type == 0 || rarity == 0) return ClearSecondarySlot(name, slot_index);

    SPlayerAccount* account = FindAccount(name);
    if (!account) return false;

    auto inventory_it = std::find_if(
        account->inventory.begin(), account->inventory.end(), [petal_type, rarity](const SInventoryItem& item) {
            return item.petal_type == petal_type && item.rarity == rarity && item.count > 0;
        });
    if (inventory_it == account->inventory.end()) return false;

    if (account->secondary_slots.size() <= slot_index)
        account->secondary_slots.resize(static_cast<size_t>(slot_index) + 1);
    SInventoryItem old_item = account->secondary_slots[slot_index];

    inventory_it->count -= 1;
    if (inventory_it->count == 0) account->inventory.erase(inventory_it);
    if (old_item.petal_type != 0 && old_item.rarity != 0) AddItem(name, old_item.petal_type, old_item.rarity, 1);

    account = FindAccount(name);
    if (!account) return false;
    if (account->secondary_slots.size() <= slot_index)
        account->secondary_slots.resize(static_cast<size_t>(slot_index) + 1);
    account->secondary_slots[slot_index] = { petal_type, rarity, 1 };
    TouchInventory(*account);
    Save();
    return true;
}

bool CAccountDataStore::ClearSecondarySlot(const std::string& name, uint8_t slot_index)
{
    SPlayerAccount* account = FindAccount(name);
    if (!account || slot_index >= account->secondary_slots.size()) return false;

    SInventoryItem old_item = account->secondary_slots[slot_index];
    account->secondary_slots[slot_index] = {};
    TouchInventory(*account);
    if (old_item.petal_type != 0 && old_item.rarity != 0) AddItem(name, old_item.petal_type, old_item.rarity, 1);
    Save();
    return true;
}

bool CAccountDataStore::TakeItem(const std::string& name, uint8_t petal_type, uint8_t rarity, uint32_t count)
{
    if (count == 0) return true;

    SPlayerAccount* account = FindAccount(name);
    if (!account) return false;

    auto it = std::find_if(account->inventory.begin(), account->inventory.end(),
                           [petal_type, rarity](const SInventoryItem& item) {
                               return item.petal_type == petal_type && item.rarity == rarity;
                           });
    if (it == account->inventory.end() || it->count < count) return false;

    it->count -= count;
    if (it->count == 0) account->inventory.erase(it);
    TouchInventory(*account);
    Save();
    return true;
}

void CAccountDataStore::AddItem(const std::string& name, uint8_t petal_type, uint8_t rarity, uint32_t count)
{
    if (count == 0 || petal_type == 0 || rarity == 0) return;

    SPlayerAccount* account = FindAccount(name);
    if (!account) return;

    auto it = std::find_if(account->inventory.begin(), account->inventory.end(),
                           [petal_type, rarity](const SInventoryItem& item) {
                               return item.petal_type == petal_type && item.rarity == rarity;
                           });
    if (it == account->inventory.end())
    {
        account->inventory.push_back({ petal_type, rarity, std::min(count, max_inventory_item_count) });
    } else
    {
        uint64_t total = static_cast<uint64_t>(it->count) + count;
        it->count = static_cast<uint32_t>(std::min<uint64_t>(total, max_inventory_item_count));
    }
    TouchInventory(*account);
    Save();
}

bool CAccountDataStore::HasItem(const std::string& name, uint8_t petal_type, uint8_t rarity, uint32_t count)
{
    const SPlayerAccount* account = FindAccountConst(name);
    if (!account) return false;

    auto it = std::find_if(account->inventory.begin(), account->inventory.end(),
                           [petal_type, rarity](const SInventoryItem& item) {
                               return item.petal_type == petal_type && item.rarity == rarity;
                           });
    return it != account->inventory.end() && it->count >= count;
}

SPlayerAccount* CAccountDataStore::FindAccount(const std::string& name)
{
    if (g_economy_operation_active && std::find(g_economy_accounts.begin(), g_economy_accounts.end(), name) == g_economy_accounts.end())
        throw std::logic_error("Economy operation mutated an undeclared account");
    auto it = std::find_if(g_accounts.begin(), g_accounts.end(),
                           [&name](const SPlayerAccount& account) { return account.name == name; });
    if (it == g_accounts.end()) return nullptr;
    g_snapshot_cache.MarkDirty(name);
    return &*it;
}

const SPlayerAccount* CAccountDataStore::FindAccountConst(const std::string& name)
{
    auto it = std::find_if(g_accounts.begin(), g_accounts.end(),
                           [&name](const SPlayerAccount& account) { return account.name == name; });
    return it == g_accounts.end() ? nullptr : &*it;
}

bool CAccountDataStore::SandboxCloneAccount(const std::string& sandbox_key, const std::string& source_account)
{
    const SPlayerAccount* source = FindAccountConst(source_account);
    if (!source) return false;
    return RestoreSandboxAccountInternal(sandbox_key, *source, false);
}

bool CAccountDataStore::CaptureSandboxAccount(const std::string& sandbox_key, SPlayerAccount& state)
{
    if (!sandbox_key.starts_with("@sandbox:")) return false;
    const auto* account = FindAccountConst(sandbox_key);
    if (!account) return false;
    state = *account;
    return true;
}

bool CAccountDataStore::RestoreSandboxAccount(const std::string& sandbox_key, const SPlayerAccount& source)
{
    return RestoreSandboxAccountInternal(sandbox_key, source, true);
}

bool CAccountDataStore::RestoreSandboxAccountInternal(const std::string& sandbox_key, const SPlayerAccount& source, bool restore_requests)
{
    if (g_economy_operation_active) return false;
    if (!sandbox_key.starts_with("@sandbox:") || sandbox_key.size() <= 9) return false;
    // 仅复制玩法进度，进度作用域不承担认证身份。
    SPlayerAccount sandbox;
    sandbox.name = sandbox_key;
    sandbox.level = source.level;
    sandbox.exp = source.exp;
    sandbox.talent_points = source.talent_points;
    sandbox.talents = source.talents;
    sandbox.inventory = source.inventory;
    sandbox.slots = source.slots;
    sandbox.secondary_slots = source.secondary_slots;
    sandbox.codex = source.codex;
    if (restore_requests) sandbox.economy = source.economy;
    if (auto* existing = FindAccount(sandbox_key)) *existing = std::move(sandbox);
    else g_accounts.push_back(std::move(sandbox));
    return true;
}

void CAccountDataStore::RemoveSandboxAccount(const std::string& sandbox_key)
{
    if (!sandbox_key.starts_with("@sandbox:")) return;
    if (g_economy_operation_active) throw std::logic_error("Cannot remove progress scope during an economy operation");
    std::erase_if(g_accounts, [&](const auto& account) { return account.name == sandbox_key; });
}
