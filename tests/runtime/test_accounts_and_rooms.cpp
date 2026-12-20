#include "support/server_fixture.h"

using namespace runtime_test;

TEST(AccountMenuAuthenticationWaitsForExplicitStart)
{
    CServerTestAccess fixture;
    fixture.CheckAccountMenuDoesNotSpawnUntilStart();
}

TEST(RegistrationInvitationNetworkWaitsForDurabilityAndNeverRequiresCodeAtLogin)
{
    CServerTestAccess fixture; fixture.CheckInvitationRegistrationDurability();
}

TEST(RegistrationInvitationConsoleGeneratesPersistedSingleUseCodes)
{
    (void)Session();
    CConsole console; console.InstallCommands();
    CHECK(console.CommandUsage("invite").has_value());
    const auto before = CAccountDataStore::SnapshotInvitations().size();
    console.ExecuteLine("invite generate 2");
    CHECK(CAccountDataStore::SnapshotInvitations().size() == before + 2);
    std::string error; CHECK(CAccountDataStore::Flush(&error));
    PublishCommittedConsoleOutput();
    console.ExecuteLine("invite generate 0");
    CHECK(CAccountDataStore::SnapshotInvitations().size() == before + 2);
}

TEST(AccountLinkEmailVerificationWorksInAccountMenuWithoutSpawning)
{
    CServerTestAccess fixture; fixture.CheckEmailBindingBeforeEnteringWorld();
}

TEST(ClientFeaturePoliciesGateOperationsWithoutChangingScenesOrInventory)
{
    CServerTestAccess fixture; auto& world = fixture.World(); auto* player = fixture.Player(world);
    auto& runtime = fixture.server.Extensions(); const auto initial = player->GetEntity()->GetHandle();
    auto config = world.ExtensionConfig(); config.features = {{"inventory", false, feature_access::all}, {"craft", true, 0}, {"talent", true, 0}};
    world.ConfigureExtensions(config);
    const auto entries = runtime.ClientFeatures(*player);
    CHECK(entries.size() == 3);
    CHECK(!entries[0].visible && (entries[0].access & feature_access::edit));
    const auto inventory = CAccountDataStore::GetInventory(player->GetInventoryAccountName());
    auto request = CServerTestAccess::EconomyRequest(fixture, *player, EEconomyOperation::Craft);
    request.petal_type = static_cast<uint8_t>(EPetalType::Basic); request.rarity = 1; request.count = 5;
    CServerTestAccess::SendEconomy(fixture, *player, request); SEconomyReceipt receipt;
    CHECK(CAccountDataStore::FindEconomyReceipt(player->GetInventoryAccountName(), request.context.request_id, receipt));
    CHECK(receipt.outcome == EEconomyOutcome::Forbidden && CAccountDataStore::GetInventory(player->GetInventoryAccountName()) == inventory);
    CHECK(!runtime.CanUseFeature(*player, "talent", feature_access::edit));
    CHECK(player->GetEntity()->GetHandle() == initial);
    const auto messages = CServerTestAccess::QueuedMessages(*player);
    CHECK(std::none_of(messages.begin(), messages.end(), [](const auto& message) { return message.type == ServerMessage::Type::Welcome; }));
    config.features = {{"inventory", true, feature_access::view}}; world.ConfigureExtensions(config);
    CHECK(runtime.CanUseFeature(*player, "inventory", feature_access::view));
    CHECK(!runtime.CanUseFeature(*player, "inventory", feature_access::edit));
    auto* flower = dynamic_cast<CPlayerFlower*>(player->GetEntity()); CHECK(flower); if (!flower) return;
    CHECK(player->TryApplyLoadout({}, {}) == EEconomyOutcome::Forbidden);
    config.features.clear(); world.ConfigureExtensions(config); flower->EnterDeathState();
    CHECK(runtime.CanUseFeature(*player, "inventory", feature_access::edit));
    std::string error; const auto path = Session().directory / "feature-policy.json";
    config.features = {{"craft", false, 0}}; world.ConfigureExtensions(config);
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    CHECK(world.ExtensionConfig().features == config.features);
}

TEST(WaitingRoomConfigIsDeclaredByTheWaitingWorldExtension)
{
    CServerTestAccess fixture;
    auto* rooms = fixture.server.GetWorldModule();
    auto* waiting = rooms->CreateRoomWorld("data/maps/test.tmj", world_controller_keys::pvp, 7811);
    CHECK(waiting != nullptr); if (!waiting) return;
    const auto waiting_id = waiting->GetId();
    auto& runtime = fixture.server.Extensions();

    // 只有等待世界挂载声明扩展，普通玩法世界不暴露该入口。
    CHECK(waiting->ExtensionConfig().room_config);
    CHECK(waiting->Extensions().Find<IRoomConfigProvider>() != nullptr);
    CHECK(fixture.World().Extensions().Find<IRoomConfigProvider>() == nullptr);

    CPlayer* guest = fixture.Player(*waiting, 11);
    CHECK(guest && guest->GetWorld() == waiting); if (!guest || guest->GetWorld() != waiting) return;
    SClientFeature feature;
    bool found = false;
    for (const auto& item : runtime.ClientFeatures(*guest))
        if (item.key == "room_config") { feature = item; found = true; }
    CHECK(found); if (!found) return;
    // 快捷栏面板入口，图标复用设置齿轮；房主之外按控制器策略决定编辑位。
    CHECK(feature.icon == "settings");
    CHECK(feature.surfaces == static_cast<std::uint8_t>(EFeatureSurface::QuickActions));
    CHECK(feature.interaction == EFeatureInteraction::Panel);
    CHECK((feature.access & feature_access::view) == feature_access::view);
    CHECK((feature.access & feature_access::edit) == feature_access::edit);

    auto* provider = waiting->Extensions().Find<IRoomConfigProvider>();
    CHECK(provider != nullptr); if (!provider) return;
    const auto schema = provider->BuildSchemaJson(*guest);
    CHECK(schema.find("\"room.map\"") != std::string::npos);
    CHECK(schema.find("\"controller.start_team\"") != std::string::npos);
    const auto before = provider->BuildStateJson(*guest);
    CHECK(before.find("\"canEdit\":true") != std::string::npos);
    // 扩展路由到控制器的原子入口：合法改动提交并推进修订号。
    const auto applied = provider->Apply(*guest, {{"room.min_players", "2", false}});
    CHECK(applied.ok);
    const auto after = provider->BuildStateJson(*guest);
    CHECK(after != before);
    // 非法值整单拒绝，状态保持不变。
    const auto rejected = provider->Apply(*guest, {{"controller.start_team", "0", false}});
    CHECK(!rejected.ok && !rejected.errors.empty());
    CHECK(provider->BuildStateJson(*guest) == after);

    // 世界规则可把入口降级为只读。
    auto config = waiting->ExtensionConfig();
    config.features = {{"room_config", true, feature_access::view}};
    waiting->ConfigureExtensions(config);
    CHECK(runtime.CanUseFeature(*guest, "room_config", feature_access::view));
    CHECK(!runtime.CanUseFeature(*guest, "room_config", feature_access::edit));
    config.features.clear();
    waiting->ConfigureExtensions(config);
    CHECK(runtime.CanUseFeature(*guest, "room_config", feature_access::edit));

    // 热重载保留开关与扩展实例。
    std::string error;
    const auto path = Session().directory / "waiting-room-config.json";
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    auto* restored = fixture.server.FindWorldById(waiting_id);
    CHECK(restored != nullptr);
    if (!restored) return;
    CHECK(restored->ExtensionConfig().room_config);
    CHECK(restored->Extensions().Find<IRoomConfigProvider>() != nullptr);
}

TEST(RoomConfigWireQueryWorksForReadOnlyPlayersAndRejectsStaleWrites)
{
    CServerTestAccess fixture;
    auto* waiting = fixture.server.GetWorldModule()->CreateRoomWorld(
        "data/maps/test.tmj", world_controller_keys::mob_pvp, 7812);
    CHECK(waiting); if (!waiting) return;
    auto* player = fixture.Player(*waiting, 32);
    CHECK(player); if (!player) return;
    auto config = waiting->ExtensionConfig();
    config.features = {{"room_config", true, feature_access::view}};
    waiting->ConfigureExtensions(config);
    CServerTestAccess::RequestRoomConfig(fixture, *player, R"({"v":1,"action":"query"})");
    const auto messages = CServerTestAccess::QueuedMessages(*player);
    CHECK(messages.size() == 2);
    if (messages.size() != 2) return;
    CHECK(messages[0].type == ServerMessage::Type::RoomConfigSchema);
    CHECK(messages[1].type == ServerMessage::Type::RoomConfigState);
    CHECK(messages[1].service_payload.find("\"canEdit\":false") != std::string::npos);
    for (const auto& message : messages)
    {
        std::unique_ptr<json_t, decltype(&json_delete)> parsed(json_loads(message.service_payload.c_str(), 0, nullptr), json_delete);
        CHECK(parsed && json_is_object(parsed.get()));
    }
    CServerTestAccess::RequestRoomConfig(fixture, *player,
        R"({"v":1,"requestId":"readonly","expectedRevision":0,"changes":[{"path":"room.min_players","value":"2"}]})");
    auto results = CServerTestAccess::QueuedMessages(*player);
    CHECK(!results.empty() && results.back().service_payload.find("\"requestId\":\"readonly\"") != std::string::npos);
    CHECK(!results.empty() && results.back().service_payload.find("\"accepted\":false") != std::string::npos);
    config.features.clear(); waiting->ConfigureExtensions(config);
    // 浏览器集成用例读取真实发送缓冲，覆盖以前手写 schema 漏掉的 JSON 错误。
    const auto bytes = CServerTestAccess::RequestRoomConfig(fixture, *player, R"({"v":1,"action":"query"})");
    const auto directory = std::filesystem::path("artifacts/room-config-review");
    std::filesystem::create_directories(directory);
    std::ofstream wire(directory / "server-frames.bin", std::ios::binary);
    wire.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    CHECK(wire.good());
    auto* provider = waiting->Extensions().Find<IRoomConfigProvider>();
    const auto before = provider->BuildStateJson(*player);
    CServerTestAccess::RequestRoomConfig(fixture, *player,
        R"({"v":1,"requestId":"stale","expectedRevision":999,"changes":[{"path":"room.min_players","value":"2"}]})");
    CHECK(provider->BuildStateJson(*player) == before);
    results = CServerTestAccess::QueuedMessages(*player);
    CHECK(!results.empty() && results.back().service_payload.find("\"accepted\":false") != std::string::npos);
    const auto switched = CServerTestAccess::RequestRoomConfig(fixture, *player,
        R"({"v":1,"requestId":"switch-open","expectedRevision":0,"changes":[{"path":"room.controller","value":"world_controller.open"}]})");
    results = CServerTestAccess::QueuedMessages(*player);
    CHECK(!results.empty() && results.back().service_payload.find("\"accepted\":true") != std::string::npos);
    CHECK(provider->BuildSchemaJson(*player).find("\"controller\":\"world_controller.open\"") != std::string::npos);
    std::ofstream switch_wire(directory / "controller-switch-frames.bin", std::ios::binary);
    switch_wire.write(reinterpret_cast<const char*>(switched.data()), switched.size());
    CHECK(switch_wire.good());
}

TEST(MobPvpRoundSpectatorsVictoryAndWaitingReturn)
{
    CServerTestAccess fixture;
    std::string error;
    CHECK(CAccountDataStore::CommitRegistration("mob-pvp-observer", "offline-fixture-hash", "", "127.0.0.1", &error));
    auto* rooms = fixture.server.GetWorldModule();
    auto* waiting = rooms->CreateRoomWorld("data/maps/test.tmj", world_controller_keys::mob_pvp, 7820);
    CHECK(waiting); if (!waiting) return;
    const auto waiting_id = waiting->GetId();
    auto* player = fixture.Player(*waiting, 45);
    auto* observer = fixture.Player(*waiting, 46, "mob-pvp-observer");
    auto* config = dynamic_cast<CWaitingController*>(waiting->GetController()); CHECK(config); if (!config) return;
    CHECK(config->ApplyConfigChanges(*player, {{"controller.max_mobs", "3", false}, {"controller.entries",
        R"([{"player":"runtime-player","team":2,"mob":"Beetle","rarity":"Rare","x":1000,"y":1000},{"player":"","team":2,"mob":"Beetle","rarity":"Rare","x":1400,"y":1000},{"player":"","team":3,"mob":"Hornet","rarity":"Rare","x":2400,"y":2400}])", false}}).ok);
    config->RequestStart(); rooms->Tick(.05f); rooms->Tick(.05f);
    auto* game = rooms->FindRoomWorld(7820); CHECK(game && game != waiting); if (!game || game == waiting) return;
    const auto game_id = game->GetId();
    auto* rules = dynamic_cast<CMobPvpController*>(game->GetController()); CHECK(rules); if (!rules) return;
    auto* body = dynamic_cast<CMobBase*>(player->GetEntity());
    CHECK(body && body->GetMobType() == EMobType::Beetle); if (!body) return;
    CHECK(dynamic_cast<CPlayerFlower*>(observer->GetEntity()));
    auto* spectator = dynamic_cast<CMobBase*>(observer->GetEntity());
    CHECK(spectator && spectator->FindFirstState<CNullificationState>());
    if (spectator && spectator->FindFirstState<CNullificationState>())
        CHECK(spectator->FindFirstState<CNullificationState>()->m_rarity == ERarity::Primordial);
    CHECK(rooms->FindWorldById(waiting_id) == waiting);
    const auto enemy_ref = rules->Bodies()[2];
    body->TakeDamage(1.e9f, nullptr, EDamageType::Normal);
    CPlayerLifecycleService{}.RespawnDeadControlledEntities(fixture.server.GetNetworkModule()->GetPlayers(), fixture.World(), *fixture.server.GetNetworkModule());
    CHECK(dynamic_cast<CPlayerFlower*>(player->GetEntity()));
    rooms->Tick(.05f);
    CHECK(player->GetWorld() == game && !rules->IsSettled());
    auto* dead_observer = dynamic_cast<CMobBase*>(player->GetEntity());
    CHECK(dead_observer && dead_observer->FindFirstState<CNullificationState>());
    if (dead_observer && dead_observer->FindFirstState<CNullificationState>())
        CHECK(dead_observer->FindFirstState<CNullificationState>()->m_rarity == ERarity::Primordial);
    auto* enemy = game->ResolveEntity(enemy_ref); CHECK(enemy); if (!enemy) return;
    enemy->TakeDamage(1.e9f, nullptr, EDamageType::Normal);
    rooms->Tick(.05f);
    CHECK(rooms->FindWorldById(game_id) == nullptr);
    CHECK(rooms->FindRoomWorld(7820) == waiting);
    CHECK(player->GetWorld() == waiting && observer->GetWorld() == waiting);
    CHECK(config->GetConfig().destination_world_id == SWaitingControllerConfig::invalid_world_id);
    auto has_message = [](const auto& messages, const std::string& text) {
        return std::any_of(messages.begin(), messages.end(), [&](const auto& message) {
            return message.type == ServerMessage::Type::Chat && message.chat.message.find(text) != std::string::npos;
        });
    };
    for (auto* member : {player, observer})
    {
        const auto messages = CServerTestAccess::QueuedMessages(*member);
        CHECK(has_message(messages, "队伍 2"));
        CHECK(has_message(messages, "胜方成员：runtime-player"));
        CHECK(has_message(messages, "胜方成员：Beetle"));
    }
    config->RequestStart(); rooms->Tick(.05f); rooms->Tick(.05f);
    CHECK(player->GetWorld() != waiting && rooms->FindRoomWorld(7820) != waiting);
    auto* second_body = dynamic_cast<CMobBase*>(player->GetEntity());
    CHECK(second_body && second_body->GetMobType() == EMobType::Beetle);
    if (second_body)
    {
        const auto* prototype = FindMobPrototype(second_body->GetMobType());
        second_body->ReleasePlayerControl(prototype->m_controller_factory(second_body->GetRarity()));
        CHECK(second_body->IsMarkedForDes() && second_body->HasTag(EEntityTag::NoDefeatRewards));
    }
}

TEST(MobPvpSpectatorsPortalsAndRoundSurviveHotReload)
{
    CServerTestAccess fixture;
    CControllerParams params; params.Set("max_mobs", "2");
    params.Set("entries", R"([{"player":"runtime-player","team":2,"mob":"Beetle","rarity":"Rare","x":1000,"y":1000},{"player":"","team":3,"mob":"Hornet","rarity":"Rare","x":2400,"y":2400}])");
    auto* world = fixture.server.GetWorldModule()->CreateWorld("data/maps/test.tmj", world_controller_keys::mob_pvp, params);
    CHECK(world); if (!world) return;
    const auto id = world->GetId(); auto* player = fixture.Player(*world, 47);
    auto* portal = world->InsertEntity(std::make_unique<CPortal>(world, player->GetEntity()->Pos(), 100.f, "garden"));
    const auto portal_ref = portal->GetHandle();
    world->Tick(.05f); world->Tick(.05f);
    CHECK(player->GetWorld() == world);
    CHECK(!world->ResolveEntity(portal_ref) || world->ResolveEntity(portal_ref)->IsMarkedForDes());
    const auto controlled = player->GetEntity()->GetHandle();
    const auto file = Session().directory / "mob-pvp-round.json"; std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, file, error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, file, error));
    world = fixture.server.FindWorldById(id); CHECK(world); if (!world) return;
    auto* restored = fixture.server.GetNetworkModule()->FindPlayerById(47); CHECK(restored); if (!restored) return;
    CHECK(restored->GetEntity() && restored->GetEntity()->GetHandle() == controlled);
    world->Tick(.05f);
    CHECK(restored->GetEntity() && restored->GetEntity()->GetHandle() == controlled);
    int count = 0; world->ForEachEntity([&](CEntity* entity) {
        auto* mob = dynamic_cast<CMobBase*>(entity);
        if (mob && mob->IsExpensive() && (mob->GetMobType() == EMobType::Beetle || mob->GetMobType() == EMobType::Hornet)) ++count;
    });
    CHECK(count == 2);
}

TEST(NullificationBlocksItsOwnRarityAndBelow)
{
    CServerTestAccess fixture; auto& world = fixture.World();
    auto* owner = Spawn(world, EMobType::Beetle, ERarity::Rare);
    auto* common = Spawn(world, EMobType::Beetle, ERarity::Common);
    auto* rare = Spawn(world, EMobType::Beetle, ERarity::Rare);
    auto* epic = Spawn(world, EMobType::Beetle, ERarity::Epic);
    owner->AddState(std::make_unique<CNullificationState>(owner, endless, ERarity::Rare));
    CHECK(BlocksNullifiedMobInteraction(owner, common));
    CHECK(BlocksNullifiedMobInteraction(owner, rare));
    CHECK(!BlocksNullifiedMobInteraction(owner, epic));
    const float health = owner->Health(); owner->TakeDamage(100.f, rare, EDamageType::Normal); CHECK(owner->Health() == health);
    owner->TakeDamage(100.f, epic, EDamageType::Normal); CHECK(owner->Health() < health);
}

TEST(MobPvpDeathmatchZeroTeamsAndSimultaneousDraw)
{
    CServerTestAccess fixture; auto* rooms = fixture.server.GetWorldModule();
    auto* waiting = rooms->CreateRoomWorld("data/maps/test.tmj", world_controller_keys::mob_pvp, 7821);
    CHECK(waiting); if (!waiting) return;
    auto* player = fixture.Player(*waiting, 48);
    auto* config = dynamic_cast<CWaitingController*>(waiting->GetController());
    CHECK(config->ApplyConfigChanges(*player, {{"controller.max_mobs", "2", false}, {"controller.entries",
        R"([{"player":"","team":0,"mob":"Beetle","rarity":"Common","x":1000,"y":1000},{"player":"","team":0,"mob":"Hornet","rarity":"Common","x":2400,"y":2400}])", false}}).ok);
    auto start = [&]() {
        config->RequestStart(); rooms->Tick(.05f); rooms->Tick(.05f);
        return rooms->FindRoomWorld(7821);
    };
    auto* game = start(); CHECK(game && game != waiting); if (!game || game == waiting) return;
    auto* rules = dynamic_cast<CMobPvpController*>(game->GetController()); CHECK(rules && !rules->IsSettled()); if (!rules) return;
    CHECK(dynamic_cast<CPlayerFlower*>(player->GetEntity()));
    game->ResolveEntity(rules->Bodies()[0])->TakeDamage(1.e9f, nullptr, EDamageType::Normal);
    rooms->Tick(.05f); CHECK(player->GetWorld() == waiting);
    game = start(); CHECK(game && game != waiting); if (!game || game == waiting) return;
    rules = dynamic_cast<CMobPvpController*>(game->GetController()); CHECK(rules); if (!rules) return;
    for (const auto& handle : rules->Bodies())
        if (auto* body = game->ResolveEntity(handle)) body->TakeDamage(1.e9f, nullptr, EDamageType::Normal);
    rooms->Tick(.05f); CHECK(player->GetWorld() == waiting);
    const auto messages = CServerTestAccess::QueuedMessages(*player);
    CHECK(std::any_of(messages.begin(), messages.end(), [](const auto& message) {
        return message.type == ServerMessage::Type::Chat && message.chat.message.find("平局") != std::string::npos;
    }));
}

TEST(MobPvpPossessesAssignedPlayersAfterTheTickBarrier)
{
    CServerTestAccess fixture;
    CControllerParams params;
    params.Set("max_mobs", "2");
    params.Set("entries",
               R"([{"player":"runtime-player","team":2,"mob":"Hornet","rarity":"Rare","x":600,"y":500}])");
    auto* world = fixture.server.GetWorldModule()->CreateWorld(
        "data/maps/test.tmj", world_controller_keys::mob_pvp, params);
    CHECK(world != nullptr); if (!world) return;
    CPlayer* player = fixture.Player(*world, 31);
    CHECK(player != nullptr); if (!player) return;
    // 进入时仍是默认花朵身体；附身必须在 tick 屏障之后提交。
    CHECK(dynamic_cast<CPlayerFlower*>(player->GetEntity()) != nullptr);
    world->Tick(0.05f);
    auto* body = dynamic_cast<CMobBase*>(player->GetEntity());
    CHECK(body != nullptr); if (!body) return;
    CHECK(body->GetMobType() == EMobType::Hornet);
    CHECK(body->GetRarity() == ERarity::Rare);
    CHECK(body->IsExpensive());
    CHECK(body->Team() == 2);
    CHECK(body->HasPlayerControlLease());
    // 默认花朵被清理，不会留下无人控制的 AI 花。
    int flowers = 0;
    world->ForEachEntity([&](CEntity* entity) {
        if (auto* flower = dynamic_cast<CPlayerFlower*>(entity); flower && !flower->IsMarkedForDes()) ++flowers;
    });
    CHECK(flowers == 0);
}

TEST(AccountLinkProvidersVerifyOpaqueIdentityUsingOnlyServerSideExchange)
{
    std::vector<remote_transport::SHttpRequest> calls;
    COAuthProvider disabled({"discord", "", "", ""}); CHECK(!disabled.Config().Enabled() && disabled.AuthorizationUrl("nonce").empty());
    COAuthProvider discord({"discord", "fixture-app", "fixture-secret", "https://game.example/oauth/callback/discord"},
        [&](const auto& request, std::stop_token) {
            calls.push_back(request); remote_transport::SResult result; result.status = 200;
            result.body = calls.size() == 1 ? R"({"access_token":"fixture-token"})" : R"({"id":"123456789","username":"fixture-user"})";
            return result;
        });
    const auto url = discord.AuthorizationUrl(std::string(32, 'a'));
    CHECK(url.find("fixture-secret") == std::string::npos && url.find("scope=identify") != std::string::npos);
    const auto result = discord.Exchange("a&b");
    CHECK(result.success && result.identity.subject == "123456789" && result.identity.application == "fixture-app");
    CHECK(calls.size() == 2 && calls[0].post && calls[0].body.find("code=a%26b") != std::string::npos);
    CHECK(calls[1].bearer_token == "fixture-token" && result.identity.label == "fixture-user");
    calls.clear();
    COAuthProvider qq({"qq", "10001", "fixture-key", "https://game.example/oauth/callback/qq"},
        [&](const auto& request, std::stop_token) {
            calls.push_back(request); remote_transport::SResult result; result.status = 200;
            result.body = calls.size() == 1 ? "access_token=fixture-token&expires_in=3600" :
                "callback({\"client_id\":\"10001\",\"openid\":\"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\"});";
            return result;
        });
    CHECK(qq.Exchange("code").identity.subject == std::string(32, 'a'));
    COAuthProvider mismatch({"qq", "10002", "fixture-key", "https://game.example/oauth/callback/qq"},
        [&](const auto& request, std::stop_token) {
            remote_transport::SResult result; result.status = 200;
            result.body = request.url.find("/token?") != std::string::npos ? R"({"access_token":"fixture"})" :
                R"({"client_id":"other-app","openid":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"})"; return result;
        });
    CHECK(!mismatch.Exchange("code").success);
}

TEST(AccountLinkServiceBindsOnlyVerifiedAttemptsAndPersistsBeforeSuccess)
{
    CServerTestAccess fixture; auto* player = fixture.Player(fixture.World()); player->SetRemoteAddress("127.0.0.1");
    SAccountAuthWork work; std::string error;
    CHECK(CAccountDataStore::PrepareAuthentication("link-fixture", "fixture-password", "", "127.0.0.1", true, work, &error));
    const auto registration = CAccountDataStore::ExecuteAuthentication(std::move(work));
    CHECK(registration.success && CAccountDataStore::CommitRegistration(registration, &error));
    CHECK(CAccountDataStore::Flush(&error));
    player->Authenticate("link-fixture");
    std::atomic<int> requests = 0;
    CAccountLinkService service({{"discord", "fixture-app", "fixture-secret", "https://game.example/oauth/callback/discord"}},
        [&](const auto& request, std::stop_token) {
            ++requests; remote_transport::SResult response; response.status = 200;
            response.body = request.post ? R"({"access_token":"fixture-token"})" : R"({"id":"987654321","username":"linked-fixture"})";
            return response;
        });
    std::vector<std::string> replies; auto deliver = [&](CPlayer&, const std::string& payload) { replies.push_back(payload); return true; };
    auto send = [&](const std::string& text) { auto request = CJsonValue::Parse(text); CHECK(request); if (request) service.Request(*player, *request, deliver); };
    auto wait = [&](const std::string& kind) {
        for (int i = 0; i < 2000; ++i) {
            service.Tick(*fixture.server.GetNetworkModule(), deliver);
            for (const auto& text : replies) { auto value = CJsonValue::Parse(text); if (value && value->Find("kind") && value->Find("kind")->AsString() == kind) return text; }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK(false); return std::string{};
    };
    send(R"({"request":1,"action":"begin","provider":"discord","password":"fixture-password"})");
    const auto authorized = CJsonValue::Parse(wait("authorize")); CHECK(authorized); if (!authorized) return;
    const auto state = authorized->Find("state")->AsString(); CHECK(state.size() == 32);
    replies.clear();
    send(R"({"request":2,"action":"complete","provider":"discord","state":"00000000000000000000000000000000","code":"fake"})");
    CHECK(requests == 0 && !replies.empty() && replies[0].find("authorization_expired") != std::string::npos);
    replies.clear();
    send("{\"request\":3,\"action\":\"complete\",\"provider\":\"discord\",\"state\":\"" + state + "\",\"code\":\"valid-code\"}");
    const auto terminal = CJsonValue::Parse(wait("result")); CHECK(terminal && terminal->Find("error")->AsString().empty());
    CHECK(requests == 2 && CAccountDataStore::IsSaveCommitted(CAccountDataStore::CurrentSaveFence()));
    std::string id; std::vector<SLinkedIdentity> links;
    CHECK(CAccountDataStore::GetIdentityState("link-fixture", id, links) && links.size() == 1 && links[0].subject == "987654321");
    replies.clear();
    send("{\"request\":4,\"action\":\"complete\",\"provider\":\"discord\",\"state\":\"" + state + "\",\"code\":\"valid-code\"}");
    CHECK(requests == 2 && !replies.empty() && replies[0].find("authorization_expired") != std::string::npos);
    service.ShutDown();
}

TEST(AccountLinkServiceRejectsUnpreparedProvidersAndUnsolicitedCallbacks)
{
    CServerTestAccess fixture; auto* player = fixture.Player(fixture.World()); std::vector<std::string> replies;
    const auto before = CAccountDataStore::SnapshotAccounts();
    auto deliver = [&](CPlayer&, const std::string& payload) { replies.push_back(payload); return true; };
    auto request = CJsonValue::Parse(R"({"request":1,"action":"complete","provider":"discord","state":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","code":"fake"})");
    CHECK(request); if (!request) return;
    fixture.server.AccountLinks().Request(*player, *request, deliver);
    CHECK(replies.size() == 2 && (replies[0].find("not_configured") != std::string::npos || replies[0].find("authorization_expired") != std::string::npos));
    CHECK(CAccountDataStore::SnapshotAccounts() == before);
}

TEST(ArchitectureCraftRejectionRepliesWithoutConsumingOrInventingReturns)
{
    CServerTestAccess fixture;
    auto* player = fixture.Player(fixture.World());
    const auto before = CAccountDataStore::GetInventory(player->GetProgressAccountName());
    CServerTestAccess::SendCraft(fixture, *player, {static_cast<uint8_t>(EPetalType::Basic),
        static_cast<uint8_t>(ERarity::Common), max_inventory_item_count + 5});
    auto messages = CServerTestAccess::QueuedMessages(*player);
    const auto result = std::find_if(messages.begin(), messages.end(), [](const auto& message) {
        return message.type == ServerMessage::Type::EconomyResult;
    });
    CHECK(result != messages.end());
    if (result != messages.end())
    {
        CHECK(result->craft_success == false && result->craft_consumed == 0);
        CHECK(result->craft_petal_type == static_cast<uint8_t>(EPetalType::Basic));
        CHECK(result->craft_items.empty());
    }
    CHECK(CAccountDataStore::GetInventory(player->GetProgressAccountName()) == before);
    CHECK(std::any_of(messages.begin(), messages.end(), [](const auto& message) {
        return message.type == ServerMessage::Type::Inventory;
    }));

    fixture.World().SetController(CreateWorldController(world_controller_keys::sandbox));
    CHECK(player->HasIsolatedProgress());
    player->m_send_buffer.clear(); player->m_send_offset = 0;
    CServerTestAccess::SendForge(fixture, *player, {static_cast<uint8_t>(EPetalType::Basic),
        static_cast<uint8_t>(ERarity::Super), 5});
    messages = CServerTestAccess::QueuedMessages(*player);
    CHECK(std::any_of(messages.begin(), messages.end(), [](const auto& message) {
        return message.type == ServerMessage::Type::EconomyResult && message.craft_success == false &&
               message.craft_consumed == 0 && message.craft_items.empty();
    }));
    CHECK(CAccountDataStore::GetInventory(player->GetAccountName()) == before);
}

TEST(ServerFailureExitCodesDistinguishStartupTickAndShutdownFromNormalStop)
{
    CServerTestAccess::CheckFailureExitCodes();
}

TEST(ServerGuiDisabledStartsAndStopsWithoutADisplay)
{
    const bool was_enabled = game_config::gui_console_enabled;
    game_config::gui_console_enabled = false;
    {
        CConsole console;
        IServerGuiModule gui(console);
        CHECK(gui.Init());
        gui.Tick(0.05f);
        gui.ShutDown();
        gui.ShutDown();
    }
    game_config::gui_console_enabled = was_enabled;
}
