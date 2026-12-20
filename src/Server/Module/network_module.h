#pragma once
#include "../Game/player.h"
// 控制面消息：等待房配置请求（0xFD）与三个服务端配置消息（0x23–0x25）。
inline constexpr std::uint8_t kRoomConfigRequestType = 0xfd;
inline constexpr std::size_t kRoomConfigHeaderSize = 3;
class CWaitingController;
struct SConfigApplyResult;
#include "../../Shared/math_types.h"
#include "../Game/systems/player_lifecycle_service.h"
#include "../Game/systems/snapshot_service.h"
#include "../server.h"
#include "module.h"
#include <SFML/Network/TcpListener.hpp>
#include <chrono>
#include <deque>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

class CGameWorld;
class CGameContext;
class CEntity;
class CPlayer;
class CAccountAuthWorker;
class CEmailVerificationService;
class CSnapshotBuildWorkerPool;
class CDevDebugService;
struct ClientAuthRequest;
struct ClientChatRequest;
struct ClientEconomyRequest;
struct ClientInputFrame;
struct ClientMobInfoRequest;
struct ClientSnapshotAck;
struct ClientTalentRequest;
struct SCraftResult;
struct ServerMessage;

class INetworkModule : public IModule, public IPlayerLifecycleNotifier, public IPlayerDirectory,
    public IChatDelivery, public IPartyDelivery, public IPlayerUpdates, public IWorldEffects, public ISceneTransitions
{
  public:
    bool DeliverParty(CPlayer& player, const SPartyState& state) override;
    struct SSnapshotTelemetry
    {
        std::uint64_t full_snapshots_queued = 0;
        std::uint64_t delta_snapshots_queued = 0;
        std::uint64_t full_snapshot_bytes = 0;
        std::uint64_t actual_snapshot_bytes = 0;
        std::uint64_t changed_entities = 0;
        std::uint64_t removed_entities = 0;
        std::uint64_t build_count = 0;
        double last_build_ms = 0.0;
        double average_build_ms = 0.0;
        double max_build_ms = 0.0;
        std::uint64_t batch_count = 0;
        double last_batch_ms = 0.0;
        double average_batch_ms = 0.0;
        double max_batch_ms = 0.0;
    };

    explicit INetworkModule(CServer& server);
    ~INetworkModule();

    bool Init() override;
    void Tick(float dt) override;
    void BeginTick(float dt);
    void EndTick(float dt);
    void ShutDown() override;
    CPlayer* FindPlayerById(uint32_t player_id) const override;
    bool AssignPlayerEntity(uint32_t player_id, CGameWorld& world, int entity_id);
    bool KickPlayer(uint32_t player_id, const std::string& reason);
    void BanPlayerIp(uint32_t player_id, float seconds);
    void BanName(const std::string& name, float seconds);
    const std::vector<std::unique_ptr<CPlayer>>& GetPlayers() const override { return m_players; }
    void ClearPlayersForRestore();
    void ResetSceneForStartMenu(CPlayer& player);
    bool InsertRestoredPlayer(std::unique_ptr<CPlayer> player);
    void FinalizePlayerRestore();
    CGameContext* GameContext() const;
    bool DeliverChat(CPlayer& player, const SChatEntry& chat) override;
    bool QueueWelcome(CPlayer& player) override;
    bool QueuePlayerState(CPlayer& player) override;
    bool QueueEnvironment(CPlayer& player);
    void QueueCodexFull(CPlayer& player);
    void QueueCodexLoot(CPlayer& player);
    void SendCodexDelta(CPlayer& player, uint8_t mob_type, uint8_t rarity, uint32_t count) override;
    void BroadcastLightningChain(CGameWorld& world, const std::vector<florrbt::Vector2f>& points,
                                 std::uint8_t style = 0) override;
    bool SendTerrainDelta(CPlayer& player, uint8_t layer, uint16_t row, uint16_t col, uint32_t gid);
    void BroadcastTerrainDelta(CGameWorld& world, uint8_t layer, uint16_t row, uint16_t col, uint32_t gid) override;
    bool SendTerrainWallRemove(CPlayer& player, florrbt::Vector2f min_pos, florrbt::Vector2f max_pos);
    void BroadcastTerrainWallRemove(CGameWorld& world, florrbt::Vector2f min_pos, florrbt::Vector2f max_pos) override;
    bool QueueOwnerStateUpdate(CPlayer& player) override;
    bool QueueInventoryUpdate(CPlayer& player) override;
    void NotifyPlayerWorldChanged(CPlayer& player) override;
    void NotifyPlayerStateChanged(CPlayer& player) override;
    void NotifyPlayerRulesChanged(CPlayer& player) override;
    const SSnapshotTelemetry& GetSnapshotTelemetry() const { return m_snapshot_telemetry; }
    bool QueueDebugTicket(CPlayer& player);
    bool QueueSkillResult(CPlayer& player, ESkillRequestResult result, uint8_t skill_index, uint8_t skill_count) override;
    bool AuthenticateRcon(CPlayer& player, const std::string& password, std::string& message);
    bool ValidateRconAuthorization(CPlayer& player);

  private:
    friend class CServerTestAccess;
    static constexpr size_t auth_queue_limit = 128;
    static constexpr size_t unauthenticated_connection_limit = 256;
    static constexpr int initial_auth_timeout_seconds = 15;
    static constexpr int auth_verification_grace_seconds = 30;
    static constexpr int auth_failure_window_seconds = 300;
    static constexpr int auth_failure_limit = 5;
    static constexpr int auth_failure_lock_seconds = 30;
    static constexpr size_t auth_failure_state_limit = 4096;
    static constexpr size_t snapshot_history_limit = 90;

    struct SPendingAuthRequest
    {
        std::uint64_t request_id = 0;
        std::uint32_t player_id = 0;
        std::string account_name;
        std::string password;
        std::string email;
        std::string recovery_device_id;
        std::string recovery_token;
        std::string invitation_code;
        bool register_mode = false;
        bool account_only = false;
    };

    struct SPendingVerifiedLogin
    {
        std::string account_name;
        std::string trusted_ip_to_commit;
        bool register_mode = false;
        std::chrono::steady_clock::time_point expires_at{};
        SAccountAuthResult authentication;
        bool account_only = false;
    };

    struct SAuthFailureState
    {
        int failures = 0;
        std::chrono::steady_clock::time_point last_failure{};
        std::chrono::steady_clock::time_point blocked_until{};
    };

    struct SSnapshotHistoryEntry
    {
        std::uint32_t snapshot_id = 0;
        std::uint64_t server_tick = 0;
        std::unordered_map<net_entity_id, ServerEntitySnap> entities;
    };

    struct SClientSnapshotState
    {
        std::optional<std::uint32_t> acked_snapshot_id;
        std::deque<SSnapshotHistoryEntry> history;
    };

    enum class EPlayerBufferResult
    {
        Continue,
        RequestedDisconnect,
        RemovePendingPlayer,
    };

    enum class EProxyHeaderResult
    {
        Resolved,
        NeedMoreData,
        Rejected,
    };

    struct SPendingConnection
    {
        sf::TcpSocket socket;
        std::string remote;
        bool proxy_pending = false;
        std::vector<std::uint8_t> received;
        std::chrono::steady_clock::time_point deadline;
    };

    void AcceptConnections();
    void ClassifyPendingConnections();
    void ProcessMessages();
    void ProcessAuthenticationResults();
    void ProcessRegistrationCommits();
    void FinishAuthentication(CPlayer&, const SAccountAuthResult&, bool account_only,
                              const std::string& trusted_ip_to_commit = {});
    void ProcessEmailDeliveryResults();
    void DispatchAuthenticationRequests();
    void CancelAuthenticationRequest(std::uint32_t player_id);
    bool IsLoginRateLimited(const CPlayer& player, const std::string& account_name);
    void RecordLoginFailure(const CPlayer& player, const std::string& account_name);
    void ClearLoginFailures(const CPlayer& player, const std::string& account_name);
    void SendSnapshots();
    void BroadcastEnvironmentIfChanged();
    void TickTimeouts(float dt);
    void TickBans(float dt);
    bool IsIpBanned(const std::string& ip) const;
    bool IsNameBanned(const std::string& name) const;
    bool FlushSendBuffer(CPlayer& player);
    void DropQueuedSnapshots(CPlayer& player);
    bool QueueMessage(CPlayer& player, const ServerMessage& msg, size_t packed_size = 0);
    void HandleInputFrame(CPlayer& player, const ClientInputFrame& frame);
    void HandleSnapshotAck(CPlayer& player, const ClientSnapshotAck& ack);
    SSnapshotHistoryEntry PrepareSnapshotForSend(CPlayer& player, ServerMessage& msg, size_t full_size,
                                                 size_t& actual_size);
    void RecordSentSnapshot(CPlayer& player, SSnapshotHistoryEntry entry);
    void RecordSnapshotBuildTime(double elapsed_ms);
    void RecordSnapshotBatchTime(double elapsed_ms);
    void RecordQueuedSnapshot(const ServerMessage& msg, size_t full_size, size_t actual_size);
    void ResetSnapshotState(CPlayer& player);
    void RetryPendingSceneSyncs();
    bool QueuePlayerBaseline(CPlayer& player, bool full_scene);
    bool QueueClientFeatures(CPlayer& player, bool force = false);
    bool QueueMobInfo(CPlayer& player, const ClientMobInfoRequest& request);
    struct SMobInfoBudget {
        SPlayerSessionRef session;
        double tokens = 8.0;
        std::chrono::steady_clock::time_point updated{};
    };
    std::unordered_map<std::uint32_t, SMobInfoBudget> m_mob_info_budgets;
    bool QueueAccountLinks(CPlayer& player);
    bool QueueAccountLinkPayload(CPlayer&, const std::string&);
    void HandleAccountLinkRequest(CPlayer&, const std::string&);
    bool QueueRoomConfigSchema(CPlayer& player, bool force = false);
    bool QueueRoomConfigState(CPlayer& player);
    bool QueueRoomConfigResult(CPlayer& player, const std::string& request_id, const SConfigApplyResult& result);
    void BroadcastRoomConfigState(CGameWorld& world);
    void HandleRoomConfigRequest(CPlayer& player, const std::string& payload);
    bool QueueDetachmentField(CPlayer& player, bool force_baseline = false);
    void UpdateDetachmentFieldViews();
    struct SDetachmentFieldPublication
    {
        std::uint64_t session_generation = 0;
        SWorldHandle world{};
        std::uint8_t plane = 0;
        std::uint32_t sequence = 0;
        std::uint64_t field_revision = 0;
        std::uint64_t next_baseline_tick = 0;
        int min_chunk_x = 0, min_chunk_y = 0, max_chunk_x = -1, max_chunk_y = -1;
        std::uint8_t background = 0;
        bool valid = false;
        std::unordered_map<std::uint32_t, std::uint64_t> chunk_revisions;
    };
    std::unordered_map<std::uint32_t, SDetachmentFieldPublication> m_detachment_field_publications;
    struct SFeaturePublication {
        SPlayerSessionRef session; SWorldHandle world; int owner = -1; std::uint64_t owner_generation = 0;
        std::vector<SClientFeature> features; std::uint32_t revision = 0;
    };
    std::unordered_map<std::uint32_t, SFeaturePublication> m_feature_states;
    struct SRoomConfigCache
    {
        SWorldHandle world{};
        // 按 schema 内容去重：控制器切换会改变字段表，revision 也会随每次提交变化。
        std::string payload;
        bool valid = false;
    };
    struct SRoomConfigLastRequest
    {
        std::string id;
        bool ok = false;
        std::vector<std::string> paths;
        std::string error;
    };
    std::unordered_map<std::uint32_t, SRoomConfigCache> m_room_config_cached;
    std::unordered_map<std::uint32_t, SRoomConfigLastRequest> m_room_config_last_request;
    bool QueueAuthResult(CPlayer& player, EAuthResultCode code, const std::string& message,
                         const SAccountAuthResult* authentication = nullptr);
    bool QueueOwnerState(CPlayer& player);
    bool QueueInventory(CPlayer& player) override;
    std::string InventoryActorScope(const CPlayer& player) const;
    bool QueueEconomyResult(CPlayer& player, const std::string& scope, const SEconomyDispatch& result);
    void HandleEconomyRequest(CPlayer& player, const ClientEconomyRequest& request);
    void ProcessEconomyReplies();
    struct SPendingEconomyReply
    {
        SPlayerSessionRef session;
        std::string scope;
        SEconomyDispatch result;
        unsigned stage = 0;
    };
    std::deque<SPendingEconomyReply> m_economy_replies;
    bool QueueChat(CPlayer& player, const SChatEntry& chat);
    EProxyHeaderResult ResolveTrustedProxyHeader(CPlayer& player);
    EPlayerBufferResult ProcessPlayerBuffer(CPlayer& player);
    EPlayerBufferResult HandleAuthRequest(CPlayer& player, const ClientAuthRequest& request);
    EPlayerBufferResult ApplyAuthentication(CPlayer& player, const std::string& account_name, bool register_mode,
                                            EAuthResultCode result_code = EAuthResultCode::Authenticated,
                                            const std::string& result_message = {},
                                            const std::string& trusted_ip_to_commit = {},
                                            const SAccountAuthResult* authentication = nullptr, bool account_only = false);
    bool RequestVerificationCode(CPlayer& player, const std::string& account_name, const std::string& email,
                                 bool registration);
    void ClearPendingEmailAuthentication(std::uint32_t player_id);
    void HandleChatRequest(CPlayer& player, const ClientChatRequest& request);
    void HandleTalentRequest(CPlayer& player, const ClientTalentRequest& request);
    CPlayer* FindReconnectablePlayer(const std::string& account_name, const CPlayer* pending_player = nullptr) const;
    void DropPlayer(size_t index, const std::string& reason);

    int GetNewPlayerId();
    void FreePlayerId(int id);
    bool InsertPlayer(std::unique_ptr<CPlayer> player);

    CServer& m_server;
    sf::TcpListener m_listener_v6;
    sf::TcpListener m_listener_v4;
    bool m_listening_v4 = false;
    bool m_listening_v6 = false;
    std::vector<std::unique_ptr<CPlayer>> m_players;
    // 只索引，所有权仍由 m_players 持有；移除会话时先撤销索引。
    std::unordered_map<std::uint32_t, CPlayer*> m_players_by_id;
    std::vector<std::unique_ptr<SPendingConnection>> m_pending_connections;
    std::unique_ptr<CDevDebugService> m_dev_debug;
    std::set<std::uint32_t> m_proxy_header_pending;
    std::unordered_map<std::uint32_t, std::chrono::steady_clock::time_point> m_auth_deadlines;
    std::set<int> m_free_player_ids;
    int m_next_player_id = 1;
    uint32_t m_snapshot_id = 0;
    float m_snapshot_timer = 0.f;
    std::unique_ptr<CAccountAuthWorker> m_auth_worker;
    std::unique_ptr<CEmailVerificationService> m_email_verification_service;
    std::unique_ptr<CSnapshotBuildWorkerPool> m_snapshot_workers;
    std::deque<SPendingAuthRequest> m_pending_auth_requests;
    struct SPendingRegistrationCommit
    {
        std::uint32_t player_id = 0;
        std::uint64_t session_generation = 0;
        SAccountAuthResult authentication;
        bool account_only = false;
        std::uint64_t save_generation = 0;
    };
    std::deque<SPendingRegistrationCommit> m_pending_registration_commits;
    std::unordered_map<std::uint32_t, std::uint64_t> m_player_auth_requests;
    std::set<std::string> m_active_auth_accounts;
    std::unordered_map<std::uint32_t, SPendingVerifiedLogin> m_pending_verified_logins;
    std::unordered_map<std::uint32_t, std::uint64_t> m_email_delivery_requests;
    std::unordered_map<std::string, SAuthFailureState> m_auth_failures;
    std::unordered_map<std::uint32_t, std::string> m_rcon_authorizations;
    std::uint64_t m_next_auth_request_id = 1;
    float m_last_environment_day_duration = 0.f;
    double m_last_environment_time_of_day = -1.0;
    CPlayerLifecycleService m_player_lifecycle_service;
    CSnapshotService m_snapshot_service;
    SSnapshotTelemetry m_snapshot_telemetry;
    double m_snapshot_build_total_ms = 0.0;
    double m_snapshot_batch_total_ms = 0.0;
    std::unordered_map<std::uint32_t, SClientSnapshotState> m_client_snapshot_states;
    struct SPendingSceneSync { std::uint64_t generation = 0; bool full_scene = true; };
    std::unordered_map<std::uint32_t, SPendingSceneSync> m_pending_scene_syncs;
    CPlayer* m_scene_build_player = nullptr;
    std::vector<std::uint8_t>* m_scene_build_buffer = nullptr;
    bool m_scene_build_failed = false;
    std::vector<std::pair<std::string, float>> m_ip_bans;
    std::vector<std::pair<std::string, float>> m_name_bans;
};
