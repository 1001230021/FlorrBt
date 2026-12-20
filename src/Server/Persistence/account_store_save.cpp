#include "account_store_internal.h"

namespace account_store_detail
{
void AccountSaveWorkerMain()
{
    std::unique_lock<std::mutex> lock(g_save_mutex);
    auto retry_delay = std::chrono::milliseconds(100);
    while (true)
    {
        g_save_condition.wait(lock, []() { return g_stop_save_worker || g_pending_save.has_value(); });
        if (!g_pending_save && g_stop_save_worker) break;

        const auto max_coalesce_deadline = std::chrono::steady_clock::now() + save_max_coalesce_delay;
        while (g_pending_save && !g_stop_save_worker && g_flush_generation < g_pending_save->generation)
        {
            const std::uint64_t observed_generation = g_pending_save->generation;
            const auto quiet_deadline = std::chrono::steady_clock::now() + save_coalesce_delay;
            const bool interrupted = g_save_condition.wait_until(
                lock, std::min(quiet_deadline, max_coalesce_deadline), [observed_generation]() {
                    return g_stop_save_worker || !g_pending_save ||
                           g_flush_generation >= (g_pending_save ? g_pending_save->generation : 0) ||
                           (g_pending_save && g_pending_save->generation != observed_generation);
                });
            if (!interrupted || std::chrono::steady_clock::now() >= max_coalesce_deadline) break;
        }
        if (!g_pending_save) continue;

        SAccountSaveSnapshot snapshot = std::move(*g_pending_save);
        g_pending_save.reset();
        const bool already_persisted = snapshot.generation <= g_persisted_save_generation;
        lock.unlock();

        std::string save_error;
        bool success = already_persisted;
        if (!success)
        {
            try
            {
                success = WriteAccountData(snapshot, &save_error);
            } catch (const std::exception& exception)
            {
                save_error = "Unhandled account save exception: " + std::string(exception.what());
            } catch (...)
            {
                save_error = "Unhandled unknown account save exception";
            }
        }

        lock.lock();
        g_finished_save_generation = std::max(g_finished_save_generation, snapshot.generation);
        if (success)
        {
            g_persisted_save_generation = std::max(g_persisted_save_generation, snapshot.generation);
            g_last_save_error.clear();
            retry_delay = std::chrono::milliseconds(100);
        } else
        {
            g_last_save_error =
                "Failed to persist account generation " + std::to_string(snapshot.generation) + ": " + save_error;
        }
        g_save_condition.notify_all();
        if (!success && !g_stop_save_worker)
        {
            const auto failed_generation = snapshot.generation;
            // 临时存储失败不能永久丢弃最后一代未保存数据；较新的完整快照优先，旧重试不得覆盖。
            if (!g_pending_save || g_pending_save->generation < failed_generation)
                g_pending_save = std::move(snapshot);
            g_save_condition.wait_for(lock, retry_delay, [failed_generation]() {
                return g_stop_save_worker || !g_pending_save || g_pending_save->generation > failed_generation;
            });
            retry_delay = std::min(retry_delay * 2, std::chrono::milliseconds(2000));
        }
    }

    g_save_worker_running = false;
    g_save_condition.notify_all();
}

bool StartSaveWorker(std::uint64_t initial_generation, std::string* error)
{
    if (error) error->clear();
    {
        std::lock_guard<std::mutex> lock(g_save_mutex);
        if (g_save_worker_running || g_save_worker.joinable())
        {
            if (error) *error = "Account save worker is already running";
            return false;
        }
        g_pending_save.reset();
        g_next_save_generation = initial_generation;
        g_finished_save_generation = initial_generation;
        g_persisted_save_generation = initial_generation;
        g_flush_generation = initial_generation;
        g_last_save_error.clear();
        g_stop_save_worker = false;
        g_accept_saves = true;
        g_save_worker_running = true;
    }

    try
    {
        g_save_worker = std::thread(AccountSaveWorkerMain);
    } catch (const std::exception& exception)
    {
        std::lock_guard<std::mutex> lock(g_save_mutex);
        g_save_worker_running = false;
        g_accept_saves = false;
        if (error) *error = "Failed to start account save worker: " + std::string(exception.what());
        return false;
    }
    return true;
}

bool QueueAccountSave(std::uint64_t* generation, std::string* error)
{
    if (error) error->clear();
    if (g_account_path.empty())
    {
        if (error) *error = "Account data path is empty";
        return false;
    }

    SAccountSaveSnapshot snapshot;
    try
    {
        snapshot.path = g_account_path;
        snapshot.unique_ledger_initialized = g_unique_ledger_initialized;
        snapshot.invitations.assign(g_invitations.begin(), g_invitations.end());
        snapshot.accounts = g_snapshot_cache.Capture(g_accounts, [](const SPlayerAccount& account) {
            return !account.name.empty() && account.name.rfind("@sandbox:", 0) != 0;
        });
    } catch (const std::exception& exception)
    {
        if (error) *error = "Failed to capture account save snapshot: " + std::string(exception.what());
        return false;
    }

    std::lock_guard<std::mutex> lock(g_save_mutex);
    if (!g_accept_saves || !g_save_worker_running)
    {
        if (error) *error = "Account save worker is not running";
        return false;
    }
    if (g_next_save_generation == (std::numeric_limits<std::uint64_t>::max)())
    {
        if (error) *error = "Account save generation overflow";
        return false;
    }

    snapshot.generation = ++g_next_save_generation;
    if (generation) *generation = snapshot.generation;
    g_pending_save = std::move(snapshot);
    g_save_condition.notify_all();
    return true;
}

bool WriteAccountData(const SAccountSaveSnapshot& snapshot, std::string* error)
{
    if (error) error->clear();
    // 保存线程将快照发布到数据库。
    if (g_backend_is_mysql)
        return mysql_account_backend::PublishSnapshot(snapshot.accounts, snapshot.generation, error,
                                                       snapshot.unique_ledger_initialized, snapshot.invitations);
    if (snapshot.path.empty())
    {
        if (error) *error = "Account data path is empty";
        return false;
    }

    std::error_code filesystem_error;
    if (!snapshot.path.parent_path().empty())
        std::filesystem::create_directories(snapshot.path.parent_path(), filesystem_error);
    if (filesystem_error)
    {
        if (error) *error = "Failed to create account data directory: " + filesystem_error.message();
        return false;
    }

    std::filesystem::path temporary_path = snapshot.path;
    temporary_path += ".tmp";
    std::ofstream file(temporary_path, std::ios::binary | std::ios::trunc);
    if (!file)
    {
        if (error) *error = "Failed to write temporary account data " + temporary_path.string();
        return false;
    }

    file << "{\n  \"generation\": \"" << snapshot.generation << "\",\n  \"unique_ledger_version\": "
         << (snapshot.unique_ledger_initialized ? 1 : 0) << ",\n  \"unused_registration_invitations\": [";
    for (size_t i = 0; i < snapshot.invitations.size(); ++i)
    { if (i) file << ','; file << '\"' << snapshot.invitations[i] << '\"'; }
    file << "],\n  \"accounts\": [\n";
    size_t saved_account_count = 0;
    for (size_t i = 0; i < snapshot.accounts.size(); ++i)
    {
        const SPlayerAccount& account = *snapshot.accounts[i];
        // 沙盒临时账号不写入持久化存储。
        if (account.name.rfind("@sandbox:", 0) == 0) continue;
        if (saved_account_count++ > 0) file << ",\n";
        file << "    {\n";
        file << "      \"name\": \"" << EscapeJsonString(account.name) << "\",\n";
        file << "      \"password\": \"" << EscapeJsonString(account.password) << "\",\n";
        file << "      \"email\": \"" << EscapeJsonString(account.email) << "\",\n";
        file << "      \"email_verified\": " << (account.email_verified ? "true" : "false") << ",\n";
        file << "      \"trusted_ip\": \"" << EscapeJsonString(account.trusted_ip) << "\",\n";
        file << "      \"identity\": " << AccountIdentityJson(account) << ",\n";
        file << "      \"character\": " << CharacterStateJson(account.character) << ",\n";
        file << "      \"server_rewards\": " << CharacterRewardsJson(account.server_rewards) << ",\n";
        file << "      \"economy\": "; WriteEconomyState(file, account.economy); file << ",\n";
        file << "      \"recovery_credentials\": [";
        for (size_t index = 0; index < account.recovery_credentials.size(); ++index)
        {
            if (index) file << ", ";
            const auto& credential = account.recovery_credentials[index];
            file << "{\"device_id\":\"" << EscapeJsonString(credential.device_id)
                 << "\",\"verifier\":\"" << EscapeJsonString(credential.verifier)
                 << "\",\"expires_at\":" << credential.expires_at << "}";
        }
        file << "],\n";
        file << "      \"level\": " << std::max(1, account.level) << ",\n";
        // Numeric legacy values stay readable; large balances use decimal strings to avoid JSON double rounding.
        const auto saved_exp = std::max<std::int64_t>(0, account.exp);
        file << "      \"exp\": ";
        if (saved_exp > 9007199254740991LL) file << '"' << saved_exp << '"'; else file << saved_exp;
        file << ",\n";
        file << "      \"inventory\": ";
        WriteItemsJson(file, account.inventory);
        file << ",\n";
        file << "      \"slots\": ";
        WriteItemsJson(file, account.slots);
        file << ",\n";
        file << "      \"secondary_slots\": ";
        WriteItemsJson(file, account.secondary_slots);
        file << ",\n";
        file << "      \"unique_petals\": [";
        for (size_t index = 0; index < account.unique_petals.size(); ++index)
        {
            if (index) file << ", ";
            file << "[" << static_cast<int>(account.unique_petals[index].petal_type) << ", "
                 << account.unique_petals[index].cost << "]";
        }
        file << "],\n";
        file << "      \"talent_points\": " << std::max(0, account.talent_points) << ",\n";
        file << "      \"talents\": ";
        WriteTalentsJson(file, account.talents);
        file << ",\n";
        file << "      \"codex\": [";
        for (size_t entry_index = 0; entry_index < account.codex.size(); ++entry_index)
        {
            const SAccountCodexEntry& entry = account.codex[entry_index];
            if (entry_index > 0) file << ", ";
            file << "[" << static_cast<int>(entry.mob_type) << ", " << static_cast<int>(entry.rarity) << ", "
                 << std::max<std::uint32_t>(0, entry.count) << "]";
        }
        file << "],\n";
        file << "      \"extra\": " << (account.extra_json.empty() ? "{}" : account.extra_json) << "\n";
        file << "    }\n";
    }
    file << "  ]\n}\n";
    file.flush();
    if (!file)
    {
        if (error) *error = "Failed to flush temporary account data " + temporary_path.string();
        file.close();
        std::filesystem::remove(temporary_path, filesystem_error);
        return false;
    }
    file.close();
    if (!file)
    {
        if (error) *error = "Failed to close temporary account data " + temporary_path.string();
        std::filesystem::remove(temporary_path, filesystem_error);
        return false;
    }

#ifdef _WIN32
    if (!MoveFileExW(temporary_path.c_str(), snapshot.path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        const DWORD win32_error = GetLastError();
        if (error)
            *error = "Failed to publish account data: " + std::system_category().message(static_cast<int>(win32_error));
        std::filesystem::remove(temporary_path, filesystem_error);
        return false;
    }
#else
    std::filesystem::rename(temporary_path, snapshot.path, filesystem_error);
    if (filesystem_error)
    {
        if (error) *error = "Failed to publish account data: " + filesystem_error.message();
        std::filesystem::remove(temporary_path, filesystem_error);
        return false;
    }
#endif
    return true;
}

} // namespace account_store_detail
