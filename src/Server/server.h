#pragma once
#include "../Engine/console.h"
#include "../Shared/network_msg.h"
#include "../Shared/petal_type.h"
#include "../Shared/rarity.h"
#include "Game/game_services.h"
#include "Game/systems/frame_time.h"
#include "Game/extensions/extension_runtime.h"
#include "Game/extensions/extension_services.h"
#include "Module/module.h"
#include "../Shared/math_types.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class CGameWorld;
class CGameContext;
class INetworkModule;
class IWorldModule;
class IServerDataStore;
class IUniquePetalRegistry;
class CReportReviewService;
class CAccountLinkService;

class CServer : public IGameEventSink, public IGameWorldResolver, public IUniquePetalAccess
{
  public:
    using TTitanForgeCooldowns = std::array<float, static_cast<std::size_t>(kPetalIdCapacity)>;
    using TTitanForgeDeadlines = std::array<std::int64_t, static_cast<std::size_t>(kPetalIdCapacity)>;

    static constexpr int hot_reload_exit_code = 42;
    static constexpr int restore_failed_exit_code = 43;

    struct SPerformanceTelemetry
    {
        double target_tps = 0.0;
        double actual_tps = 0.0;
        double sample_seconds = 0.0;
        double last_tick_ms = 0.0;
        double average_tick_ms = 0.0;
        double max_tick_ms = 0.0;
        double p95_tick_ms = 0.0;
        double p99_tick_ms = 0.0;
        double max_schedule_lag_ms = 0.0;
        std::uint64_t ticks_in_sample = 0;
        std::uint64_t overruns_in_sample = 0;
        std::uint64_t slow_ticks_in_sample = 0;
        std::uint64_t catch_up_ticks_in_sample = 0;
        std::uint64_t dropped_ticks_in_sample = 0;
        std::uint64_t total_overruns = 0;
        std::uint64_t total_catch_up_ticks = 0;
        std::uint64_t total_dropped_ticks = 0;
        std::size_t world_count = 0;
        std::size_t player_count = 0;
        std::size_t entity_count = 0;
        std::size_t active_entity_count = 0;
    };

    static CServer* GetInstance() { return s_p_instance; }
    CServer();
    ~CServer();

    bool Init();
    void Run();
    void ShutDown();
    void RequestStop() { m_running = false; }
    void RequestHotReload(std::string candidate = {});
    void SetRestoreSnapshotPath(std::filesystem::path path) { m_restore_snapshot_path = std::move(path); }
    void SetReadyFilePath(std::filesystem::path path) { m_ready_file_path = std::move(path); }
    bool IsRunning() const { return m_running; }
    int GetExitCode() const { return m_exit_code; }
    std::uint64_t GetTick() const override { return m_tick; }
    const std::string& RuntimeIdentity() const { return m_runtime_identity; }
    float GetFixedDtSeconds() const { return m_fixed_dt_seconds; }
    const SFrameTime& GetFrameTime() const { return m_frame_time; }
    bool HasFrameTime() const { return m_frame_time.valid; }
    const SPerformanceTelemetry& GetPerformanceTelemetry() const { return m_performance_telemetry; }
    void SetTickForRestore(std::uint64_t tick) { m_tick = tick; }
    CConsole& GetConsole() { return m_console; }
    CGameWorld* GetMainWorld() const override;
    bool IsPersistentPublicWorld(const CGameWorld&) const override;
    CGameWorld* FindWorldById(std::uint32_t world_id) const override;
    bool DeferWorldTransfer(const SDeferredWorldTransfer&) override;
    bool EnterMountedWorld(CPlayer&, const SEntityHandle&) override;
    bool RequestCloseMountedWorld(SWorldHandle child, bool completed = true) override;
    bool HasMountedWorldForEntrance(const SEntityHandle&) const override;
    CGameWorld* AffiliationWorld(CGameWorld&) const override;
    std::vector<CGameWorld*> GetWorlds() const override;
    CGameWorld* CreateRoomGameWorld(int room_code) override;
    bool FinishRoomGame(CGameWorld&) override;
    IWorldModule* GetWorldModule() const { return m_p_world_module; }
    std::vector<CGameWorld*> FindWorldsByMapName(const std::string& map_name) const override;
    CGameWorld* FindRandomWorldByMapName(const std::string& map_name) const;
    INetworkModule* GetNetworkModule() const { return m_p_network_module; }
    IServerDataStore* GetDataStore() const { return m_p_data_store.get(); }
    IUniquePetalRegistry* GetUniquePetalRegistry() const;
    bool IsUniquePetalOwned(EPetalType type) const override;
    bool ClaimUniquePetal(CPlayer&, EPetalType type) override;
    CExtensionRuntime& Extensions() const { return *m_extensions; }
    CAccountLinkService& AccountLinks() const { return *m_account_links; }
    CReportReviewService& Reports() const { return *m_reports; }
    bool CanTitanForgePetal(EPetalType type) const;
    void StartTitanForgeCooldown(EPetalType type);
    const TTitanForgeCooldowns& GetTitanForgeCooldowns() const { return m_titan_forge_cooldowns; }
    const TTitanForgeDeadlines& GetTitanForgeDeadlines() const { return m_titan_forge_deadlines; }
    void RestoreTitanForgeCooldowns(TTitanForgeCooldowns cooldowns);
    void RestoreTitanForgeDeadlines(TTitanForgeDeadlines deadlines);
    void MergeLegacyTitanForgeCooldownForRestore(float cooldown);
    CGameContext* GameContext() const { return m_p_game_context.get(); }
    static bool MeetsPetalReportRarity(ERarity rarity, int min_rarity);
    bool ShouldReportRarity(ERarity rarity, int minimum_rarity) const override;
    bool ReportMob(std::string_view action, ERarity rarity, std::string_view mob_name) override;
    bool ReportPetal(std::string_view action, ERarity rarity, std::string_view petal_name, std::string_view player_name) override;
    bool ReportMobSpawn(CGameWorld& source_world, std::string_view action, ERarity rarity,
                        std::string_view mob_name) override;
    bool BroadcastPetalReport(std::string_view done, ERarity rarity, std::string_view petal_name,
                              std::string_view doer);
    void PublishCommittedPetalReports();
    bool BroadcastMobReport(std::string_view action, ERarity rarity, std::string_view mob_name);
    bool BroadcastMobSpawnReport(CGameWorld& source_world, std::string_view action, ERarity rarity,
                                 std::string_view mob_name);

  private:
    std::string m_runtime_identity;
    std::vector<std::pair<std::uint64_t, std::string>> m_pending_petal_reports;
    // 离线测试装配模块，不开放端口、不加载正式账号、不启动界面。
    friend class CServerTestAccess;
    void ExecuteStartupCommands();
    void ExecuteStartupConfigCommands();
    void InstallLogSink();
    bool RestoreConfiguredSnapshot();
    bool PublishReadyFile();
    void ProcessHotReloadRequest();
    void TickTitanForgeCooldowns(const SFrameTime& frame);
    void TickModules(float dt);
    void TickModules(const SFrameTime& frame);
    bool InitializeModules();
    bool Fail(std::string_view stage, const std::string& message, int exit_code = 1);
    static CServer* s_p_instance;
    CConsole m_console;
    IWorldModule* m_p_world_module = nullptr;
    INetworkModule* m_p_network_module = nullptr;
    std::unique_ptr<CExtensionRuntime> m_extensions;
    std::unique_ptr<CAccountLinkService> m_account_links;
    std::unique_ptr<CReportReviewService> m_reports;
    std::unique_ptr<IServerDataStore> m_p_data_store;
    std::unique_ptr<CGameContext> m_p_game_context;
    std::vector<std::unique_ptr<IModule>> m_modules;
    size_t m_log_sink_id = 0;
    std::shared_ptr<std::ofstream> m_log_file;
    std::shared_ptr<std::mutex> m_log_mutex;
    SPerformanceTelemetry m_performance_telemetry;
    SFrameTime m_frame_time;
    CFrameClock m_frame_clock;
    bool m_running = true;
    bool m_shutdown = false;
    bool m_hot_reload_requested = false;
    int m_exit_code = 0;
    std::uint64_t m_tick = 0;
    float m_fixed_dt_seconds = 0.05f;
    TTitanForgeCooldowns m_titan_forge_cooldowns{};
    TTitanForgeDeadlines m_titan_forge_deadlines{};
    std::string m_hot_reload_candidate;
    std::filesystem::path m_restore_snapshot_path;
    std::filesystem::path m_ready_file_path;
};
