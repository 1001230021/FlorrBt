#include "account_store_internal.h"

using namespace account_store_detail;

bool CAccountDataStore::Load(const std::filesystem::path& path, std::string* error)
{
    if (error) error->clear();
    {
        std::lock_guard<std::mutex> lock(g_save_mutex);
        if (g_save_worker_running || g_save_worker.joinable())
        {
            if (error) *error = "Account data store is already loaded";
            return false;
        }
    }

    g_account_path = path;
    g_accounts.clear();
    g_invitations.clear();
    g_registration_fences.clear();
    g_unique_owners.clear();
    g_unique_ledger_initialized = false;
    g_unique_migration_pending = false;
    g_snapshot_cache.Reset();
    g_save_batch_depth = 0;
    g_save_batch_dirty = false;
    g_backend_is_mysql = game_config::account_backend == "mysql";

    bool create_fresh_file = false;
    std::uint64_t loaded_generation = 0;
    std::string load_warning;

    if (g_backend_is_mysql)
    {
        std::string mysql_error;
        std::vector<std::string> invitations;
        if (!mysql_account_backend::LoadAll(g_accounts, loaded_generation, &mysql_error, &g_unique_ledger_initialized, &invitations) ||
            !ValidateInvitationPool(invitations, &mysql_error))
        {
            if (error) *error = "Failed to load accounts from MySQL: " + mysql_error;
            return false;
        }
        g_invitations.insert(invitations.begin(), invitations.end());
    } else if (!std::filesystem::exists(path))
    {
        create_fresh_file = true;
    } else
    {
        std::string parse_error;
        std::optional<CJsonValue> root_value = CJsonValue::LoadFromFile(path, &parse_error);
        if (!root_value || !root_value->IsObject())
        {
            const std::string reason = root_value ? "Root is not an object" : parse_error;
            if (!BackupCorruptAccountData(path, reason, &load_warning))
            {
                if (error) *error = load_warning;
                return false;
            }
            create_fresh_file = true;
        } else
        {
            loaded_generation = JsonGenerationToUint64(root_value->Find("generation"));
            if (const auto* invitations = root_value->Find("unused_registration_invitations"))
            {
                if (!invitations->IsArray()) { if (error) *error = "Invalid unused registration invitations"; return false; }
                for (const auto& entry : invitations->AsArray())
                    if (!entry.IsString() || !ValidInvitationFormat(entry.AsString()) || !g_invitations.insert(entry.AsString()).second)
                    { if (error) *error = "Invalid or duplicate unused registration invitation"; return false; }
            }
            if (const auto* version = root_value->Find("unique_ledger_version"))
            {
                if (!version->IsNumber() || (version->AsNumber() != 0 && version->AsNumber() != 1))
                {
                    if (error) *error = "Unsupported Unique ownership ledger version";
                    return false;
                }
                g_unique_ledger_initialized = version->AsNumber() == 1;
            }
            const CJsonValue* accounts_value = root_value->Find("accounts");
            if (accounts_value && accounts_value->IsArray())
            {
                for (const CJsonValue& account_value : accounts_value->AsArray())
                {
                    if (!account_value.IsObject()) continue;

                    SPlayerAccount account;
                    if (!ReadAccountIdentity(account_value.Find("identity"), account, error)) return false;
                    if (!ReadCharacterState(account_value.Find("character"), account.character, error) ||
                        !ReadCharacterRewards(account_value.Find("server_rewards"), account.server_rewards, error)) return false;
                    if (const CJsonValue* name = account_value.Find("name")) account.name = name->AsString();
                    if (const CJsonValue* password = account_value.Find("password"))
                        account.password = password->AsString();
                    if (const CJsonValue* email = account_value.Find("email"))
                    {
                        std::string normalized_email;
                        account.email = NormalizeEmailAddress(email->AsString(), normalized_email)
                                            ? std::move(normalized_email)
                                            : TrimAsciiWhitespace(email->AsString());
                    }
                    if (const CJsonValue* trusted_ip = account_value.Find("trusted_ip"))
                    {
                        const std::string loaded_ip = trusted_ip->AsString();
                        if (IsValidClientIp(loaded_ip)) account.trusted_ip = loaded_ip;
                    }
                    if (account.trusted_ip.empty())
                    {
                        // 兼容早期开发版本的字段名。
                        if (const CJsonValue* common_ip = account_value.Find("common_ip"))
                        {
                            const std::string loaded_ip = common_ip->AsString();
                            if (IsValidClientIp(loaded_ip)) account.trusted_ip = loaded_ip;
                        }
                    }
                    if (const CJsonValue* email_verified = account_value.Find("email_verified"))
                        account.email_verified = email_verified->AsBool();
                    std::string validated_email;
                    if (!NormalizeEmailAddress(account.email, validated_email)) account.email_verified = false;
                    if (const CJsonValue* level = account_value.Find("level"))
                        account.level = std::max(1, level->AsInt(1));
                    if (const CJsonValue* exp = account_value.Find("exp")) account.exp = JsonExpToInt64(*exp);
                    const CJsonValue* extra = account_value.Find("extra");
                    if (extra) account.extra_json = JsonToString(*extra);
                    bool loaded_talent_points = false;
                    if (const CJsonValue* talent_points = account_value.Find("talent_points"))
                    {
                        account.talent_points = std::max(0, talent_points->AsInt());
                        loaded_talent_points = true;
                    } else if (extra && extra->IsObject())
                    {
                        if (const CJsonValue* talent_points = extra->Find("talent_points"))
                        {
                            account.talent_points = std::max(0, talent_points->AsInt());
                            loaded_talent_points = true;
                        } else if (const CJsonValue* talent_points_alt = extra->Find("tp"))
                        {
                            account.talent_points = std::max(0, talent_points_alt->AsInt());
                            loaded_talent_points = true;
                        }
                    }
                    account.inventory = ParseInventory(account_value.Find("inventory"));
                    account.slots = ParseSlots(account_value.Find("slots"));
                    account.secondary_slots = ParseSlots(account_value.Find("secondary_slots"));
                    const auto* unique_petals = account_value.Find("unique_petals");
                    if ((g_unique_ledger_initialized && !unique_petals) || (unique_petals && !unique_petals->IsArray()))
                    {
                        if (error) *error = "Missing or invalid Unique ownership for '" + account.name + "'";
                        return false;
                    }
                    if (unique_petals)
                        for (const auto& record : unique_petals->AsArray())
                        {
                            if (!record.IsArray() || record.AsArray().size() != 2)
                            {
                                if (error) *error = "Invalid Unique ownership entry";
                                return false;
                            }
                            const auto& fields = record.AsArray();
                            const int type = fields[0].AsInt(-1), cost = fields[1].AsInt(-1);
                            if (!fields[0].IsNumber() || !fields[1].IsNumber() || fields[0].AsNumber() != type ||
                                fields[1].AsNumber() != cost || type <= 0 || type > 255 || cost < 0)
                            {
                                if (error) *error = "Invalid Unique ownership type/cost";
                                return false;
                            }
                            account.unique_petals.push_back({static_cast<uint8_t>(type), cost});
                        }
                    account.talents = ParseTalents(account_value.Find("talents"));
                    if (!ReadEconomyState(account_value.Find("economy"), account.economy, error)) return false;
                    if (const auto* credentials = account_value.Find("recovery_credentials"))
                    {
                        if (!credentials->IsArray()) { if (error) *error = "Invalid account recovery credentials"; return false; }
                        for (const auto& entry : credentials->AsArray())
                        {
                            const auto* device = entry.Find("device_id"), *verifier = entry.Find("verifier"), *expiry = entry.Find("expires_at");
                            if (!device || !device->IsString() || !verifier || !verifier->IsString() || !expiry || !expiry->IsNumber() ||
                                !std::isfinite(expiry->AsNumber()) || expiry->AsNumber() <= 0 || expiry->AsNumber() > 9007199254740991.0 ||
                                std::floor(expiry->AsNumber()) != expiry->AsNumber())
                            { if (error) *error = "Invalid recovery credential record"; return false; }
                            account.recovery_credentials.push_back({device->AsString(), verifier->AsString(), static_cast<std::int64_t>(expiry->AsNumber())});
                        }
                    }
                    if (const CJsonValue* codex_value = account_value.Find("codex"))
                    {
                        if (codex_value->IsArray())
                        {
                            for (const CJsonValue& entry_value : codex_value->AsArray())
                            {
                                if (!entry_value.IsArray() || entry_value.AsArray().size() < 3) continue;
                                const auto& parts = entry_value.AsArray();
                                SAccountCodexEntry entry;
                                entry.mob_type = static_cast<uint8_t>(parts[0].AsInt());
                                entry.rarity = static_cast<uint8_t>(parts[1].AsInt());
                                entry.count = static_cast<uint32_t>(std::max(0, parts[2].AsInt()));
                                if (entry.mob_type > 0 && entry.rarity > 0 && entry.count > 0)
                                    account.codex.push_back(entry);
                            }
                        }
                    }
                    if (account.talents.empty() && extra && extra->IsObject())
                        account.talents = ParseTalents(extra->Find("talents"));
                    if (!loaded_talent_points && account.talents.empty())
                        account.talent_points = TotalTalentPointsForLevel(account.level);
                    NormalizeInventory(account.inventory);

                    if (!account.name.empty() && !account.password.empty() && !FindAccount(account.name))
                        g_accounts.push_back(std::move(account));
                }
            }
        }
    }

    bool identity_migrated = false;
    if (!ValidateAccountIdentities(g_accounts, identity_migrated, error) ||
        !ValidateAccountCharacters(g_accounts, identity_migrated, error) || !ValidateRecoveryCredentials(g_accounts, error)) return false;
    if (g_unique_ledger_initialized && !ValidateUniqueOwnership(g_accounts, error)) return false;
    RebuildUniqueOwners();
    if (!StartSaveWorker(loaded_generation, error)) return false;
    if (create_fresh_file || (identity_migrated && g_unique_ledger_initialized))
    {
        std::string save_error;
        if (!Flush(&save_error))
        {
            std::string shutdown_error;
            ShutDown(&shutdown_error);
            if (error)
            {
                *error = "Failed to create fresh account data: " + save_error;
                if (!shutdown_error.empty()) *error += "; shutdown retry failed: " + shutdown_error;
            }
            return false;
        }
        if (!load_warning.empty()) load_warning += " Created a fresh account file.";
    }
    if (error) *error = load_warning;
    return true;
}

bool CAccountDataStore::Save(std::string* error)
{
    if (g_save_batch_depth > 0)
    {
        g_save_batch_dirty = true;
        if (error) error->clear();
        return true;
    }

    const bool saved = QueueAccountSave(nullptr, error);
    g_save_batch_dirty = !saved;
    return saved;
}

bool CAccountDataStore::Flush(std::string* error)
{
    if (g_economy_operation_active) { if (error) *error = "Cannot flush an unfinished economy operation"; return false; }
    std::uint64_t generation = 0;
    if (!QueueAccountSave(&generation, error)) return false;

    std::unique_lock<std::mutex> lock(g_save_mutex);
    g_flush_generation = std::max(g_flush_generation, generation);
    g_save_condition.notify_all();
    g_save_condition.wait(
        lock, [generation]() { return g_finished_save_generation >= generation || !g_save_worker_running; });

    if (g_persisted_save_generation >= generation)
    {
        if (error) error->clear();
        return true;
    }
    if (error)
        *error = g_last_save_error.empty()
                     ? "Account save worker stopped before flushing generation " + std::to_string(generation)
                     : g_last_save_error;
    return false;
}

bool CAccountDataStore::ShutDown(std::string* error)
{
    if (g_economy_operation_active) { if (error) *error = "Cannot stop an unfinished economy operation"; return false; }
    if (error) error->clear();
    {
        std::lock_guard<std::mutex> lock(g_save_mutex);
        if (!g_save_worker_running && !g_save_worker.joinable()) return true;
    }

    std::string flush_error;
    bool flushed = false;
    for (int attempt = 0; attempt < shutdown_flush_attempts && !flushed; ++attempt)
    {
        if (attempt > 0) std::this_thread::sleep_for(shutdown_retry_delay * attempt);
        flushed = Flush(&flush_error);
    }
    {
        std::unique_lock<std::mutex> lock(g_save_mutex);
        g_accept_saves = false;
        g_stop_save_worker = true;
        const std::uint64_t stop_generation = g_next_save_generation;
        g_save_condition.notify_all();
        g_save_condition.wait(lock, [stop_generation]() {
            return g_finished_save_generation >= stop_generation || !g_save_worker_running;
        });
        if (g_persisted_save_generation < stop_generation)
        {
            flushed = false;
            flush_error = g_last_save_error.empty()
                              ? "Account save worker stopped before generation " + std::to_string(stop_generation)
                              : g_last_save_error;
        }
    }
    if (g_save_worker.joinable()) g_save_worker.join();
    if (g_backend_is_mysql) mysql_account_backend::ResetPublishState();

    if (!flushed && error) *error = flush_error;
    return flushed;
}

std::vector<SPlayerAccount> CAccountDataStore::SnapshotAccounts() { return g_accounts; }

std::vector<std::string> CAccountDataStore::SnapshotInvitations() { return {g_invitations.begin(), g_invitations.end()}; }

bool CAccountDataStore::ValidateInvitation(const std::string& code, std::string* error)
{
    if (error) error->clear();
    const auto normalized = NormalizeInvitation(code);
    if (!ValidInvitationFormat(normalized) || !g_invitations.contains(normalized))
    { if (error) *error = "Invitation code is invalid or already used"; return false; }
    return true;
}

bool CAccountDataStore::GenerateInvitations(size_t count, std::vector<std::string>& codes, std::string* error)
{
    codes.clear();
    if (error) error->clear();
    if (g_economy_operation_active || count == 0 || count > 100)
    { if (error) *error = "Generate between 1 and 100 invitation codes outside an economy operation"; return false; }
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    std::set<std::string> generated;
    for (size_t attempt = 0; generated.size() < count && attempt < count * 100; ++attempt)
    {
        std::string code;
        while (code.size() < 6)
        {
            std::array<unsigned char, 16> bytes{};
            if (!PlatformRandomBytes(bytes.data(), bytes.size()))
            { if (error) *error = "Failed to generate invitation randomness"; return false; }
            for (const auto byte : bytes)
                if (byte < 252) { code += alphabet[byte % alphabet.size()]; if (code.size() == 6) break; }
        }
        if (!g_invitations.contains(code)) generated.insert(std::move(code));
    }
    if (generated.size() != count) { if (error) *error = "Unable to allocate unique invitation codes"; return false; }
    g_invitations.insert(generated.begin(), generated.end());
    if (!QueueAccountSave(nullptr, error))
    { for (const auto& code : generated) g_invitations.erase(code); return false; }
    codes.assign(generated.begin(), generated.end());
    return true;
}

std::uint64_t CAccountDataStore::SnapshotGeneration()
{
    std::lock_guard<std::mutex> lock(g_save_mutex);
    return g_next_save_generation;
}

bool CAccountDataStore::ImportAccounts(std::vector<SPlayerAccount> accounts, std::string* error,
                                      const std::vector<std::string>* invitations)
{
    if (g_economy_operation_active) { if (error) *error = "Cannot replace accounts during an economy operation"; return false; }
    {
        std::lock_guard<std::mutex> lock(g_save_mutex);
        if (!g_save_worker_running)
        {
            if (error) *error = "Account data store is not loaded";
            return false;
        }
    }
    if (invitations && !ValidateInvitationPool(*invitations, error)) return false;
    bool identity_migrated = false;
    if (!ValidateAccountIdentities(accounts, identity_migrated, error) || !ValidateAccountCharacters(accounts, identity_migrated, error) ||
        !ValidateUniqueOwnership(accounts, error) || !ValidateRecoveryCredentials(accounts, error)) return false;
    for (const auto& account : accounts)
    {
        const auto json = CJsonValue::Parse(EconomyStateJson(account.economy), error);
        SAccountEconomyState checked;
        if (!json || !ReadEconomyState(&*json, checked, error)) return false;
    }
    std::uint64_t import_generation = 0;
    {
        std::lock_guard<std::mutex> lock(g_save_mutex);
        if (g_next_save_generation == UINT64_MAX) { if (error) *error = "Account save generation exhausted"; return false; }
        import_generation = g_next_save_generation + 1;
    }
    for (auto& account : accounts) {
        for (auto& receipt : account.economy.receipts)
            receipt.required_save_generation = account.name.starts_with("@sandbox:") ? 0 : import_generation;
        for (auto& receipt : account.server_rewards.receipts)
            receipt.save_generation = import_generation;
    }
    g_accounts = std::move(accounts);
    if (invitations) g_invitations = std::set<std::string>(invitations->begin(), invitations->end());
    g_unique_ledger_initialized = true;
    RebuildUniqueOwners();
    g_snapshot_cache.Reset();
    return Save(error);
}
