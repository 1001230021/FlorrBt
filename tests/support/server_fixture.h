#pragma once

#include "test_framework.h"
#include "Engine/map_geometry.h"
#include "fixture_directory.h"
#include <SFML/Network/SocketSelector.hpp>
#include "Server/server.h"
#include "Server/Game/detachment.h"
#include "Server/Module/world_module.h"
#include "Server/Module/network_module.h"
#include "Server/Module/server_gui_module.h"
#include "Server/Game/gamecontext.h"
#include "Server/Game/controller_factory.h"
#include "Server/Game/talent.h"
#include "Server/Game/controllers/world_controller_factory.h"
#include "Server/Game/controllers/pvp/pvp_controller.h"
#include "Server/Game/gamecontrollers/opencontroller.h"
#include "Server/Game/controllers/mutable_terrain/mutable_terrain_controller.h"
#include "Server/Game/controllers/sandbox/sandbox_controller.h"
#include "Server/Game/controllers/ant_kingdom/ant_kingdom_controller.h"
#include "Server/Game/controllers/deathmatch/deathmatch_controller.h"
#include "Server/Game/controllers/mob_pvp/mob_pvp_controller.h"
#include "Server/Game/controllers/waiting/waiting_controller.h"
#include "Server/Game/entities/portal.h"
#include "Server/Game/chain.h"
#include "Server/Game/controllers/ant_kingdom/entities/eou_mob.h"
#include "Server/Game/entities/expansion_mobs.h"
#include "Server/Game/entities/ghost_flower.h"
#include "Server/Game/entities/petals/expansion_petals.h"
#include "Server/Game/entities/petals/petals_behavior.h"
#include "Server/Game/entities/projectile.h"
#include "Server/Game/entities/drop.h"
#include "Server/Game/systems/snapshot_service.h"
#include "Server/Game/systems/information_chain.h"
#include "Server/DevTools/dev_entity_snapshot.h"
#include "Server/Game/extensions/weather_extension.h"
#include "Server/Game/extensions/squad_extension.h"
#include "Server/Game/extensions/party_extension.h"
#include "Server/Game/extensions/chat_extension.h"
#include "Server/Game/room_config.h"
#include "Shared/client_features.h"
#include "Server/HotReload/hot_reload_snapshot.h"
#include "Server/HotReload/mob_stats_snapshot.h"
#include "Server/Persistence/account_store.h"
#include "Server/committed_console_output.h"
#include "Server/Persistence/server_data_store.h"
#include "Server/report.h"
#include "Server/Auth/oauth_provider.h"
#include "Server/Auth/account_link_service.h"
#include "Server/Auth/email_verification_service.h"
#include "Engine/json_value.h"
#include <chrono>
#include <filesystem>
#include <future>
#include <thread>
#include <regex>
#include <fstream>

// Shared by all runtime cases. Inline external linkage keeps one session
// per executable, including registration and the isolated account store.
namespace runtime_test
{
struct SCraftInput { uint8_t petal_type = 0, rarity = 0; uint32_t count = 0; };
struct SSlotInput { uint8_t slot_index = 0, petal_type = 0, rarity = 0; };
struct STestSession
{
    test::FixtureDirectory fixture{"runtime-repairs"};
    const std::filesystem::path& directory = fixture.path;
    STestSession()
    {
        game_config::account_backend = "json";
        game_config::garden_world_instances = game_config::ant_hel_world_instances =
            game_config::open_world_instances_per_map = 1;
        std::string error;
        CHECK(RegisterPetals(error));
        CHECK(RegisterMobs(error));
        CHECK(CAccountDataStore::Load(directory / "accounts.json", &error));
        CHECK(CAccountDataStore::CommitRegistration("runtime-player", "offline-fixture-hash", "", "127.0.0.1", &error));
    }
    ~STestSession() { CAccountDataStore::ShutDown(); }
};
inline STestSession& Session() { static STestSession session; return session; }

inline CMobBase* Spawn(CGameWorld& world, EMobType type, ERarity rarity = ERarity::Common,
               florrbt::Vector2f pos = {1000.f, 1000.f})
{
    auto mob = CreateMob(type, &world, pos, rarity);
    CHECK(mob != nullptr);
    return dynamic_cast<CMobBase*>(world.InsertEntity(std::move(mob)));
}

inline json_t* SavedWorlds(json_t* root)
{
    return json_object_get(json_object_get(json_object_get(root, "sections"), "worlds"), "data");
}
}

// Uses production modules and codecs, but deliberately never calls Init:
// no listening ports, auth workers, GUI, startup commands or real accounts.
class CServerTestAccess
{
  public:
    CServer server;
    CServerTestAccess()
    {
        runtime_test::Session();
        server.m_modules.clear();
        auto worlds = std::make_unique<IWorldModule>();
        server.m_p_world_module = worlds.get();
        auto network = std::make_unique<INetworkModule>(server);
        server.m_p_network_module = network.get();
        std::string extension_error;
        CHECK(server.Extensions().Init(*network, *network, *network, extension_error));
        server.m_p_game_context = std::make_unique<CGameContext>(*network, *network, *network, *network,
            server, server, server, server.Extensions());
        for (const auto& world : worlds->GetWorlds())
        {
            world->SetController(nullptr);
            world->ClearEntitiesForRestore();
            world->SetGameContext(server.m_p_game_context.get());
        }
        server.m_modules.push_back(std::move(worlds));
        server.m_modules.push_back(std::move(network));
    }
    ~CServerTestAccess()
    {
        server.GetNetworkModule()->ClearPlayersForRestore();
        for (CGameWorld* world : server.GetWorlds()) world->SetGameContext(nullptr);
    }
    CGameWorld& World() { return *server.GetMainWorld(); }
    static void SendMobInfo(CServerTestAccess& fixture, CPlayer& player, const std::vector<uint8_t>& bytes)
    {
        player.SetVersionVerified(true);
        player.m_receive_buffer.insert(player.m_receive_buffer.end(), bytes.begin(), bytes.end());
        CHECK(fixture.server.GetNetworkModule()->ProcessPlayerBuffer(player) == INetworkModule::EPlayerBufferResult::Continue);
    }
    static void CheckFailureExitCodes()
    {
        struct CModule final : IModule
        {
            bool initialize = true, throws_on_tick = false, ticked = false;
            bool Init() override { return initialize; }
            void Tick(float) override { ticked = true; if (throws_on_tick) throw std::runtime_error("offline tick failure"); }
            void ShutDown() override {}
        };
        struct CFailedStore final : IServerDataStore
        {
            bool Init(std::string&) override { return true; }
            bool ShutDown(std::string& error) override { error = "offline persistence failure"; return false; }
            IUniquePetalRegistry& UniquePetals() override { throw std::logic_error("unused fixture"); }
            const IUniquePetalRegistry& UniquePetals() const override { throw std::logic_error("unused fixture"); }
        };
        {
            CServer value; value.m_modules.clear();
            auto module = std::make_unique<CModule>(); module->initialize = false; auto* observer = module.get();
            value.m_modules.push_back(std::move(module));
            CHECK(!value.InitializeModules()); CHECK(value.GetExitCode() != 0 && !value.IsRunning());
            value.Run(); CHECK(!observer->ticked);
            value.ShutDown(); CHECK(value.GetExitCode() != 0);
        }
        {
            CServer value; value.m_modules.clear();
            auto module = std::make_unique<CModule>(); module->throws_on_tick = true;
            value.m_modules.push_back(std::move(module));
            CHECK(value.InitializeModules()); value.Run();
            CHECK(value.GetExitCode() != 0 && !value.IsRunning());
        }
        {
            CServer value; value.m_modules.clear();
            const auto fixed_dt = game_config::server_fixed_dt;
            game_config::server_fixed_dt = 0; value.Run(); game_config::server_fixed_dt = fixed_dt;
            CHECK(value.GetExitCode() != 0);
        }
        {
            CServer value; value.m_modules.clear();
            value.m_p_data_store = std::make_unique<CFailedStore>();
            value.m_exit_code = CServer::hot_reload_exit_code;
            value.ShutDown(); CHECK(value.GetExitCode() == 1);
        }
        {
            CServer value; value.m_modules.clear();
            value.RequestStop(); value.Run(); value.ShutDown();
            CHECK(value.GetExitCode() == 0);
            value.Fail("fixture", "restore rejected", CServer::restore_failed_exit_code);
            value.Fail("fixture", "later cleanup failure");
            CHECK(value.GetExitCode() == CServer::restore_failed_exit_code);
        }
    }
    void TickModules(float dt) { server.TickModules(dt); }
    void CheckInvitationRegistrationDurability()
    {
        struct SPolicy {
            bool invitation = game_config::account_registration_requires_invite;
            int email = game_config::email_enabled;
            SPolicy() { game_config::account_registration_requires_invite = true; game_config::email_enabled = 0; }
            ~SPolicy() { game_config::account_registration_requires_invite = invitation; game_config::email_enabled = email; }
        } policy;
        auto& network = *server.GetNetworkModule();
        auto pending = std::make_unique<CPlayer>(sf::TcpSocket{}, 71, "invitation-network-fixture");
        pending->SetRemoteAddress("192.0.2.77");
        auto* player = pending.get(); CHECK(network.InsertRestoredPlayer(std::move(pending)));
        ClientAuthRequest request; request.mode = ClientAuthRequest::Mode::AccountRegister;
        request.name = "invitation-network-fixture"; request.password = "offline-invitation-password";
        CHECK(network.HandleAuthRequest(*player, request) == INetworkModule::EPlayerBufferResult::Continue);
        CHECK(network.m_pending_auth_requests.empty() && !player->IsAuthenticated());
        std::vector<std::string> codes; std::string error;
        CHECK(CAccountDataStore::GenerateInvitations(1, codes, &error));
        CHECK(codes.size() == 1); if (codes.empty()) return;
        CHECK(CAccountDataStore::Flush(&error));
        request.invitation_code = codes.front();
        CHECK(network.HandleAuthRequest(*player, request) == INetworkModule::EPlayerBufferResult::Continue);
        CHECK(network.m_pending_auth_requests.size() == 1);
        if (network.m_pending_auth_requests.empty()) return;
        CHECK(network.m_pending_auth_requests.front().invitation_code == codes.front());
        network.CancelAuthenticationRequest(player->GetId());
        SAccountAuthWork work;
        CHECK(CAccountDataStore::PrepareAuthentication(request.name, request.password, {}, player->GetRemoteAddress(),
            true, work, &error, {}, {}, request.invitation_code));
        const auto authentication = CAccountDataStore::ExecuteAuthentication(std::move(work));
        CHECK(authentication.success);
        CHECK(CAccountDataStore::Flush(&error));
        const auto blocked = std::filesystem::path(runtime_test::Session().directory / "accounts.json.tmp");
        CHECK(std::filesystem::create_directory(blocked));
        CHECK(CAccountDataStore::CommitRegistration(authentication, &error));
        const auto fence = CAccountDataStore::CurrentSaveFence();
        network.m_pending_registration_commits.push_back({player->GetId(), player->SessionGeneration(), authentication, true, fence});
        player->m_send_buffer.clear(); player->m_send_offset = 0;
        network.ProcessRegistrationCommits();
        CHECK(!player->IsAuthenticated() && !network.m_pending_registration_commits.empty());
        CHECK(QueuedMessages(*player).empty());
        CHECK(!CAccountDataStore::ValidateInvitation(codes.front()));
        CHECK(std::filesystem::remove(blocked));
        CHECK(CAccountDataStore::Flush(&error));
        network.ProcessRegistrationCommits();
        CHECK(network.m_pending_registration_commits.empty());
        CHECK(player->IsAuthenticated() && player->GetAccountName() == request.name && !player->GetEntity());
        const auto messages = QueuedMessages(*player);
        CHECK(std::any_of(messages.begin(), messages.end(), [](const auto& message) { return message.type == ServerMessage::Type::AuthResult; }));
        SAccountAuthWork login;
        CHECK(CAccountDataStore::PrepareAuthentication(request.name, request.password, false, login, &error));
        CHECK(login.invitation_code.empty());
    }
    void CheckAccountMenuDoesNotSpawnUntilStart()
    {
        auto& network = *server.GetNetworkModule();
        auto pending = std::make_unique<CPlayer>(sf::TcpSocket{}, 1, "menu-fixture");
        auto* player = pending.get(); CHECK(network.InsertRestoredPlayer(std::move(pending)));
        // The shared runtime-player may already have a saved location from earlier tests.
        ClientAuthRequest enter; enter.mode = ClientAuthRequest::Mode::EnterGame; enter.name = "menu-first";
        std::string registration_error;
        CHECK(CAccountDataStore::CommitRegistration(enter.name, "offline-fixture-hash", "", "127.0.0.1", &registration_error));
        CHECK(network.HandleAuthRequest(*player, enter) == INetworkModule::EPlayerBufferResult::Continue);
        CHECK(!player->IsAuthenticated() && !player->GetEntity());
        player->m_send_buffer.clear(); player->m_send_offset = 0;
        CHECK(network.ApplyAuthentication(*player, enter.name, true, EAuthResultCode::Authenticated, {}, {}, nullptr, true) ==
              INetworkModule::EPlayerBufferResult::Continue);
        CHECK(player->IsAuthenticated() && !player->GetEntity() && !player->HasOwnedEntity() && !player->NeedsRespawn());
        CPlayerLifecycleService{}.RespawnDeadControlledEntities(network.GetPlayers(), World(), network);
        CHECK(!player->GetEntity());
        const auto lobby = QueuedMessages(*player);
        CHECK(!lobby.empty() && lobby[0].type == ServerMessage::Type::AuthResult);
        CHECK(std::any_of(lobby.begin(), lobby.end(), [](const auto& message) { return message.type == ServerMessage::Type::AccountLinks; }));
        const auto inventory = std::find_if(lobby.begin(), lobby.end(), [](const auto& message) { return message.type == ServerMessage::Type::Inventory; });
        CHECK(inventory != lobby.end());
        if (inventory != lobby.end())
        {
            CHECK(inventory->inventory_scope == enter.name);
            CHECK(inventory->inventory_actor_scope.empty());
            CHECK(inventory->inventory == CAccountDataStore::GetInventory(enter.name));
        }
        CHECK(std::none_of(lobby.begin(), lobby.end(), [](const auto& message) { return message.type == ServerMessage::Type::OwnerState; }));
        CHECK(std::none_of(lobby.begin(), lobby.end(), [](const auto& message) { return message.type == ServerMessage::Type::Welcome || message.type == ServerMessage::Type::Snapshot; }));
        player->m_send_buffer.clear(); player->m_send_offset = 0;
        // 离线 socket 可能在发送时断开；实际场景包由浏览器联网测试验证。
        ClientOperate revive; revive.type = ClientOperate::Type::Chores; revive.agree = true;
        uint8_t packet[3]{};
        const auto packet_size = ClientOperate::pack(revive, packet);
        player->m_receive_buffer.assign(packet, packet + packet_size);
        CHECK(network.ProcessPlayerBuffer(*player) == INetworkModule::EPlayerBufferResult::Continue);
        CHECK(!player->GetEntity() && !player->NeedsRespawn());
        network.HandleAuthRequest(*player, enter);
        auto* body = player->GetEntity(); CHECK(body && body->GameWorld() == &World());
        CHECK(!player->GetUseNewPlayerSpawn());
        CHECK(network.HandleAuthRequest(*player, enter) == INetworkModule::EPlayerBufferResult::Continue);
        CHECK(player->GetEntity() == body);
    }
    static void ClearTestWalls(CGameWorld& world) { world.m_map->walls.clear(); world.BuildWallGrid(); }
    static FlorrBtMap::Checkpoint SetMenuCheckpoints(CGameWorld& world)
    {
        ClearTestWalls(world);
        FlorrBtMap::Checkpoint lower;
        lower.id = 70001; lower.level = 1; lower.is_save = true;
        lower.x = 400.f; lower.y = 400.f; lower.w = lower.h = 200.f;
        auto upper = lower;
        upper.id = 70002; upper.level = 2; upper.x = upper.y = 1200.f;
        world.m_map->checkpoints = {lower, upper};
        return upper;
    }
    void CheckEmailBindingBeforeEnteringWorld()
    {
        auto& network = *server.GetNetworkModule();
        const auto policy = game_config::email_enabled;
        const auto user = game_config::email_username, password = game_config::email_password;
        game_config::email_enabled = 1; game_config::email_username = "sender@example.test"; game_config::email_password = "offline-fixture";
        struct CRestore { int policy; std::string user, password; ~CRestore() {
            game_config::email_enabled = policy; game_config::email_username = user; game_config::email_password = password;
        } } restore{policy, user, password};
        std::string error;
        CHECK(CAccountDataStore::CommitRegistration("email-menu-fixture", "offline-fixture-hash", "", "127.0.0.1", &error));
        auto pending = std::make_unique<CPlayer>(sf::TcpSocket{}, 1, "email-menu-fixture");
        pending->Authenticate("email-menu-fixture"); pending->SetRemoteAddress("127.0.0.1");
        auto* player = pending.get(); CHECK(network.InsertRestoredPlayer(std::move(pending)));
        std::promise<std::string> sent; auto message = sent.get_future();
        network.m_email_verification_service = std::make_unique<CEmailVerificationService>([&](const auto& mail, std::stop_token) {
            sent.set_value(mail.message); return remote_transport::SResult{};
        });
        CHECK(network.m_email_verification_service->Start(error));
        ClientAuthRequest request; request.mode = ClientAuthRequest::Mode::RequestBindingCode;
        request.name = player->GetAccountName(); request.email = "receiver@example.test";
        CHECK(network.HandleAuthRequest(*player, request) == INetworkModule::EPlayerBufferResult::Continue);
        const bool ready = message.wait_for(std::chrono::seconds(5)) == std::future_status::ready; CHECK(ready);
        if (!ready) { network.m_email_verification_service->ShutDown(); return; }
        const auto mail = message.get(); std::smatch match;
        CHECK(std::regex_search(mail, match, std::regex("Your FlorrBt verification code is ([0-9]+)")));
        if (match.size() != 2) { network.m_email_verification_service->ShutDown(); return; }
        for (int i = 0; i < 1000; ++i) {
            network.ProcessEmailDeliveryResults();
            if (network.m_email_delivery_requests.empty()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        request.mode = ClientAuthRequest::Mode::ConfirmBinding; request.code = match[1].str();
        CHECK(network.HandleAuthRequest(*player, request) == INetworkModule::EPlayerBufferResult::Continue);
        SAccountEmailState state; CHECK(CAccountDataStore::GetEmailState(player->GetAccountName(), state));
        CHECK(state.verified && state.email == request.email && !player->GetEntity() && !player->GetWorld());
        CHECK(CAccountDataStore::Flush()); network.m_email_verification_service->ShutDown();
    }
    static void SendCraft(CServerTestAccess& fixture, CPlayer& player, const runtime_test::SCraftInput& request)
    {
        auto packet = EconomyRequest(fixture, player, EEconomyOperation::Craft);
        packet.petal_type = request.petal_type; packet.rarity = request.rarity; packet.count = request.count;
        SendEconomy(fixture, player, packet);
    }
    static void SendForge(CServerTestAccess& fixture, CPlayer& player, const runtime_test::SCraftInput& request)
    {
        auto packet = EconomyRequest(fixture, player, EEconomyOperation::Forge);
        packet.petal_type = request.petal_type; packet.rarity = request.rarity; packet.count = request.count;
        SendEconomy(fixture, player, packet);
    }
    static void SendSecondary(CServerTestAccess& fixture, CPlayer& player, const runtime_test::SSlotInput& request)
    {
        auto packet = EconomyRequest(fixture, player, EEconomyOperation::Loadout);
        packet.primary = CAccountDataStore::GetSlots(player.GetInventoryAccountName());
        packet.secondary = CAccountDataStore::GetSecondarySlots(player.GetInventoryAccountName());
        if (auto* flower = dynamic_cast<CFlower*>(player.GetEntity())) {
            packet.primary.resize(flower->GetSlots().size()); packet.secondary.resize(flower->GetSlots().size());
        }
        if (request.slot_index >= packet.secondary.size()) packet.secondary.resize(request.slot_index + 1);
        packet.secondary[request.slot_index] = {request.petal_type, request.rarity, request.petal_type ? 1u : 0u};
        SendEconomy(fixture, player, packet);
    }
    static ClientEconomyRequest EconomyRequest(CServerTestAccess& fixture, CPlayer& player, EEconomyOperation operation)
    {
        ClientEconomyRequest request; request.operation = operation;
        request.context.inventory_scope = player.GetInventoryAccountName();
        request.context.actor_scope = fixture.server.GetNetworkModule()->InventoryActorScope(player);
        CAccountDataStore::GetEconomyCounters(request.context.inventory_scope, request.context.expected_revision, request.context.request_id);
        ++request.context.request_id; return request;
    }
    static void SendEconomy(CServerTestAccess& fixture, CPlayer& player, const ClientEconomyRequest& request, bool flush = true)
    {
        fixture.server.GetNetworkModule()->HandleEconomyRequest(player, request);
        if (flush) CHECK(CAccountDataStore::Flush());
        fixture.server.GetNetworkModule()->ProcessEconomyReplies();
    }
    static void SendRespawn(CServerTestAccess& fixture, CPlayer& player)
    {
        ClientOperate op; op.type = ClientOperate::Type::Chores; op.agree = true;
        std::array<uint8_t, 3> bytes{};
        const auto size = ClientOperate::pack(op, bytes.data());
        player.m_receive_buffer.assign(bytes.begin(), bytes.begin() + size);
        fixture.server.GetNetworkModule()->ProcessPlayerBuffer(player);
    }
    static std::vector<std::uint8_t> MenuAuthPacket(ClientAuthRequest::Mode mode,
                                                  const std::string& account = "runtime-player")
    {
        ClientAuthRequest request; request.mode = mode; request.name = account;
        if (mode == ClientAuthRequest::Mode::AccountLogin) request.password = "offline-fixture-password";
        std::array<std::uint8_t, 1024> packet{};
        const auto size = ClientAuthRequest::pack(request, packet.data());
        CHECK(size > 0 && size <= packet.size());
        return {packet.begin(), packet.begin() + size};
    }
    static bool ProcessMenuInput(CServerTestAccess& fixture, CPlayer& player, const std::vector<std::uint8_t>& bytes)
    {
        player.m_receive_buffer.insert(player.m_receive_buffer.end(), bytes.begin(), bytes.end());
        return fixture.server.GetNetworkModule()->ProcessPlayerBuffer(player) == INetworkModule::EPlayerBufferResult::Continue;
    }
    static void PrimeMenuSceneState(CServerTestAccess& fixture, CPlayer& player)
    {
        auto& network = *fixture.server.GetNetworkModule();
        player.m_send_buffer.clear(); player.m_send_offset = 0;
        CSnapshotService snapshots; CSnapshotService::SBuildResult snapshot;
        CHECK(snapshots.BuildSnapshot(player, 91, snapshot));
        CHECK(network.QueueMessage(player, snapshot.message));
        network.m_client_snapshot_states[player.GetId()] = {};
        network.m_feature_states[player.GetId()] = {};
        network.m_pending_scene_syncs[player.GetId()] = {};
    }
    static bool MenuSceneStateCleared(CServerTestAccess& fixture, const CPlayer& player)
    {
        const auto& network = *fixture.server.GetNetworkModule();
        return !network.m_client_snapshot_states.contains(player.GetId()) &&
            !network.m_feature_states.contains(player.GetId()) && !network.m_pending_scene_syncs.contains(player.GetId());
    }
    static size_t MenuConfirmationSize(CServerTestAccess& fixture, CPlayer& player)
    {
        player.m_send_buffer.clear(); player.m_send_offset = 0;
        CHECK(fixture.server.GetNetworkModule()->QueueAuthResult(player, EAuthResultCode::ReturnedToMenu, "Returned to the start menu"));
        const auto size = player.m_send_buffer.size(); player.m_send_buffer.clear();
        return size;
    }
    static bool CompleteMenuAccountReconnect(CServerTestAccess& fixture, CPlayer& pending)
    {
        auto& network = *fixture.server.GetNetworkModule();
        pending.SetVersionVerified(true);
        if (!ProcessMenuInput(fixture, pending, MenuAuthPacket(ClientAuthRequest::Mode::AccountLogin))) return false;
        const auto request = std::find_if(network.m_pending_auth_requests.begin(), network.m_pending_auth_requests.end(),
            [&](const auto& value) { return value.player_id == pending.GetId() && value.account_only; });
        CHECK(request != network.m_pending_auth_requests.end());
        if (request == network.m_pending_auth_requests.end()) return false;
        // Exercise the real wire parser and successful auth-completion seam,
        // without starting a password worker or opening any listening socket.
        const auto result = network.ApplyAuthentication(pending, "runtime-player", false,
            EAuthResultCode::Authenticated, {}, {}, nullptr, true);
        if (result != INetworkModule::EPlayerBufferResult::RemovePendingPlayer) return false;
        for (size_t index = 0; index < network.m_players.size(); ++index)
            if (network.m_players[index].get() == &pending)
            { network.DropPlayer(index, "offline menu reconnect completed"); return true; }
        return false;
    }
    static std::vector<ServerMessage> QueuedMessages(const CPlayer& player)
    {
        std::vector<ServerMessage> messages;
        for (size_t offset = player.m_send_offset; offset + 2 <= player.m_send_buffer.size();)
        {
            const size_t length = player.m_send_buffer[offset] | (size_t(player.m_send_buffer[offset + 1]) << 8);
            CHECK(length > 0 && offset + 2 + length <= player.m_send_buffer.size());
            if (!length || offset + 2 + length > player.m_send_buffer.size()) break;
            messages.push_back(ServerMessage::parse(player.m_send_buffer.data() + offset + 2, length));
            offset += length + 2;
        }
        return messages;
    }
    static std::vector<std::uint8_t> RequestRoomConfig(CServerTestAccess& fixture, CPlayer& player, const std::string& json)
    {
        player.m_send_buffer.clear(); player.m_send_offset = 0;
        fixture.server.GetNetworkModule()->HandleRoomConfigRequest(player, json);
        return player.m_send_buffer;
    }
    static void SetShortcutTestTerrain(CGameWorld& world)
    {
        world.m_map->walls.clear();
        for (int index = 0; index < 2; ++index)
        {
            FlorrBtMap::Wall wall;
            wall.id = index;
            wall.category = index == 0 ? EWallQuery::Shortcut : EWallQuery::Solid;
            const float x = index == 0 ? 2000.f : 2400.f;
            wall.vertices = {{x, 900}, {x + 100, 900}, {x + 100, 1100}, {x, 1100}};
            FinalizeWallBounds(wall);
            world.m_map->walls.push_back(std::move(wall));
        }
        world.BuildWallGrid();
    }
    static void ResolveTestWalls(CGameWorld& world, CEntity& entity)
    {
        CEntity* raw = &entity;
        world.ResolveWallCollisions(std::span<CEntity* const>(&raw, 1));
    }
    void CheckAtomicSceneSync()
    {
        class CScene final : public IGameController
        {
          public:
            void OnTick(CGameWorld&, float) override {}
            std::string_view SnapshotKey() const override { return "test.scene"; }
            bool WritePlayerScene(const CGameWorld&, const CPlayer&, IPlayerSceneWriter& writer) const override
            { return writer.TerrainTile(1, 2, 3, 4) && writer.RemoveWall({0, 0}, {5, 5}); }
        };
        World().SetController(std::make_unique<CScene>());
        auto* player = Player(World());
        auto& network = *server.GetNetworkModule();
        ServerMessage noise; noise.type = ServerMessage::Type::Environment;
        CHECK(network.QueueMessage(*player, noise));
        const auto before = player->m_send_buffer;
        const auto saved_limit = game_config::network_max_send_buffer_size;
        game_config::network_max_send_buffer_size = 1;
        CHECK(!network.QueueWelcome(*player));
        CHECK(player->m_send_buffer == before);
        CHECK(network.m_pending_scene_syncs.contains(player->GetId()));
        network.NotifyPlayerRulesChanged(*player);
        CHECK(network.m_pending_scene_syncs.at(player->GetId()).full_scene);
        CHECK(!network.SendTerrainDelta(*player, 0, 0, 0, 8));
        player->m_send_buffer.clear(); player->m_send_offset = 0;
        CHECK(network.QueueWelcome(*player));
        CHECK(!network.m_pending_scene_syncs.contains(player->GetId()));
        game_config::network_max_send_buffer_size = saved_limit;
        std::vector<ServerMessage::Type> messages;
        for (size_t offset = 0; offset + 2 < player->m_send_buffer.size();)
        {
            const size_t length = player->m_send_buffer[offset] | (size_t(player->m_send_buffer[offset + 1]) << 8);
            CHECK(length > 0 && offset + length + 2 <= player->m_send_buffer.size());
            if (!length || offset + length + 2 > player->m_send_buffer.size()) break;
            messages.push_back(static_cast<ServerMessage::Type>(player->m_send_buffer[offset + 2]));
            offset += length + 2;
        }
        CHECK(!messages.empty() && messages.front() == ServerMessage::Type::Welcome);
        CHECK(std::find(messages.begin(), messages.end(), ServerMessage::Type::TerrainDelta) != messages.end());
        CHECK(std::find(messages.begin(), messages.end(), ServerMessage::Type::TerrainWallRemove) != messages.end());
        player->m_send_buffer.clear(); player->m_send_offset = 0;
        network.NotifyPlayerRulesChanged(*player);
        CHECK(!network.m_pending_scene_syncs.contains(player->GetId()));
        CHECK(!player->m_send_buffer.empty());
        for (size_t offset = 0; offset + 2 < player->m_send_buffer.size();)
        {
            const size_t length = player->m_send_buffer[offset] | (size_t(player->m_send_buffer[offset + 1]) << 8);
            CHECK(length > 0 && offset + length + 2 <= player->m_send_buffer.size());
            if (!length || offset + length + 2 > player->m_send_buffer.size()) break;
            const auto type = static_cast<ServerMessage::Type>(player->m_send_buffer[offset + 2]);
            CHECK(type != ServerMessage::Type::Welcome && type != ServerMessage::Type::TerrainDelta &&
                  type != ServerMessage::Type::TerrainWallRemove);
            offset += length + 2;
        }
    }
    static void FailTransferAfter(CGameWorld& world, int inserts) { world.m_transfer_fault_after_insert = inserts; }
    void CheckSparsePlayerIds()
    {
        auto& network = *server.GetNetworkModule();
        const auto high_id = static_cast<std::uint32_t>(std::numeric_limits<int>::max() - 1);
        auto player = std::make_unique<CPlayer>(sf::TcpSocket{}, high_id, "sparse-id");
        player->Authenticate("sparse-id");
        CHECK(network.InsertRestoredPlayer(std::move(player)));
        CHECK(!network.InsertRestoredPlayer(std::make_unique<CPlayer>(sf::TcpSocket{}, high_id + 1, "overflow-id")));
        CHECK(!network.InsertRestoredPlayer(std::make_unique<CPlayer>(sf::TcpSocket{}, UINT32_MAX, "unsigned-id")));
        network.FinalizePlayerRestore();
        CHECK(network.GetNewPlayerId() == 1);
        CHECK(network.GetNewPlayerId() == 2);
        network.FreePlayerId(1);
        CHECK(network.GetNewPlayerId() == 1);
        CHECK(network.GetNewPlayerId() == 3);
        network.m_next_player_id = std::numeric_limits<int>::max();
        CHECK(network.GetNewPlayerId() == -1);
    }
    void CheckSnapshotProtocol()
    {
        CPlayer* player = Player(World());
        auto& network = *server.GetNetworkModule();
        ServerMessage full;
        full.type = ServerMessage::Type::Snapshot;
        full.snapshot_id = UINT32_MAX - 1;
        full.owner_entity_id = 1;
        ServerEntitySnap owner, other;
        owner.entity_id = 1; owner.generation = 1;
        other.entity_id = 65537; other.generation = 2;
        full.entities = {owner, other};
        size_t actual = 0;
        auto history = network.PrepareSnapshotForSend(*player, full, ServerMessage::GetPackedSize(full), actual);
        CHECK(full.base_snapshot_id == full_snapshot_base_id);
        CHECK(network.QueueMessage(*player, full, actual));
        network.RecordSentSnapshot(*player, std::move(history));
        ClientSnapshotAck ack;
        ack.snapshot_id = *full.snapshot_id;
        network.HandleSnapshotAck(*player, ack);

        ServerMessage next = full;
        next.snapshot_id = 0;
        next.entities = {owner};
        history = network.PrepareSnapshotForSend(*player, next, ServerMessage::GetPackedSize(next), actual);
        CHECK(next.base_snapshot_id == UINT32_MAX - 1);
        CHECK(next.entities.empty());
        CHECK(next.removed_entity_ids == std::vector<net_entity_id>{65537});
        CHECK(network.QueueMessage(*player, next, actual));
        network.RecordSentSnapshot(*player, std::move(history));
        const auto first_packet_size = size_t(player->m_send_buffer[0]) + (size_t(player->m_send_buffer[1]) << 8) + 2;
        player->m_send_offset = 1;
        network.DropQueuedSnapshots(*player);
        CHECK(player->m_send_buffer.size() == first_packet_size);
        CHECK(player->m_send_offset == 1);
        ack.snapshot_id = 0; network.HandleSnapshotAck(*player, ack);
        ack.snapshot_id = UINT32_MAX - 1; network.HandleSnapshotAck(*player, ack);
        CHECK(network.m_client_snapshot_states.at(player->GetId()).acked_snapshot_id == 0);
        ack.snapshot_id = 100; network.HandleSnapshotAck(*player, ack);
        next = full; next.snapshot_id = 1;
        history = network.PrepareSnapshotForSend(*player, next, ServerMessage::GetPackedSize(next), actual);
        CHECK(next.base_snapshot_id == full_snapshot_base_id);
        network.RecordSentSnapshot(*player, history);
        ack.snapshot_id = 1; network.HandleSnapshotAck(*player, ack);
        for (std::uint32_t id = 2; id < 100; ++id)
        {
            history.snapshot_id = id;
            network.RecordSentSnapshot(*player, history);
        }
        CHECK(!network.m_client_snapshot_states.at(player->GetId()).acked_snapshot_id);
        ack.snapshot_id = full_snapshot_base_id; network.HandleSnapshotAck(*player, ack);
        CHECK(!network.m_client_snapshot_states.contains(player->GetId()));
    }
    CPlayer* Player(CGameWorld& world, std::uint32_t id = 1, const std::string& account = "runtime-player")
    {
        auto player = std::make_unique<CPlayer>(sf::TcpSocket{}, id, account);
        player->Authenticate(account);
        player->SetOwnedEntity(runtime_test::Spawn(world, EMobType::PlayerFlower));
        CPlayer* raw = player.get();
        CHECK(server.GetNetworkModule()->InsertRestoredPlayer(std::move(player)));
        return raw;
    }
};
