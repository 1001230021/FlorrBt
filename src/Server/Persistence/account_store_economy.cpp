#include "account_store_internal.h"

using namespace account_store_detail;

bool CAccountDataStore::InitializeUniqueOwnership(const std::filesystem::path& legacy_path, std::string* error)
{
    if (g_economy_operation_active) { if (error) *error = "Cannot migrate ownership during an economy operation"; return false; }
    if (error) error->clear();
    if (g_unique_ledger_initialized)
    {
        if (g_unique_migration_pending && !Flush(error)) return false;
        g_unique_migration_pending = false;
        return true;
    }
    auto migrated = g_accounts;
    auto fail = [&](std::string message) { if (error) *error = std::move(message); return false; };
    for (const auto& account : migrated)
        if (!account.unique_petals.empty()) return fail("Unversioned Unique ledger; migration requires an explicit source");

    std::error_code filesystem_error;
    const bool exists = !legacy_path.empty() && std::filesystem::exists(legacy_path, filesystem_error);
    if (filesystem_error) return fail("Cannot inspect legacy Unique registry: " + filesystem_error.message());
    if (exists)
    {
        const auto root = CJsonValue::LoadFromFile(legacy_path, error);
        if (!root || !root->IsObject()) return fail("Invalid legacy Unique registry (original file retained)");
        const auto* version = root->Find("version");
        if (version && (!version->IsNumber() || version->AsNumber() != 1))
            return fail("Unsupported legacy Unique registry version");
        const auto* owners = root->Find("owners");
        if (owners && !owners->IsArray()) return fail("Legacy Unique owners must be an array");
        if (owners)
            for (const auto& record : owners->AsArray())
            {
                const auto* type = record.Find("type");
                const auto* cost = record.Find("cost");
                const auto* owner = record.Find("owner");
                if (!type || !type->IsNumber() || type->AsNumber() != type->AsInt(-1) ||
                    type->AsInt() <= 0 || type->AsInt() > 255 || !IsKnownPetalTypeId(type->AsInt()) ||
                    !cost || !cost->IsNumber() || cost->AsNumber() != cost->AsInt(-1) || cost->AsInt(-1) < 0 ||
                    !owner || !owner->IsString() || owner->AsString().empty() || owner->AsString().rfind("@sandbox:", 0) == 0)
                    return fail("Invalid legacy Unique ownership record");
                const auto account = std::find_if(migrated.begin(), migrated.end(),
                    [&](const auto& value) { return value.name == owner->AsString(); });
                if (account == migrated.end()) return fail("Legacy Unique owner account is missing: " + owner->AsString());
                account->unique_petals.push_back({static_cast<uint8_t>(type->AsInt()), cost->AsInt()});
            }
    }
    if (!ValidateUniqueOwnership(migrated, error)) return false;
    g_accounts = std::move(migrated);
    g_snapshot_cache.Reset(); // 迁移绕过常规脏标记，需重置缓存。
    g_unique_ledger_initialized = true;
    g_unique_migration_pending = true;
    RebuildUniqueOwners();
    // 允许进入游戏前先提交迁移；保留旧源文件，已有新版账本时不再读旁路文件。
    if (!Flush(error)) return false;
    g_unique_migration_pending = false;
    return true;
}

const std::vector<SUniquePetalOwner>& CAccountDataStore::UniqueOwners() { return g_unique_owners; }

const SUniquePetalOwner* CAccountDataStore::FindUniqueOwner(EPetalType type)
{
    const auto found = std::find_if(g_unique_owners.begin(), g_unique_owners.end(),
                                  [type](const auto& owner) { return owner.type == type; });
    return found == g_unique_owners.end() ? nullptr : &*found;
}

bool CAccountDataStore::ExchangeUniquePetal(const std::string& getter, int cost,
                                            uint8_t petal_type, SUniquePetalExchangeResult* result,
                                            std::string* error)
{
    if (result) *result = {};
    if (error) error->clear();
    if (!g_unique_ledger_initialized || g_unique_migration_pending || getter.empty() ||
        getter.rfind("@sandbox:", 0) == 0 || !IsKnownPetalTypeId(petal_type) || petal_type == 0 || cost < 0)
    {
        if (error) *error = "Invalid unique petal exchange arguments";
        return false;
    }
    const auto* previous = FindUniqueOwner(static_cast<EPetalType>(petal_type));
    const std::string old_owner = previous ? previous->owner : std::string{};
    const int old_cost = previous ? previous->cost : 0;

    SPlayerAccount* getter_account = FindAccount(getter);
    if (!getter_account)
    {
        if (error) *error = "Getter account '" + getter + "' does not exist";
        return false;
    }

    SPlayerAccount* old_owner_account = nullptr;
    if (!old_owner.empty())
    {
        old_owner_account = FindAccount(old_owner);
        if (!old_owner_account)
        {
            if (error) *error = "Old owner account '" + old_owner + "' does not exist";
            return false;
        }
    }

    const SPlayerAccount getter_snapshot = *getter_account;
    const bool shared_account = old_owner_account == getter_account;
    const SPlayerAccount old_owner_snapshot = old_owner_account ? *old_owner_account : SPlayerAccount{};
    SUniquePetalExchangeResult exchange_result;

    auto rollback = [&]() {
        *getter_account = getter_snapshot;
        if (old_owner_account && !shared_account) *old_owner_account = old_owner_snapshot;
        RebuildUniqueOwners();
    };
    auto fail = [&](std::string message) {
        rollback();
        if (error) *error = std::move(message);
        return false;
    };

    if (old_owner_account)
    {
        SAccountPetalMutation& mutation = FindOrAddMutation(exchange_result, old_owner);
        if (!TakeStoredPetals(*old_owner_account, petal_type, static_cast<uint8_t>(ERarity::Unique), 1, mutation))
            return fail("Old owner '" + old_owner + "' does not have the registered Unique " +
                        std::string(GetPetalTypeName(petal_type)));

        const uint32_t refund = static_cast<uint32_t>(std::max(0, old_cost - 1));
        if (!AddInventoryStackExact(old_owner_account->inventory, petal_type, static_cast<uint8_t>(ERarity::Super),
                                    refund))
            return fail("Super refund would overflow old owner '" + old_owner + "' inventory");
    }

    SAccountPetalMutation& getter_mutation = FindOrAddMutation(exchange_result, getter);
    if (!TakeStoredPetals(*getter_account, petal_type, static_cast<uint8_t>(ERarity::Super),
                          static_cast<uint32_t>(cost), getter_mutation))
        return fail("Getter '" + getter + "' does not have " + std::to_string(cost) + " Super " +
                    std::string(GetPetalTypeName(petal_type)));

    if (!AddInventoryStackExact(getter_account->inventory, petal_type, static_cast<uint8_t>(ERarity::Unique), 1))
        return fail("Unique petal would overflow getter '" + getter + "' inventory");

    if (old_owner_account)
        std::erase_if(old_owner_account->unique_petals, [petal_type](const auto& entry) { return entry.petal_type == petal_type; });
    getter_account->unique_petals.push_back({petal_type, cost});
    std::sort(getter_account->unique_petals.begin(), getter_account->unique_petals.end(),
              [](const auto& a, const auto& b) { return a.petal_type < b.petal_type; });
    std::string consistency_error;
    if (!ValidateUniqueOwnership(g_accounts, &consistency_error)) return fail(std::move(consistency_error));
    TouchInventory(*getter_account);
    if (old_owner_account && !shared_account) TouchInventory(*old_owner_account);
    RebuildUniqueOwners();

    std::string save_error;
    if (!Save(&save_error))
    {
        rollback();
        std::string rollback_save_error;
        Save(&rollback_save_error);
        if (error)
        {
            *error = "Failed to save unique petal exchange: " + save_error;
            if (!rollback_save_error.empty()) *error += "; failed to persist rollback: " + rollback_save_error;
        }
        return false;
    }

    if (result) *result = std::move(exchange_result);
    return true;
}

bool CAccountDataStore::CraftItem(const std::string& name, uint8_t petal_type, uint8_t rarity, uint32_t count,
                                  SCraftResult* result)
{
    if (result) *result = {};
    if (petal_type == 0 || rarity == 0 || count < 5) return false;

    uint8_t result_rarity = CalculateCraftResultRarity(rarity);
    float success_chance = CalculateCraftSuccessChance(rarity);
    if (result_rarity == 0 || success_chance <= 0.f) return false;

    SPlayerAccount* account = FindAccount(name);
    if (!account) return false;

    auto inventory = account->inventory;
    auto source_it = std::find_if(inventory.begin(), inventory.end(),
                                  [petal_type, rarity](const SInventoryItem& item) {
                                      return item.petal_type == petal_type && item.rarity == rarity;
                                  });
    if (source_it == inventory.end() || source_it->count < count) return false;

    source_it->count -= count;
    if (source_it->count == 0) inventory.erase(source_it);
    struct SRngRollback
    {
        std::mt19937 before = GetRng();
        bool committed = false;
        ~SRngRollback() { if (!committed) GetRng() = before; }
    } rng;

    constexpr uint32_t max_craft_attempts_per_request = 10000;
    SCraftResult craft_result;
    craft_result.changed = true;
    craft_result.petal_type = petal_type;
    craft_result.rarity = rarity;
    craft_result.result_rarity = result_rarity;
    craft_result.consumed = count;

    uint32_t source_pool = count;
    std::uniform_int_distribution<int> return_dist(1, 4);

    while (source_pool >= 5 && craft_result.attempts < max_craft_attempts_per_request)
    {
        source_pool -= 5;
        craft_result.attempts += 1;

        if (CheckChance(success_chance))
        {
            if (!AddInventoryStackExact(inventory, petal_type, result_rarity, 1)) return false;
            AddInventoryStack(craft_result.items, petal_type, result_rarity, 1);
            craft_result.successes += 1;
        } else
        {
            source_pool += static_cast<uint32_t>(return_dist(GetRng()));
        }
    }

    if (source_pool > 0)
    {
        if (!AddInventoryStackExact(inventory, petal_type, rarity, source_pool)) return false;
        AddInventoryStack(craft_result.items, petal_type, rarity, source_pool);
    }

    NormalizeInventory(inventory);
    NormalizeInventory(craft_result.items);
    // 结果也在提交前分配，失败不能消耗材料或推进随机流。
    if (result) *result = craft_result;
    account->inventory = std::move(inventory);
    TouchInventory(*account);
    Save();
    rng.committed = true;
    return true;
}

bool CAccountDataStore::IsEconomyOperationActive() { return g_economy_operation_active; }

std::optional<CPreparedAccountLoadout> CAccountDataStore::PrepareLoadout(const std::string& name,
    std::span<const SInventoryItem> primary, std::span<const SInventoryItem> secondary, std::string* error)
{
    if (error) error->clear();
    const auto* account = FindAccountConst(name);
    const auto fail = [&](const char* message) -> std::optional<CPreparedAccountLoadout> {
        if (error) *error = message; return std::nullopt;
    };
    if (!account || primary.size() > 255 || secondary.size() > 255) return fail("Invalid loadout shape");
    const auto empty = [](const auto& item) { return !item.petal_type && !item.rarity && !item.count; };
    const auto valid = [](const auto& item) {
        return item.petal_type && IsKnownPetalTypeId(item.petal_type) && IsKnownRarity(static_cast<ERarity>(item.rarity));
    };
    for (const auto items : {primary, secondary})
        for (const auto& item : items)
            if (!empty(item) && (!valid(item) || item.count != 1)) return fail("Invalid loadout item");

    CPreparedAccountLoadout plan;
    plan.m_account = name; plan.m_revision = account->economy.inventory_revision;
    plan.m_primary.assign(primary.begin(), primary.end()); plan.m_secondary.assign(secondary.begin(), secondary.end());
    plan.m_changed = plan.m_primary != account->slots || plan.m_secondary != account->secondary_slots;
    if (!plan.m_changed) return plan;

    // 暂存池包含卸下装备，可暂时超出背包堆叠上限；只校验最终背包。
    std::map<std::pair<uint8_t, uint8_t>, std::uint64_t> stock;
    for (const auto* items : {&account->inventory, &account->slots, &account->secondary_slots})
        for (const auto& item : *items)
        {
            if (empty(item)) continue;
            if (!valid(item) || !item.count) return fail("Invalid stored item");
            auto& count = stock[{item.petal_type, item.rarity}];
            if (count > UINT64_MAX - item.count) return fail("Stored resource count overflow");
            count += item.count;
        }
    for (const auto items : {primary, secondary})
        for (const auto& item : items)
        {
            if (empty(item)) continue;
            auto& count = stock[{item.petal_type, item.rarity}];
            if (!count) return fail("Insufficient items for complete loadout");
            --count;
        }
    for (const auto& [item, count] : stock)
    {
        if (count > max_inventory_item_count) return fail("Returned items exceed bag capacity");
        if (count) plan.m_inventory.push_back({item.first, item.second, static_cast<uint32_t>(count)});
    }
    NormalizeInventory(plan.m_inventory);
    return plan;
}

bool CAccountDataStore::CommitLoadout(CPreparedAccountLoadout&& plan)
{
    if (!plan.m_valid) return false;
    plan.m_valid = false;
    auto* account = FindAccount(plan.m_account);
    if (!account || account->economy.inventory_revision != plan.m_revision) return false;
    if (!plan.m_changed) return true;
    account->inventory = std::move(plan.m_inventory);
    account->slots = std::move(plan.m_primary);
    account->secondary_slots = std::move(plan.m_secondary);
    TouchInventory(*account); Save(); return true;
}

bool CAccountDataStore::GetEconomyCounters(const std::string& name, std::uint64_t& revision, std::uint64_t& last_request)
{
    const auto* account = FindAccountConst(name);
    if (!account) return false;
    revision = account->economy.inventory_revision; last_request = account->economy.last_request_id;
    return true;
}

bool CAccountDataStore::FindEconomyReceipt(const std::string& name, std::uint64_t request, SEconomyReceipt& receipt)
{
    const auto* account = FindAccountConst(name);
    if (!account) return false;
    const auto found = std::find_if(account->economy.receipts.begin(), account->economy.receipts.end(),
                                  [request](const auto& value) { return value.request_id == request; });
    if (found == account->economy.receipts.end()) return false;
    receipt = *found; return true;
}

bool CAccountDataStore::EconomyReceiptCommitted(const SEconomyReceipt& receipt)
{
    return IsSaveCommitted(receipt.required_save_generation);
}

std::uint64_t CAccountDataStore::CurrentSaveFence()
{
    std::lock_guard<std::mutex> lock(g_save_mutex);
    if (g_save_batch_dirty && g_next_save_generation != UINT64_MAX) return g_next_save_generation + 1;
    return g_next_save_generation;
}

bool CAccountDataStore::IsSaveCommitted(std::uint64_t generation)
{
    std::lock_guard<std::mutex> lock(g_save_mutex);
    return !generation || g_persisted_save_generation >= generation;
}

SEconomyDispatch CAccountDataStore::ExecuteEconomyRequest(const std::string& name, const SEconomyRequestContext& request,
    EEconomyOperation operation, std::string fingerprint, const std::function<EEconomyOutcome(SCraftResult&)>& action,
    std::span<const std::string> other_accounts)
{
    SEconomyDispatch result;
    auto& receipt = result.receipt;
    receipt.request_id = request.request_id; receipt.expected_revision = request.expected_revision;
    receipt.operation = operation; receipt.fingerprint = std::move(fingerprint);
    auto reject = [&](EEconomyOutcome outcome) { receipt.outcome = outcome; return result; };
    if (request.inventory_scope != name) return reject(EEconomyOutcome::WrongScope);
    const auto* current = FindAccountConst(name);
    if (!current || !request.request_id || !action || other_accounts.size() > 16 ||
        static_cast<unsigned>(operation) < 1 || static_cast<unsigned>(operation) > 3 ||
        receipt.fingerprint.empty() || receipt.fingerprint.size() > 2048 || receipt.fingerprint.size() % 2 ||
        !std::all_of(receipt.fingerprint.begin(), receipt.fingerprint.end(), [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        })) return reject(EEconomyOutcome::Invalid);
    receipt.result_revision = current->economy.inventory_revision;
    if (request.request_id <= current->economy.last_request_id)
    {
        SEconomyReceipt prior;
        if (!FindEconomyReceipt(name, request.request_id, prior)) return reject(EEconomyOutcome::OutcomeExpired);
        if (prior.operation != operation || prior.expected_revision != request.expected_revision || prior.fingerprint != receipt.fingerprint)
            return reject(EEconomyOutcome::ConflictingRequest);
        result.has_receipt = true; result.receipt = std::move(prior); return result;
    }
    if (request.request_id != current->economy.last_request_id + 1) return reject(EEconomyOutcome::OutOfOrder);
    if (g_economy_operation_active || current->economy.inventory_revision == UINT64_MAX)
        return reject(EEconomyOutcome::StorageBusy);
    {
        std::lock_guard<std::mutex> lock(g_save_mutex);
        if (!g_accept_saves || !g_save_worker_running || g_next_save_generation == UINT64_MAX)
            return reject(EEconomyOutcome::StorageBusy);
        const auto pending = std::count_if(current->economy.receipts.begin(), current->economy.receipts.end(), [&](const auto& item) {
            return item.required_save_generation > g_persisted_save_generation;
        });
        if (pending >= SAccountEconomyState::pending_limit) return reject(EEconomyOutcome::StorageBusy);
        receipt.required_save_generation = name.starts_with("@sandbox:") ? 0 : g_next_save_generation + 1;
    }

    // 操作前预分配回滚及回执；回调只能修改声明的账号，不能刷新或改存储拓扑。
    // 拒绝操作时恢复余额及随机流。
    CSaveBatch save_batch;
    std::vector<std::string> accounts{name};
    for (const auto& other : other_accounts)
        if (!other.empty() && std::find(accounts.begin(), accounts.end(), other) == accounts.end()) accounts.push_back(other);
    std::vector<std::pair<size_t, SPlayerAccount>> before;
    before.reserve(accounts.size());
    for (const auto& account_name : accounts)
    {
        auto* account = FindAccount(account_name);
        if (!account) return reject(EEconomyOutcome::Invalid);
        before.emplace_back(static_cast<size_t>(account - g_accounts.data()), *account);
    }
    auto old_unique_owners = g_unique_owners;
    auto rng_before = GetRng();
    SAccountEconomyState next = current->economy;
    next.receipts.reserve(SAccountEconomyState::receipt_limit + 1);
    g_economy_accounts = std::move(accounts);
    struct SActive
    {
        SActive() { g_economy_operation_active = true; }
        ~SActive() { g_economy_operation_active = false; g_economy_accounts.clear(); }
    } active;
    bool rolled_back = false;
    const auto rollback = [&]() noexcept {
        if (rolled_back) return;
        for (auto& [index, account] : before) g_accounts[index] = std::move(account);
        g_unique_owners.swap(old_unique_owners); GetRng() = rng_before;
        rolled_back = true;
    };
    try
    {
        receipt.outcome = request.expected_revision == current->economy.inventory_revision
            ? action(receipt.craft) : EEconomyOutcome::StaleRevision;
        if (receipt.outcome != EEconomyOutcome::Completed)
        {
            rollback();
            receipt.craft.changed = false; receipt.craft.consumed = 0; receipt.craft.attempts = 0;
            receipt.craft.successes = 0; receipt.craft.items.clear();
        }
        if (static_cast<unsigned>(receipt.outcome) >= static_cast<unsigned>(EEconomyOutcome::Pending))
            throw std::logic_error("Economy action returned a nonterminal outcome");
        auto& account = g_accounts[before.front().first];
        receipt.result_revision = account.economy.inventory_revision;
        next.inventory_revision = receipt.result_revision; next.last_request_id = request.request_id;
        if (next.receipts.size() >= SAccountEconomyState::receipt_limit) next.receipts.erase(next.receipts.begin());
        next.receipts.push_back(receipt);
        account.economy = std::move(next);
        Save(); // 与余额及最终回执合并保存。
        result.has_receipt = true;
        result.newly_executed = receipt.outcome == EEconomyOutcome::Completed;
        return result;
    }
    catch (...) { rollback(); throw; }
}
