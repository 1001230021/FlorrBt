#include "network_module_internal.h"
#include "../Game/gameworld.h"

using namespace network_module_detail;

class CAccountAuthWorker
{
  public:
    struct SJob
    {
        std::uint64_t request_id = 0;
        std::uint32_t player_id = 0;
        SAccountAuthWork work;
        bool account_only = false;
    };

    struct SCompletion
    {
        std::uint64_t request_id = 0;
        std::uint32_t player_id = 0;
        std::string account_name;
        bool register_mode = false;
        SAccountAuthResult result;
        bool account_only = false;
    };

    ~CAccountAuthWorker() { ShutDown(); }

    bool Start(std::string& error)
    {
        error.clear();
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_running || m_thread.joinable())
            {
                error = "Authentication worker is already running";
                return false;
            }
            m_jobs.clear();
            m_completions.clear();
            m_stop = false;
            m_accepting = true;
            m_running = true;
        }

        try
        {
            m_thread = std::thread(&CAccountAuthWorker::WorkerMain, this);
        } catch (const std::exception& exception)
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_accepting = false;
            m_running = false;
            error = "Failed to start authentication worker: " + std::string(exception.what());
            return false;
        }
        return true;
    }

    bool Submit(SJob job)
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (!m_accepting || !m_running) return false;
            m_jobs.push_back(std::move(job));
        }
        m_condition.notify_one();
        return true;
    }

    std::vector<SCompletion> TakeCompletions()
    {
        std::vector<SCompletion> completions;
        std::lock_guard<std::mutex> lock(m_mutex);
        completions.reserve(m_completions.size());
        while (!m_completions.empty())
        {
            completions.push_back(std::move(m_completions.front()));
            m_completions.pop_front();
        }
        return completions;
    }

    void ShutDown()
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_accepting = false;
            m_stop = true;
            m_jobs.clear();
        }
        m_condition.notify_all();
        if (m_thread.joinable()) m_thread.join();

        std::lock_guard<std::mutex> lock(m_mutex);
        m_completions.clear();
        m_running = false;
    }

  private:
    void WorkerMain()
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        while (true)
        {
            m_condition.wait(lock, [this]() { return m_stop || !m_jobs.empty(); });
            if (m_stop) break;

            SJob job = std::move(m_jobs.front());
            m_jobs.pop_front();
            lock.unlock();

            SCompletion completion;
            completion.request_id = job.request_id;
            completion.player_id = job.player_id;
            completion.account_name = job.work.account_name;
            completion.register_mode = job.work.register_mode;
            completion.account_only = job.account_only;
            try
            {
                completion.result = CAccountDataStore::ExecuteAuthentication(std::move(job.work));
            } catch (const std::exception& exception)
            {
                completion.result.error = "Authentication worker failed: " + std::string(exception.what());
            } catch (...)
            {
                completion.result.error = "Authentication worker failed";
            }

            lock.lock();
            if (!m_stop) m_completions.push_back(std::move(completion));
        }

        m_running = false;
    }

    std::mutex m_mutex;
    std::condition_variable m_condition;
    std::thread m_thread;
    std::deque<SJob> m_jobs;
    std::deque<SCompletion> m_completions;
    bool m_accepting = false;
    bool m_running = false;
    bool m_stop = false;
};

class CSnapshotBuildWorkerPool
{
  public:
    explicit CSnapshotBuildWorkerPool(size_t worker_count)
    {
        m_workers.reserve(worker_count);
        try
        {
            for (size_t i = 0; i < worker_count; ++i)
                m_workers.emplace_back(&CSnapshotBuildWorkerPool::WorkerMain, this);
        } catch (...)
        {
            ShutDown();
            throw;
        }
    }

    ~CSnapshotBuildWorkerPool() { ShutDown(); }

    size_t WorkerCount() const { return m_workers.size(); }

    void Run(size_t job_count, std::function<void(size_t)> job)
    {
        if (job_count == 0) return;
        if (m_workers.empty())
        {
            for (size_t i = 0; i < job_count; ++i)
                job(i);
            return;
        }

        std::unique_lock lock(m_mutex);
        m_job = std::move(job);
        m_job_count = job_count;
        m_next_job = 0;
        m_workers_pending = m_workers.size();
        m_exception = nullptr;
        ++m_generation;
        m_start_condition.notify_all();
        m_done_condition.wait(lock, [this]() { return m_workers_pending == 0; });
        m_job = {};
        if (m_exception) std::rethrow_exception(m_exception);
    }

  private:
    void ShutDown()
    {
        {
            std::lock_guard lock(m_mutex);
            m_stopping = true;
            ++m_generation;
        }
        m_start_condition.notify_all();
        for (std::thread& worker : m_workers)
            if (worker.joinable()) worker.join();
        m_workers.clear();
    }

    void WorkerMain()
    {
        std::unique_lock lock(m_mutex);
        std::uint64_t observed_generation = 0;
        while (true)
        {
            m_start_condition.wait(lock,
                                   [this, &observed_generation]() {
                                       return m_stopping || m_generation != observed_generation;
                                   });
            if (m_stopping) return;
            observed_generation = m_generation;

            while (m_next_job < m_job_count)
            {
                const size_t job_index = m_next_job++;
                const auto job = m_job;
                lock.unlock();
                try
                {
                    job(job_index);
                } catch (...)
                {
                    lock.lock();
                    if (!m_exception) m_exception = std::current_exception();
                    continue;
                }
                lock.lock();
            }

            if (--m_workers_pending == 0) m_done_condition.notify_one();
        }
    }

    std::mutex m_mutex;
    std::condition_variable m_start_condition;
    std::condition_variable m_done_condition;
    std::vector<std::thread> m_workers;
    std::function<void(size_t)> m_job;
    std::exception_ptr m_exception;
    size_t m_job_count = 0;
    size_t m_next_job = 0;
    size_t m_workers_pending = 0;
    std::uint64_t m_generation = 0;
    bool m_stopping = false;
};

INetworkModule::INetworkModule(CServer& server)
    : m_server(server), m_dev_debug(std::make_unique<CDevDebugService>(server)) {}

INetworkModule::~INetworkModule() = default;

bool INetworkModule::QueueDebugTicket(CPlayer& player)
{
    if (!ValidateRconAuthorization(player)) return false;
    ServerMessage message;
    message.type = ServerMessage::Type::DebugTicket;
    message.debug_ticket = m_dev_debug->IssueTicket(player);
    return !message.debug_ticket.empty() && QueueMessage(player, message);
}

bool INetworkModule::QueueSkillResult(CPlayer& player, ESkillRequestResult result, uint8_t skill_index,
                                      uint8_t skill_count)
{
    if (!player.IsConnected() || !player.IsAuthenticated()) return false;

    ServerMessage message;
    message.type = ServerMessage::Type::SkillResult;
    message.skill_result = result;
    message.skill_index = skill_index;
    message.skill_count = skill_count;
    return QueueMessage(player, message);
}

bool INetworkModule::AuthenticateRcon(CPlayer& player, const std::string& password, std::string& message)
{
    // 该前缀不可能是合法账号名，普通登录不能清除 RCON 的暴力尝试封锁。
    const std::string throttle_key(max_auth_name_size + 1, '\0');
    if (!player.IsAuthenticated() || !player.IsConnected() || game_config::rcon_password.empty())
    { message = "RCON is unavailable."; return false; }
    if (IsLoginRateLimited(player, throttle_key))
    { message = "Too many RCON attempts; try again later."; return false; }
    if (password != game_config::rcon_password)
    {
        RecordLoginFailure(player, throttle_key);
        message = "RCON authorization failed."; return false;
    }
    ClearLoginFailures(player, throttle_key); player.SetRconAuthorized(true);
    m_rcon_authorizations.insert_or_assign(player.GetId(), game_config::rcon_password);
    message = "RCON authorized."; return true;
}

bool INetworkModule::ValidateRconAuthorization(CPlayer& player)
{
    const auto auth = m_rcon_authorizations.find(player.GetId());
    if (player.IsConnected() && player.IsAuthenticated() && player.IsRconAuthorized() &&
        auth != m_rcon_authorizations.end() && !game_config::rcon_password.empty() &&
        auth->second == game_config::rcon_password) return true;
    player.SetRconAuthorized(false);
    if (auth != m_rcon_authorizations.end()) m_rcon_authorizations.erase(auth);
    return false;
}

bool INetworkModule::Init()
{
    int port = game_config::port;
    if (m_listener_v6.listen(port, sf::IpAddress::AnyV6) == sf::Socket::Status::Done)
    {
        m_listener_v6.setBlocking(false);
        m_listening_v6 = true;
        LOG_INFO("network", "Listening on IPv6 port " + std::to_string(port));
    } else
    {
        LOG_WARN("network", "IPv6 listen failed on port " + std::to_string(port));
    }

    if (m_listener_v4.listen(port, sf::IpAddress::AnyV4) == sf::Socket::Status::Done)
    {
        m_listener_v4.setBlocking(false);
        m_listening_v4 = true;
        LOG_INFO("network", "Listening on IPv4 port " + std::to_string(port));
    } else
    {
        LOG_WARN("network", "IPv4 listen failed on port " + std::to_string(port));
    }

    if (!m_listening_v4 && !m_listening_v6)
    {
        LOG_FATAL("network", "Failed to listen on port " + std::to_string(port));
        return false;
    }

    m_auth_worker = std::make_unique<CAccountAuthWorker>();
    std::string auth_error;
    if (!m_auth_worker->Start(auth_error))
    {
        m_listener_v6.close();
        m_listener_v4.close();
        m_listening_v4 = false;
        m_listening_v6 = false;
        LOG_FATAL("network", auth_error);
        return false;
    }
    LOG_INFO("network", "Authentication worker started");

    m_email_verification_service = std::make_unique<CEmailVerificationService>();
    std::string email_error;
    if (!m_email_verification_service->Start(email_error))
    {
        m_auth_worker->ShutDown();
        m_listener_v6.close();
        m_listener_v4.close();
        m_listening_v4 = false;
        m_listening_v6 = false;
        LOG_FATAL("email", email_error.empty() ? "Failed to start email verification service" : email_error);
        return false;
    }
    LOG_INFO("email", "Email verification worker started");

    if (game_config::network_parallel_snapshot_build)
    {
        const size_t world_count = m_server.GetWorlds().size();
        const size_t hardware_threads = std::max(1u, std::thread::hardware_concurrency());
        const size_t automatic_workers = std::min(world_count, std::max<size_t>(1, hardware_threads - 1));
        const size_t configured_workers = game_config::network_snapshot_worker_count;
        const size_t worker_count = std::min(world_count, configured_workers > 0 ? configured_workers
                                                                                : automatic_workers);
        if (worker_count > 1)
        {
            try
            {
                m_snapshot_workers = std::make_unique<CSnapshotBuildWorkerPool>(worker_count);
                LOG_INFO("network", "Snapshot builder started with " + std::to_string(worker_count) + " workers");
            } catch (const std::exception& exception)
            {
                m_snapshot_workers.reset();
                LOG_WARN("network", "Parallel snapshot builder unavailable: " + std::string(exception.what()));
            }
        }
    }
    return true;
}

void INetworkModule::Tick(float dt)
{
    BeginTick(dt);
    EndTick(dt);
}

void INetworkModule::BeginTick(float dt)
{
    for (const auto& player : m_players)
        if (player && player->IsRconAuthorized()) ValidateRconAuthorization(*player);
    ProcessEmailDeliveryResults();
    ProcessAuthenticationResults();
    ProcessRegistrationCommits();
    PublishCommittedConsoleOutput();
    m_server.AccountLinks().Tick(*this, [this](CPlayer& target, const std::string& data) { return QueueAccountLinkPayload(target, data); });
    AcceptConnections();
    ClassifyPendingConnections();
    ProcessMessages();
    RetryPendingSceneSyncs();
    m_dev_debug->Tick(dt);
    DispatchAuthenticationRequests();
}

void INetworkModule::EndTick(float dt)
{
    ProcessEconomyReplies();
    for (const auto& player : m_players) if (player && player->IsAuthenticated() && player->GetEntity()) QueueClientFeatures(*player);
    m_server.PublishCommittedPetalReports();
    BroadcastEnvironmentIfChanged();
    if (CGameWorld* main = m_server.GetMainWorld())
        m_player_lifecycle_service.RespawnDeadControlledEntities(m_players, *main, *this);
    m_player_lifecycle_service.ProcessDropPickups(m_players, *this);
    UpdateDetachmentFieldViews();
    TickBans(dt);
    const float snapshot_interval = game_config::network_snapshot_interval;
    if (!std::isfinite(snapshot_interval) || snapshot_interval <= 0.f)
    {
        m_snapshot_timer = 0.f;
        SendSnapshots();
    }
    else
    {
        m_snapshot_timer += std::max(0.f, dt);
        if (m_snapshot_timer >= snapshot_interval)
        {
            m_snapshot_timer = std::fmod(m_snapshot_timer, snapshot_interval);
            SendSnapshots();
        }
    }
    TickTimeouts(dt);
}

void INetworkModule::SendSnapshots()
{
    // 快照线程读取队伍视图前，先在游戏线程维护成员关系。
    m_server.Extensions().RefreshAllWorlds();
    struct SSnapshotBuildItem
    {
        CPlayer* player = nullptr;
        CSnapshotService::SBuildResult snapshot;
        double build_ms = 0.0;
        bool built = false;
    };
    struct SSnapshotWorldGroup
    {
        CGameWorld* world = nullptr;
        std::vector<size_t> item_indices;
    };

    std::vector<SSnapshotBuildItem> build_items;
    std::vector<SSnapshotWorldGroup> world_groups;
    build_items.reserve(m_players.size());
    world_groups.reserve(m_server.GetWorlds().size());

    for (auto& player_ptr : m_players)
    {
        CPlayer* player = player_ptr.get();
        if (!player || !player->IsConnected() || !player->IsAuthenticated()) continue;

        CEntity* owner = player->GetEntity();
        if (m_pending_scene_syncs.contains(player->GetId())) continue;
        if (!owner)
        {
            if (player->HasOwnedEntity() && !player->m_logged_missing_entity)
            {
                LOG_WARN("network", "Player " + std::to_string(player->GetId()) + " has no living owner entity");
                player->m_logged_missing_entity = true;
            }
            continue;
        }
        player->m_logged_missing_entity = false;

        auto* owner_mob = dynamic_cast<CMobBase*>(owner);
        if (!owner_mob || !owner_mob->GetFinalStats()) continue;

        DropQueuedSnapshots(*player);
        if (PendingSendBytes(*player) > SnapshotBacklogSkipBytes())
        {
            if ((m_snapshot_id % std::max(1, game_config::network_snapshot_backlog_log_interval)) == 0)
            {
                LOG_WARN("network", "Skipping snapshot for player " + std::to_string(player->GetId()) +
                                        " because output backlog is " + std::to_string(PendingSendBytes(*player)) +
                                        " bytes");
            }
            if (!FlushSendBuffer(*player))
            {
                LOG_INFO("network",
                         "Player " + std::to_string(player->GetId()) + " disconnected while flushing backlog");
                player->DetachSocket();
            }
            continue;
        }

        CGameWorld* world = owner->GameWorld();
        if (!world || world->IsRecovering()) continue;
        const size_t item_index = build_items.size();
        build_items.push_back({ player });
        auto group = std::find_if(world_groups.begin(), world_groups.end(),
                                  [world](const SSnapshotWorldGroup& candidate) {
                                      return candidate.world == world;
                                  });
        if (group == world_groups.end())
        {
            world_groups.push_back({ world, {} });
            group = std::prev(world_groups.end());
        }
        group->item_indices.push_back(item_index);
    }

    const auto batch_started = std::chrono::steady_clock::now();
    auto build_group = [this, &build_items, &world_groups](size_t group_index) {
        SSnapshotWorldGroup& group = world_groups[group_index];
        CSnapshotService::CBuildBatch batch;
        for (size_t item_index : group.item_indices)
        {
            SSnapshotBuildItem& item = build_items[item_index];
            const auto build_started = std::chrono::steady_clock::now();
            item.built = item.player && m_snapshot_service.BuildSnapshot(*item.player, m_snapshot_id, item.snapshot, batch);
            item.build_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - build_started)
                                .count();
            if (item.built) item.snapshot.message.server_tick = m_server.GetTick();
        }
    };
    if (m_snapshot_workers && world_groups.size() > 1)
        m_snapshot_workers->Run(world_groups.size(), build_group);
    else
        for (size_t i = 0; i < world_groups.size(); ++i)
            build_group(i);
    RecordSnapshotBatchTime(
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - batch_started).count());

    for (SSnapshotBuildItem& item : build_items)
    {
        CPlayer* player = item.player;
        if (!player || !item.built) continue;
        RecordSnapshotBuildTime(item.build_ms);
        CSnapshotService::SBuildResult& snapshot = item.snapshot;
        const size_t full_snapshot_size = snapshot.packed_size;
        size_t actual_snapshot_size = full_snapshot_size;
        // 天气强度由主线程在快照任务结束后写入每次快照。
        if (const IWeatherDiurnalView* system = m_server.Extensions().Globals().Find<IWeatherDiurnalView>())
        {
            const SWeatherDiurnalClientState environment = system->GetClientState();
            for (std::size_t index = 0; index < server_environment_weather_count; ++index)
            {
                const float intensity =
                    index < static_cast<std::size_t>(EWeatherType::Count)
                        ? environment.weather_intensity[index]
                        : 0.f;
                snapshot.message.weather_intensity[index] =
                    static_cast<std::uint8_t>(std::llround(std::clamp(intensity, 0.f, 1.f) * 255.f));
            }
            const SWeatherDiurnalSnapshot environment_snapshot = system->GetWeatherDiurnalSnapshot();
            snapshot.message.wind_direction = static_cast<std::uint8_t>(std::llround(
                std::clamp(environment_snapshot.meteorology.wind_direction_degrees / 360.f, 0.f, 1.f) * 255.f));
            snapshot.message.wind_speed = static_cast<std::uint8_t>(std::llround(
                std::clamp(environment_snapshot.meteorology.wind_speed / 20.f, 0.f, 1.f) * 255.f));
        }
        SSnapshotHistoryEntry history_entry =
            PrepareSnapshotForSend(*player, snapshot.message, full_snapshot_size, actual_snapshot_size);

        if (!QueueMessage(*player, snapshot.message, actual_snapshot_size))
        {
            LOG_WARN("network", "Failed to queue snapshot for player " + std::to_string(player->GetId()) + " (" +
                                    std::to_string(snapshot.message.entities.size()) + " entities, " +
                                    std::to_string(actual_snapshot_size) +
                                    " bytes, backlog " + std::to_string(PendingSendBytes(*player)) + " bytes)");
        } else
        {
            RecordQueuedSnapshot(snapshot.message, full_snapshot_size, actual_snapshot_size);
            RecordSentSnapshot(*player, std::move(history_entry));
            // 任务汇合后在游戏线程排队反馈，工作线程不发送网络消息或修改共享状态。
            if (CEntity* owner = player->GetEntity(); owner && owner->GameWorld())
            {
                ServerMessage feedback;
                feedback.type = ServerMessage::Type::CombatFeedback;
                const float range = snapshot.message.view_radius.value_or(0.f);
                for (const auto& hit : owner->GameWorld()->GetCombatFeedback())
                {
                    if (feedback.combat_hits.size() >= ServerMessage::combat_hit_limit) break;
                    if (hit.world_plane != static_cast<uint8_t>(owner->Plane())) continue;
                    if (DistanceSq(owner->Pos(), hit.pos) <= (range + hit.radius) * (range + hit.radius))
                        feedback.combat_hits.push_back(hit);
                }
                if (!feedback.combat_hits.empty()) QueueMessage(*player, feedback);
            }
        }
        if (!FlushSendBuffer(*player))
        {
            LOG_INFO("network", "Player " + std::to_string(player->GetId()) + " disconnected while flushing snapshot");
            player->DetachSocket();
        }
    }
    // UINT32_MAX 保留为全量快照标记；有效 ID 从 UINT32_MAX - 1 直接回绕到零。
    do
    {
        ++m_snapshot_id;
    } while (m_snapshot_id == full_snapshot_base_id);
    for (const auto& world : m_server.GetWorlds()) if (world) world->ClearCombatFeedback();
}

void INetworkModule::ShutDown()
{
    for (const auto& player : m_players)
        if (player) CCharacterService::SaveLocation(*player);
    m_pending_scene_syncs.clear();
    m_rcon_authorizations.clear();
    if (m_dev_debug) m_dev_debug->Reset();
    m_pending_connections.clear();
    m_snapshot_workers.reset();
    m_listener_v6.close();
    m_listener_v4.close();
    m_listening_v4 = false;
    m_listening_v6 = false;
    m_pending_auth_requests.clear();
    m_pending_registration_commits.clear();
    m_player_auth_requests.clear();
    m_active_auth_accounts.clear();
    m_pending_verified_logins.clear();
    m_email_delivery_requests.clear();
    m_proxy_header_pending.clear();
    m_auth_deadlines.clear();
    m_auth_failures.clear();
    if (m_email_verification_service) m_email_verification_service->ShutDown();
    if (m_auth_worker) m_auth_worker->ShutDown();
    m_players_by_id.clear();
    m_players.clear();
    m_client_snapshot_states.clear();
    LOG_INFO("network", "Shut down");
}

void INetworkModule::AcceptConnections()
{
    auto accept_from = [this](sf::TcpListener& listener) {
        sf::TcpSocket new_socket;
        if (listener.accept(new_socket) != sf::Socket::Status::Done) return;

        auto remote = new_socket.getRemoteAddress();
        std::string remote_address = remote ? remote->toString() : "";
        if (IsIpBanned(remote_address))
        {
            LOG_INFO("network", "Rejected banned IP: " + remote_address);
            new_socket.disconnect();
            return;
        }
        if (m_auth_deadlines.size() + m_pending_connections.size() >= unauthenticated_connection_limit)
        {
            LOG_WARN("network", "Rejected connection: unauthenticated connection limit reached");
            new_socket.disconnect();
            return;
        }

        new_socket.setBlocking(false);

        auto pending = std::make_unique<SPendingConnection>();
        pending->socket = std::move(new_socket);
        pending->remote = remote_address;
        pending->proxy_pending = IsLoopbackAddress(remote_address);
        pending->deadline = std::chrono::steady_clock::now() + std::chrono::seconds(initial_auth_timeout_seconds);
        m_pending_connections.push_back(std::move(pending));
    };

    if (m_listening_v4) accept_from(m_listener_v4);
    if (m_listening_v6) accept_from(m_listener_v6);
}

void INetworkModule::ClassifyPendingConnections()
{
    std::array<std::uint8_t, 4096> chunk{};
    for (std::size_t index = 0; index < m_pending_connections.size();)
    {
        auto& pending = *m_pending_connections[index];
        bool reject = std::chrono::steady_clock::now() > pending.deadline;
        std::size_t received = 0;
        const auto status = pending.socket.receive(chunk.data(), chunk.size(), received);
        reject = reject || status == sf::Socket::Status::Disconnected || status == sf::Socket::Status::Error;
        if (received) pending.received.insert(pending.received.end(), chunk.begin(), chunk.begin() + received);
        reject = reject || pending.received.size() > dev_debug::request_limit + proxy_v1_max_header_size;
        auto& bytes = pending.received;
        if (!reject && pending.proxy_pending && !bytes.empty())
        {
            const auto compared = std::min(bytes.size(), proxy_v1_prefix.size());
            if (!std::equal(bytes.begin(), bytes.begin() + compared, proxy_v1_prefix.begin())) pending.proxy_pending = false;
            else if (bytes.size() >= proxy_v1_prefix.size())
            {
                static constexpr std::array<std::uint8_t, 2> terminator{ '\r', '\n' };
                const auto end = std::search(bytes.begin(), bytes.end(), terminator.begin(), terminator.end());
                if (end == bytes.end()) reject = bytes.size() > proxy_v1_max_header_size;
                else
                {
                    const auto size = static_cast<std::size_t>(end - bytes.begin()) + 2;
                    std::string source;
                    reject = size > proxy_v1_max_header_size ||
                        !ParseProxyV1Header(std::string_view(reinterpret_cast<const char*>(bytes.data()), size - 2), source) ||
                        IsIpBanned(source);
                    if (!reject)
                    {
                        pending.remote = std::move(source); pending.proxy_pending = false;
                        bytes.erase(bytes.begin(), bytes.begin() + size);
                    }
                }
            }
        }
        if (!reject && (pending.proxy_pending || bytes.empty())) { ++index; continue; }
        if (!reject && bytes.front() == dev_debug::magic)
        {
            std::size_t payload_size = 0;
            const auto frame = dev_debug::ReadFrameSize(bytes.data(), bytes.size(), dev_debug::hello_limit, payload_size);
            if (frame == dev_debug::FrameStatus::Incomplete) { ++index; continue; }
            if (frame == dev_debug::FrameStatus::Ready)
                m_dev_debug->Accept(std::move(pending.socket), std::move(pending.remote), std::move(bytes));
        }
        else if (!reject && bytes.size() <= game_config::network_max_receive_buffer_size)
        {
            const int id = GetNewPlayerId();
            if (id > 0)
            {
                auto player = std::make_unique<CPlayer>(std::move(pending.socket), id, "Pending" + std::to_string(id));
                player->SetRemoteAddress(pending.remote); player->m_receive_buffer = std::move(bytes);
                m_auth_deadlines.insert_or_assign(static_cast<std::uint32_t>(id), pending.deadline);
                if (!InsertPlayer(std::move(player))) throw std::logic_error("Duplicate allocated player ID");
                LOG_INFO("network", "Game connection pending auth ID: " + std::to_string(id));
            }
            else LOG_WARN("network", "Rejecting game connection: player IDs exhausted");
        }
        m_pending_connections.erase(m_pending_connections.begin() + index);
    }
}

void INetworkModule::ProcessMessages()
{
    std::vector<uint8_t> buffer(game_config::network_receive_chunk_size);

    for (size_t i = 0; i < m_players.size();)
    {
        auto& player = m_players[i];
        if (!player->IsConnected())
        {
            ++i;
            continue;
        }

        bool disconnected = !FlushSendBuffer(*player);
        if (disconnected)
        {
            LOG_INFO("network", "Player " + std::to_string(player->GetId()) + " disconnected while sending");
            if (!player->IsAuthenticated())
            {
                DropPlayer(i, "unauthenticated connection lost while sending");
                continue;
            }
            player->DetachSocket();
            ++i;
            continue;
        }

        size_t received = 0;
        auto status = player->GetSocket().receive(buffer.data(), buffer.size(), received);

        if ((status == sf::Socket::Status::Done && received > 0) ||
            (status == sf::Socket::Status::NotReady && !player->m_receive_buffer.empty()))
        {
            player->m_receive_buffer.insert(player->m_receive_buffer.end(), buffer.begin(), buffer.begin() + received);
            if (player->m_receive_buffer.size() > game_config::network_max_receive_buffer_size)
            {
                LOG_WARN("network", "Player " + std::to_string(player->GetId()) + " input buffer overflow");
                DropPlayer(i, "input buffer overflow");
                continue;
            }
            EPlayerBufferResult result = ProcessPlayerBuffer(*player);
            if (result == EPlayerBufferResult::RequestedDisconnect)
            {
                LOG_INFO("network", "Player " + std::to_string(player->GetId()) + " requested disconnect");
                DropPlayer(i, "requested disconnect");
                continue;
            }
            if (result == EPlayerBufferResult::RemovePendingPlayer)
            {
                DropPlayer(i, "reconnected through account");
                continue;
            }
            ++i;
        } else if (status == sf::Socket::Status::Disconnected)
        {
            LOG_INFO("network", "Player " + std::to_string(player->GetId()) + " disconnected");
            if (!player->IsAuthenticated())
            {
                DropPlayer(i, "unauthenticated connection closed");
                continue;
            }
            player->DetachSocket();
            ++i;
        } else
        {
            ++i;
        }
    }
}

void INetworkModule::ProcessAuthenticationResults()
{
    if (!m_auth_worker) return;

    for (CAccountAuthWorker::SCompletion& completion : m_auth_worker->TakeCompletions())
    {
        m_active_auth_accounts.erase(completion.account_name);

        auto pending = m_player_auth_requests.find(completion.player_id);
        if (pending == m_player_auth_requests.end() || pending->second != completion.request_id) continue;
        m_player_auth_requests.erase(pending);

        CPlayer* player = FindPlayerById(completion.player_id);
        if (!player || !player->IsConnected() || player->IsAuthenticated()) continue;
        if (IsNameBanned(completion.account_name))
        {
            QueueAuthResult(*player, EAuthResultCode::Failed, "Name is banned");
            continue;
        }

        if (!completion.result.success)
        {
            if (!completion.register_mode) RecordLoginFailure(*player, completion.account_name);
            QueueAuthResult(*player, EAuthResultCode::Failed,
                            completion.result.error.empty() ? "Auth failed" : completion.result.error);
            continue;
        }

        std::string commit_error;
        std::string trusted_ip_to_commit;
        if (completion.register_mode)
        {
            // Allocate the reply node before the account/code mutation. A lost
            // socket does not roll back a registration that has committed.
            m_pending_registration_commits.push_back({player->GetId(), player->SessionGeneration(),
                completion.result, completion.account_only, 0});
            if (!CAccountDataStore::CommitRegistration(completion.result, &commit_error))
            {
                m_pending_registration_commits.pop_back();
                RecordLoginFailure(*player, "@registration");
                QueueAuthResult(*player, EAuthResultCode::Failed,
                                commit_error.empty() ? "Auth failed" : commit_error);
                continue;
            }
            m_pending_registration_commits.back().save_generation = CAccountDataStore::CurrentSaveFence();
            ClearLoginFailures(*player, "@registration");
            continue;
        } else
        {
            if (!CAccountDataStore::CommitLogin(completion.result, &commit_error))
            {
                RecordLoginFailure(*player, completion.account_name);
                QueueAuthResult(*player, EAuthResultCode::Failed,
                                commit_error.empty() ? "Auth failed" : commit_error);
                continue;
            }
            ClearLoginFailures(*player, completion.account_name);
            if (completion.result.password_verified) trusted_ip_to_commit = completion.result.client_ip;
        }

        if (!commit_error.empty()) LOG_WARN("account", commit_error);
        FinishAuthentication(*player, completion.result, completion.account_only, trusted_ip_to_commit);
    }
}

void INetworkModule::ProcessRegistrationCommits()
{
    auto pending = std::move(m_pending_registration_commits);
    m_pending_registration_commits.clear();
    for (auto& registration : pending)
    {
        auto* player = FindPlayerById(registration.player_id);
        if (!player || player->SessionGeneration() != registration.session_generation ||
            !player->IsConnected() || player->IsAuthenticated()) continue;
        if (!CAccountDataStore::IsSaveCommitted(registration.save_generation))
        { m_pending_registration_commits.push_back(std::move(registration)); continue; }
        // The invitation lives only in the pending request, never in the account.
        registration.authentication.invitation_code.clear();
        FinishAuthentication(*player, registration.authentication, registration.account_only);
    }
}

void INetworkModule::FinishAuthentication(CPlayer& player, const SAccountAuthResult& authentication,
                                          bool account_only, const std::string& trusted_ip_to_commit)
{
    if (game_config::IsEmailBindingRequired() && authentication.email_verification_required)
    {
        ClearPendingEmailAuthentication(player.GetId());
        const auto expires_at = std::chrono::steady_clock::now() +
            std::chrono::seconds(std::max(1, game_config::email_verification_ttl_seconds));
        m_pending_verified_logins.insert_or_assign(player.GetId(), SPendingVerifiedLogin{
            authentication.account_name, trusted_ip_to_commit, authentication.register_mode,
            expires_at, authentication, account_only});
        m_auth_deadlines.insert_or_assign(player.GetId(), expires_at + std::chrono::seconds(auth_verification_grace_seconds));
        QueueAuthResult(player, EAuthResultCode::EmailBindingRequired,
            authentication.email.empty() ? "Bind and verify an email address" : "Verify the bound email address");
        return;
    }
    ClearPendingEmailAuthentication(player.GetId());
    const auto result = ApplyAuthentication(player, authentication.account_name, authentication.register_mode,
        EAuthResultCode::Authenticated, {}, trusted_ip_to_commit, &authentication, account_only);
    if (result == EPlayerBufferResult::Continue) return;
    for (size_t i = 0; i < m_players.size(); ++i)
        if (m_players[i].get() == &player)
        {
            DropPlayer(i, result == EPlayerBufferResult::RemovePendingPlayer
                ? "reconnected through account" : "disconnected after authentication");
            break;
        }
}

void INetworkModule::DispatchAuthenticationRequests()
{
    for (auto request = m_pending_auth_requests.begin(); request != m_pending_auth_requests.end();)
    {
        auto pending = m_player_auth_requests.find(request->player_id);
        CPlayer* player = FindPlayerById(request->player_id);
        if (pending == m_player_auth_requests.end() || pending->second != request->request_id || !player ||
            !player->IsConnected() || player->IsAuthenticated())
        {
            if (pending != m_player_auth_requests.end() && pending->second == request->request_id)
                m_player_auth_requests.erase(pending);
            request = m_pending_auth_requests.erase(request);
            continue;
        }

        if (m_active_auth_accounts.contains(request->account_name))
        {
            ++request;
            continue;
        }
        if (IsNameBanned(request->account_name))
        {
            QueueAuthResult(*player, EAuthResultCode::Failed, "Name is banned");
            m_player_auth_requests.erase(pending);
            request = m_pending_auth_requests.erase(request);
            continue;
        }

        SAccountAuthWork work;
        std::string error;
        if (!CAccountDataStore::PrepareAuthentication(request->account_name, request->password, request->email,
                                                       player->GetRemoteAddress(), request->register_mode, work,
                                                       &error, request->recovery_device_id, request->recovery_token, request->invitation_code))
        {
            if (!request->register_mode) RecordLoginFailure(*player, request->account_name);
            QueueAuthResult(*player, EAuthResultCode::Failed, error.empty() ? "Auth failed" : error);
            m_player_auth_requests.erase(pending);
            request = m_pending_auth_requests.erase(request);
            continue;
        }

        const std::string account_name = request->account_name;
        m_active_auth_accounts.insert(account_name);
        CAccountAuthWorker::SJob job;
        job.request_id = request->request_id;
        job.player_id = request->player_id;
        job.work = std::move(work);
        job.account_only = request->account_only;
        if (!m_auth_worker || !m_auth_worker->Submit(std::move(job)))
        {
            m_active_auth_accounts.erase(account_name);
            QueueAuthResult(*player, EAuthResultCode::Failed, "Authentication service is unavailable");
            m_player_auth_requests.erase(pending);
        }
        request = m_pending_auth_requests.erase(request);
    }
}
