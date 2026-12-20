#include "support/server_fixture.h"

using namespace runtime_test;

namespace
{
struct SExtensionTestHost : IPlayerDirectory, IChatDelivery, IPartyDelivery
{
    std::vector<std::unique_ptr<CPlayer>> players;
    std::vector<std::pair<std::uint32_t, SChatEntry>> delivered;
    std::unordered_map<std::uint32_t, SPartyState> party_delivered;
    CExtensionRuntime runtime;
    explicit SExtensionTestHost(std::function<void(CExtensionRuntime&)> configure = {})
    {
        Session(); std::string error;
        if (configure) configure(runtime);
        CHECK(runtime.Init(*this, *this, *this, error));
    }
    const std::vector<std::unique_ptr<CPlayer>>& GetPlayers() const override { return players; }
    CPlayer* FindPlayerById(std::uint32_t id) const override
    {
        for (const auto& player : players) if (player->GetId() == id) return player.get();
        return nullptr;
    }
    bool DeliverChat(CPlayer& player, const SChatEntry& entry) override
    { delivered.emplace_back(player.GetId(), entry); return true; }
    bool DeliverParty(CPlayer& player, const SPartyState& state) override
    { party_delivered.insert_or_assign(player.GetId(), state); return true; }
    CPlayer& Player(CGameWorld& world, std::uint32_t id, const std::string& name)
    {
        auto player = std::make_unique<CPlayer>(sf::TcpSocket{}, id, name);
        player->Authenticate(name); player->SetOwnedEntity(Spawn(world, EMobType::Bee));
        players.push_back(std::move(player)); return *players.back();
    }
    std::vector<std::uint32_t> Recipients() const
    {
        std::vector<std::uint32_t> ids;
        for (const auto& [id, entry] : delivered) ids.push_back(id);
        std::sort(ids.begin(), ids.end()); return ids;
    }
};
}

TEST(DummyReportsDoNotSurvivePlayerIdReuseAndLegacyUnqualifiedReportsAreDiscarded)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* first = fixture.Player(world, 1);
    auto* dummy = Spawn(world, EMobType::Dummy);
    dummy->TakeDamage(100.f, first->GetEntity(), EDamageType::Poison);
    auto state = MakeJsonObject(); CSnapshotWriter writer(state.get()); dummy->CaptureRuntimeSnapshot(writer);
    const auto* reports = json_object_get(state.get(), "reports");
    CHECK(json_array_size(reports) == 1);
    CHECK(CSnapshotReader(json_array_get(reports, 0)).UInt64("session_generation") == first->SessionGeneration());
    const auto old_generation = first->SessionGeneration();
    CHECK(fixture.server.GetNetworkModule()->KickPlayer(1, "fixture session replacement"));
    auto* second = fixture.Player(world, 1); CHECK(second->SessionGeneration() != old_generation);
    second->m_send_buffer.clear();
    dummy->Tick(30.f);
    CHECK(second->m_send_buffer.empty());
    std::string error;
    auto legacy = MakeJsonObject(); CSnapshotWriter legacy_writer(legacy.get());
    legacy_writer.Field("anchor_pos", dummy->Pos());
    legacy_writer.Node("reports", json_pack("[{s:i,s:f,s:b}]", "player_id", 1, "total_damage", 200.0, "pending", 1));
    CHECK(dummy->RestoreRuntimeSnapshot(CSnapshotReader(legacy.get()), 1, error));
    state = MakeJsonObject(); CSnapshotWriter restored_writer(state.get()); dummy->CaptureRuntimeSnapshot(restored_writer);
    CHECK(json_array_size(json_object_get(state.get(), "reports")) == 0);
}

TEST(NaturalSpawnPopulationIsInstanceScopedAndInvalidatesWithinTheSameTick)
{
    Session();
    struct SResolver final : IGameWorldResolver
    {
        CGameWorld* world;
        explicit SResolver(CGameWorld& value) : world(&value) {}
        CGameWorld* FindWorldById(std::uint32_t id) const override { return world->GetId() == id ? world : nullptr; }
        CGameWorld* GetMainWorld() const override { return world; }
        std::vector<CGameWorld*> GetWorlds() const override { return {world}; }
        std::vector<CGameWorld*> FindWorldsByMapName(const std::string&) const override { return {world}; }
        CGameWorld* CreateRoomGameWorld(int) override { return nullptr; }
        std::uint64_t GetTick() const override { return 0; }
    };
    CGameWorld first("data/maps/test.tmj", 1), second("data/maps/test.tmj", 1);
    first.SetController(nullptr); second.SetController(nullptr);
    first.ClearEntitiesForRestore(); second.ClearEntitiesForRestore();
    SResolver a(first), b(second); CNaturalSpawnPopulation left(a), right(b);
    auto* bee = Spawn(first, EMobType::Bee, ERarity::Eternal); bee->SetNaturallySpawned(true);
    std::unordered_set<int> types;
    left.Collect(types); CHECK(types.contains(static_cast<int>(EMobType::Bee)));
    right.Collect(types); CHECK(types.empty());
    bee->MarkForDestroy(); first.FlushEntityRemovals(); left.Invalidate();
    left.Collect(types); CHECK(types.empty());
    bee = Spawn(first, EMobType::Bee, ERarity::Eternal); bee->SetNaturallySpawned(true);
    left.Remember(*bee); left.Collect(types); CHECK(types.contains(static_cast<int>(EMobType::Bee)));
}

TEST(PartyPublicationUsesSessionAndEntityIdentityWithoutLeakingOtherWorldEntities)
{
    SExtensionTestHost host;
    CGameWorld first("data/maps/test.tmj", 401), second("data/maps/test.tmj", 402);
    first.SetController(nullptr); second.SetController(nullptr);
    host.runtime.AttachWorld(first, {true, false, false});
    host.runtime.AttachWorld(second, {true, false, false});
    auto& one = host.Player(first, 70000, "one"); auto& two = host.Player(first, 70001, "two");
    auto* party = host.runtime.Globals().Find<CPartyExtension>();
    CHECK(party->Invite(one, two)); CHECK(party->ConsumeInvite(two) == &one); CHECK(party->Accept(two, one));
    CHECK(party->PublishPlayerState(one));
    auto state = host.party_delivered.at(one.GetId());
    CHECK(state.members.size() == 2 && state.leader_generation == one.SessionGeneration());
    CHECK(state.members[1].has_entity && state.members[1].entity_generation == two.GetEntity()->Generation());
    CHECK(state.members[1].session_generation == two.SessionGeneration());
    auto* old_body = two.GetEntity();
    two.SetOwnedEntity(Spawn(second, EMobType::Bee));
    CHECK(party->PublishPlayerState(one));
    state = host.party_delivered.at(one.GetId());
    CHECK(state.members[1].world_id == second.GetId() && !state.members[1].has_entity);
    CHECK(state.members[1].entity_id == 0 && state.members[1].entity_generation == 0);
    two.SetOwnedEntity(old_body); two.DetachSocket();
    CHECK(party->PublishPlayerState(one));
    CHECK(!host.party_delivered.at(one.GetId()).members[1].connected);
    two.AttachSocket(sf::TcpSocket{});
    CHECK(party->PublishPlayerState(one));
    CHECK(host.party_delivered.at(one.GetId()).members[1].session_generation == two.SessionGeneration());
    auto saved = MakeJsonObject(); CSnapshotWriter writer(saved.get()); party->CaptureSnapshot(writer);
    party->BeginRestore(); std::string error;
    CHECK(party->RestoreSnapshot(CSnapshotReader(saved.get()), 1, error));
    CHECK(party->PublishPlayerState(one) && host.party_delivered.at(one.GetId()).members.size() == 2);
    auto stale = host.runtime.Globals().Find<IChatService>()->Submit(&first, {}, EChatFlag::Squad, two.GetId(), two.GetName(), "old session");
    host.players.erase(host.players.begin() + 1);
    auto& replacement = host.Player(first, 70001, "replacement");
    party->Refresh();
    CHECK(party->Members(one).size() == 1 && party->Members(replacement).size() == 1);
    host.delivered.clear(); host.runtime.Globals().Find<IChatService>()->Broadcast(stale);
    CHECK(host.delivered.empty());
}

TEST(ExtensionsShareGlobalWeatherButIsolateWorldSquadsAndStaleViews)
{
    SExtensionTestHost host;
    CGameWorld first("data/maps/test.tmj", 201), second("data/maps/test.tmj", 202);
    first.SetController(nullptr); second.SetController(nullptr);
    auto a = host.runtime.AttachWorld(first, {true, false, false});
    auto b = host.runtime.AttachWorld(second, {true, false, false});
    CHECK(a.Find<IWeatherDiurnalView>() == b.Find<IWeatherDiurnalView>());
    CHECK(a.Find<ISquadView>() != b.Find<ISquadView>());
    auto* weather = host.runtime.Globals().Find<CWeatherExtension>();
    const auto before = weather->GetWeatherDiurnalSnapshot();
    host.runtime.Tick(0.05f);
    CHECK_NEAR(weather->GetWeatherDiurnalSnapshot().simulation_seconds - before.simulation_seconds, 0.05, 0.00001);
    auto& one = host.Player(first, 1, "one"); auto& two = host.Player(first, 2, "two");
    auto& outsider = host.Player(second, 3, "outsider");
    auto* commands = host.runtime.Parties();
    CHECK(commands->Invite(one, outsider));
    CHECK(commands->ConsumeInvite(outsider) == &one); CHECK(commands->Accept(outsider, one));
    CHECK(a.Find<ISquadView>()->Members(one).size() == 1 && b.Find<ISquadView>()->Members(outsider).size() == 1);
    CHECK(host.runtime.Parties()->Members(one).size() == 2);
    CHECK(commands->Invite(one, two)); CHECK(commands->ConsumeInvite(two) == &one); CHECK(commands->Accept(two, one));
    CHECK(a.Find<ISquadView>()->Members(one).size() == 2);
    auto updated = host.runtime.AttachWorld(first, {true, true, true});
    CHECK(updated.Find<ISquadView>() == a.Find<ISquadView>());
    CHECK(updated.Find<ISquadView>()->Members(one).size() == 2);
    host.runtime.DetachWorld({first.GetId(), first.GetInstanceGeneration()});
    CHECK(a.Find<ISquadView>() == nullptr && a.Find<IChatService>() == nullptr);
    CHECK(b.Find<ISquadView>() != nullptr);
    host.runtime.ShutDown(); CHECK(b.Find<IChatService>() == nullptr);
}

TEST(ClientFeatureExtensionTopologyRetainsStateAndPublishesGlobalsOnce)
{
    struct CProbe : CExtension, IPlayerStateExtension
    {
        int kind, published = 0, value = 0; std::array<int, 3>& detached;
        CProbe(int k, std::array<int, 3>& counts) : kind(k), detached(counts) {}
        const SExtensionDescriptor& Descriptor() const override {
            static const std::array<SExtensionDescriptor, 3> values{{
                {"test.publisher", EExtensionScope::Server, 1}, {"test.retained", EExtensionScope::World, 1}, {"test.optional", EExtensionScope::World, 1}}};
            return values[kind];
        }
        bool PublishPlayerState(CPlayer&) override { ++published; return true; }
        void OnDetach() noexcept override { ++detached[kind]; }
    };
    std::array<int, 3> detached{};
    SExtensionTestHost host([&](CExtensionRuntime& runtime) {
        std::string error;
        for (int kind = 0; kind < 3; ++kind) CHECK(runtime.RegisterFactory(CProbe(kind, detached).Descriptor(),
            [&, kind](SWorldHandle, const SWorldExtensionConfig& config) -> std::unique_ptr<CExtension> {
                if (kind == 2 && !config.weather_spawns) return {};
                return std::make_unique<CProbe>(kind, detached);
            }, error));
    });
    CGameWorld world("data/maps/test.tmj", 802); world.SetController(nullptr); world.ConfigureExtensions({});
    auto view = host.runtime.AttachWorld(world, {}); auto* kept = view.Find<CProbe>(); CHECK(kept); if (!kept) return;
    kept->value = 42;
    auto& player = host.Player(world, 1, "feature-fixture");
    CHECK(host.runtime.PublishPlayerState(player));
    CHECK(kept->published == 1 && host.runtime.Globals().Find<CProbe>()->published == 1);
    host.runtime.AttachWorld(world, {false, false, true});
    CHECK(view.Find<CProbe>() == kept && kept->value == 42 && detached[1] == 0);
    host.runtime.AttachWorld(world, {});
    CHECK(view.Find<CProbe>() == kept && kept->value == 42 && detached[1] == 0 && detached[2] == 1);
}

TEST(RegisteredExtensionCapabilitiesTickMaintainAndPersistInBothScopes)
{
    class CCounter final : public CExtension, public ITickExtension, public IMaintainedExtension, public IPersistentExtension
    {
      public:
        explicit CCounter(bool world) : local(world) {}
        bool local; int ticks = 0, maintenance = 0;
        const SExtensionDescriptor& Descriptor() const override
        {
            static const SExtensionDescriptor global{"test.counter.global", EExtensionScope::Server, 1};
            static const SExtensionDescriptor world{"test.counter.world", EExtensionScope::World, 1};
            return local ? world : global;
        }
        void Tick(float) override { ++ticks; }
        void Refresh() override { ++maintenance; }
        void CaptureSnapshot(CSnapshotWriter& writer) const override { writer.Field("ticks", ticks); }
        bool RestoreSnapshot(const CSnapshotReader& reader, std::uint32_t version, std::string&) override
        { ticks = reader.Int("ticks"); return version == 1; }
    };
    SExtensionTestHost host([](CExtensionRuntime& runtime) {
        std::string error;
        CHECK(runtime.RegisterFactory(CCounter(false).Descriptor(), [](SWorldHandle, const SWorldExtensionConfig&) {
            return std::make_unique<CCounter>(false);
        }, error));
        CHECK(runtime.RegisterFactory(CCounter(true).Descriptor(), [](SWorldHandle, const SWorldExtensionConfig&) {
            return std::make_unique<CCounter>(true);
        }, error));
    });
    CGameWorld world("data/maps/test.tmj", 302); world.SetController(nullptr); world.ConfigureExtensions({});
    auto view = host.runtime.AttachWorld(world, {});
    auto* global = host.runtime.Globals().Find<CCounter>(); auto* local = view.Find<CCounter>();
    CHECK(global && local && global != local); if (!global || !local) return;
    host.runtime.Tick(0.05f);
    CHECK(global->ticks == 1 && local->ticks == 1);
    CHECK(global->maintenance == 1 && local->maintenance == 1);
    auto state = MakeJsonObject(); CSnapshotWriter writer(state.get()); host.runtime.CaptureSnapshot(writer);
    const auto* globals = json_object_get(state.get(), "globals");
    const auto saved_key = [&](std::string_view key) {
        for (size_t i = 0; i < json_array_size(globals); ++i)
            if (CSnapshotReader(json_array_get(globals, i)).String("key") == key) return true;
        return false;
    };
    CHECK(saved_key(global->Descriptor().key));
    CHECK(saved_key("extension.weather") && saved_key("extension.party"));
    host.runtime.Tick(0.05f);
    std::string error;
    CHECK(host.runtime.RestoreSnapshot(CSnapshotReader(state.get()), 1, {&world}, error));
    CHECK(global->ticks == 1 && local->ticks == 1);
    CHECK(!host.runtime.RegisterFactory(CCounter(true).Descriptor(), [](SWorldHandle, const SWorldExtensionConfig&) {
        return std::make_unique<CCounter>(true);
    }, error));
}

TEST(ExtensionDependenciesAttachInOrderAndRejectCyclesBeforeCallbacks)
{
    class CDependency final : public CExtension
    {
      public:
        std::string key; std::vector<std::string_view> dependencies; SExtensionDescriptor descriptor;
        std::vector<std::string>* order;
        CDependency(std::string name, std::vector<std::string_view> deps, std::vector<std::string>& output)
            : key(std::move(name)), dependencies(std::move(deps)),
              descriptor{key, EExtensionScope::Server, 1, dependencies}, order(&output) {}
        const SExtensionDescriptor& Descriptor() const override { return descriptor; }
        bool OnAttach(CExtensionContext&, std::string&) override { order->push_back(key); return true; }
    };
    std::vector<std::string> order;
    SExtensionTestHost host([&](CExtensionRuntime& runtime) {
        std::string error;
        CDependency dependent("test.second", {"test.first"}, order), first("test.first", {}, order);
        CHECK(runtime.RegisterFactory(dependent.Descriptor(), [&](SWorldHandle, const SWorldExtensionConfig&) {
            return std::make_unique<CDependency>("test.second", std::vector<std::string_view>{"test.first"}, order);
        }, error));
        CHECK(runtime.RegisterFactory(first.Descriptor(), [&](SWorldHandle, const SWorldExtensionConfig&) {
            return std::make_unique<CDependency>("test.first", std::vector<std::string_view>{}, order);
        }, error));
    });
    CHECK(order == (std::vector<std::string>{"test.first", "test.second"}));
    host.runtime.ShutDown(); order.clear();
    std::string error;
    CDependency a("test.cycle.a", {"test.cycle.b"}, order), b("test.cycle.b", {"test.cycle.a"}, order);
    CHECK(host.runtime.RegisterFactory(a.Descriptor(), [&](SWorldHandle, const SWorldExtensionConfig&) {
        return std::make_unique<CDependency>("test.cycle.a", std::vector<std::string_view>{"test.cycle.b"}, order);
    }, error));
    CHECK(host.runtime.RegisterFactory(b.Descriptor(), [&](SWorldHandle, const SWorldExtensionConfig&) {
        return std::make_unique<CDependency>("test.cycle.b", std::vector<std::string_view>{"test.cycle.a"}, order);
    }, error));
    CHECK(!host.runtime.Init(host, host, host, error));
    CHECK(error.find("cycle") != std::string::npos && order.empty());
}

TEST(ExtensionOptionalRestoreExplicitlyResetsMissingStateAndRejectsRequiredLoss)
{
    class COptional final : public CExtension, public IPersistentExtension
    {
      public:
        int value = 17;
        const SExtensionDescriptor& Descriptor() const override
        { static const SExtensionDescriptor descriptor{"test.optional", EExtensionScope::Server, 1, {}, false}; return descriptor; }
        void CaptureSnapshot(CSnapshotWriter& writer) const override { writer.Field("value", value); }
        bool RestoreSnapshot(const CSnapshotReader& reader, uint32_t version, std::string&) override
        { value = reader.Int("value"); return version == 1; }
        bool RestoreDefaultState(std::string&) override { value = 17; return true; }
    };
    SExtensionTestHost host([](CExtensionRuntime& runtime) {
        std::string error;
        CHECK(runtime.RegisterFactory(COptional{}.Descriptor(), [](SWorldHandle, const SWorldExtensionConfig&) {
            return std::make_unique<COptional>();
        }, error));
    });
    auto snapshot = MakeJsonObject(); CSnapshotWriter writer(snapshot.get()); host.runtime.CaptureSnapshot(writer);
    auto* optional = host.runtime.Globals().Find<COptional>(); CHECK(optional != nullptr); if (!optional) return;
    auto* globals = json_object_get(snapshot.get(), "globals");
    for (size_t i = 0; i < json_array_size(globals); ++i)
        if (CSnapshotReader(json_array_get(globals, i)).String("key") == "test.optional") { json_array_remove(globals, i); break; }
    optional->value = 99;
    std::string error;
    CHECK(host.runtime.RestoreSnapshot(CSnapshotReader(snapshot.get()), 1, {}, error));
    CHECK(optional->value == 17);
    auto unknown = MakeJsonObject(); CSnapshotWriter unknown_writer(unknown.get());
    unknown_writer.Field("key", "test.removed.optional"); unknown_writer.Field("version", 1u);
    unknown_writer.Field("required", false); unknown_writer.Node("data", json_object());
    AppendJson(globals, unknown.release());
    CHECK(host.runtime.RestoreSnapshot(CSnapshotReader(snapshot.get()), 1, {}, error));
    json_object_set_new(json_array_get(globals, json_array_size(globals) - 1), "required", json_true());
    CHECK(!host.runtime.RestoreSnapshot(CSnapshotReader(snapshot.get()), 1, {}, error));
    CHECK(error.find("Unknown required") != std::string::npos);
    json_array_clear(globals);
    CHECK(!host.runtime.RestoreSnapshot(CSnapshotReader(snapshot.get()), 1, {}, error));
    CHECK(error.find("Missing required") != std::string::npos);
}

TEST(ExtensionSelfDetachWaitsUntilDispatchCompletes)
{
    class CDetach final : public CExtension, public ITickExtension
    {
      public:
        CExtensionRuntime& runtime; SWorldHandle world; bool& finished; bool& detached;
        CDetach(CExtensionRuntime& r, SWorldHandle w, bool& f, bool& d) : runtime(r), world(w), finished(f), detached(d) {}
        const SExtensionDescriptor& Descriptor() const override
        { static const SExtensionDescriptor descriptor{"test.detach", EExtensionScope::World, 1}; return descriptor; }
        void Tick(float) override
        { runtime.DetachWorld(world); CHECK(!detached); finished = true; }
        void OnDetach() noexcept override { CHECK(finished); detached = true; }
    };
    bool finished = false, detached = false;
    SExtensionTestHost host([&](CExtensionRuntime& runtime) {
        std::string error;
        CDetach prototype(runtime, {}, finished, detached);
        CHECK(runtime.RegisterFactory(prototype.Descriptor(), [&](SWorldHandle world, const SWorldExtensionConfig&) {
            return std::make_unique<CDetach>(runtime, world, finished, detached);
        }, error));
    });
    CGameWorld world("data/maps/test.tmj", 303); world.SetController(nullptr); world.ConfigureExtensions({});
    const auto view = host.runtime.AttachWorld(world, {});
    CHECK(view.Find<CDetach>() != nullptr);
    host.runtime.Tick(0.05f);
    CHECK(finished && detached && view.Find<CDetach>() == nullptr);
}

TEST(WhisperCommandsHonorMuteAndChatHistoryCapturesSessionIdentity)
{
    SExtensionTestHost host;
    CGameWorld world("data/maps/test.tmj", 301);
    world.SetController(nullptr);
    auto& sender = host.Player(world, 1, "whisper-sender");
    auto& target = host.Player(world, 2, "whisper-target");
    sender.MuteFor(60.f);
    CHECK(host.runtime.HandleCommand(sender, {"whisper", "whisper-target", "must-not-deliver"}));
    for (const auto& [id, entry] : host.delivered)
    { CHECK(id != target.GetId()); CHECK(entry.flag != EChatFlag::Whisper); }
    sender.Unmute(); host.delivered.clear();
    auto* chat = host.runtime.Globals().Find<IChatService>();
    const auto entry = chat->Submit(&world, {}, EChatFlag::Global, sender.GetId(), sender.GetName(), "identity");
    CHECK(entry.sender_session == sender.SessionRef());
}

TEST(SquadQueriesAreReadOnlyAndMembershipRejectsRecycledSessions)
{
    SExtensionTestHost host;
    CGameWorld world("data/maps/test.tmj", 203); world.SetController(nullptr);
    auto view = host.runtime.AttachWorld(world, {true, false, false});
    auto& first = host.Player(world, 1, "first"); auto& second = host.Player(world, 2, "second");
    auto* squads = host.runtime.Globals().Find<CPartyExtension>();
    CHECK(squads->Invite(first, second)); CHECK(squads->ConsumeInvite(second) == &first); CHECK(squads->Accept(second, first));
    auto before = MakeJsonObject(); CSnapshotWriter before_writer(before.get()); squads->CaptureSnapshot(before_writer);
    for (int i = 0; i < 10; ++i) { CHECK(squads->Members(first).size() == 2); CHECK(squads->RootId(second) == 1); }
    auto after = MakeJsonObject(); CSnapshotWriter after_writer(after.get()); squads->CaptureSnapshot(after_writer);
    CHECK(json_equal(before.get(), after.get()));
    CHECK(squads->Invite(first, second));
    host.players.erase(host.players.begin() + 1);
    auto& replacement = host.Player(world, 2, "replacement");
    CHECK(squads->ConsumeInvite(replacement) == nullptr);
    CHECK(squads->Members(first).size() == 1);
    CHECK(squads->Members(replacement).size() == 1);
    squads->Refresh();
    CHECK(squads->Members(first).size() == 1 && squads->RootId(replacement) == 2);
    CHECK(squads->Invite(first, replacement)); CHECK(squads->ConsumeInvite(replacement) == &first);
    CHECK(squads->Accept(replacement, first));
    host.players.erase(host.players.begin());
    auto& new_leader_id = host.Player(world, 1, "new-leader-id");
    squads->Refresh();
    CHECK(squads->Members(new_leader_id).size() == 1);
    CHECK(squads->Members(replacement).size() == 1 && squads->RootId(replacement) == 2);
}

TEST(ChatExtensionPreservesChannelRoutingAndNeverLeaksUnavailableSquadChat)
{
    SExtensionTestHost host;
    CGameWorld world("data/maps/test.tmj", 204), other("data/maps/test.tmj", 205);
    world.SetController(nullptr); other.SetController(nullptr);
    auto scope = host.runtime.AttachWorld(world, {true, false, false});
    host.runtime.AttachWorld(other, {false, false, false});
    auto& first = host.Player(world, 1, "First"); auto& second = host.Player(world, 2, "Second");
    auto& remote = host.Player(other, 3, "Remote");
    auto* chat = host.runtime.Globals().Find<IChatService>();
    chat->HandleMessage(first, EChatFlag::Global, "hello");
    CHECK(host.Recipients() == (std::vector<std::uint32_t>{1, 2, 3})); host.delivered.clear();
    chat->HandleMessage(first, EChatFlag::Local, "nearby");
    CHECK(host.Recipients() == (std::vector<std::uint32_t>{1, 2})); host.delivered.clear();
    CHECK(host.runtime.HandleCommand(first, {"whisper", "remote", "private"}));
    CHECK(host.Recipients() == (std::vector<std::uint32_t>{1, 3})); host.delivered.clear();
    CHECK(chat->History().size() == 2); // 私聊保留原有不入公共历史的规则。
    CHECK(host.runtime.HandleCommand(first, {"invite", "second"})); host.delivered.clear();
    CHECK(host.runtime.HandleCommand(second, {"invite", "accept"})); host.delivered.clear();
    CHECK(host.runtime.HandleCommand(first, {"sq", "group-only"}));
    CHECK(host.Recipients() == (std::vector<std::uint32_t>{1, 2})); host.delivered.clear();
    chat->HandleMessage(first, EChatFlag::Squad, "raw-group-only");
    CHECK(host.Recipients() == (std::vector<std::uint32_t>{1, 2})); host.delivered.clear();
    CHECK(host.runtime.HandleCommand(remote, {"sq", "do-not-broadcast"}));
    CHECK(host.Recipients() == (std::vector<std::uint32_t>{3}));
    CHECK(host.delivered.front().second.flag == EChatFlag::Server);
    CHECK(host.delivered.front().second.message.find("do-not-broadcast") == std::string::npos); host.delivered.clear();
    first.MuteFor(10.f); chat->HandleMessage(first, EChatFlag::Global, "muted");
    CHECK(host.Recipients() == (std::vector<std::uint32_t>{1})); host.delivered.clear();
    chat->Broadcast(chat->Submit(&world, {}, EChatFlag::Server, 0, "Server", "world-only"));
    CHECK(host.Recipients() == (std::vector<std::uint32_t>{1, 2})); host.delivered.clear();
    CHECK(host.runtime.Parties()->Leave(second));
    CHECK(scope.Find<ISquadView>()->Members(first).size() == 1);
}

TEST(ExtensionControllerReplacementDoesNotDestroySquads)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    auto* first = fixture.Player(world, 1); auto* second = fixture.Player(world, 2);
    auto* commands = fixture.server.Extensions().Parties();
    CHECK(commands != nullptr); if (!commands) return;
    CHECK(commands->Invite(*first, *second)); CHECK(commands->ConsumeInvite(*second) == first); CHECK(commands->Accept(*second, *first));
    const auto* view = world.Extensions().Find<ISquadView>();
    world.SetController(CreateWorldController(world_controller_keys::pvp));
    CHECK(view == world.Extensions().Find<ISquadView>() && view->Members(*first).size() == 2);
    world.SetController(nullptr);
    CHECK(view->Members(*first).size() == 2);
}

TEST(ExtensionSnapshotRoundTripAndLegacyControllerWeatherMigration)
{
    CServerTestAccess fixture;
    auto& world = fixture.World();
    world.SetController(CreateWorldController(world_controller_keys::open));
    auto* first = fixture.Player(world, 1); auto* second = fixture.Player(world, 2);
    auto* squads = fixture.server.Extensions().Parties();
    CHECK(squads->Invite(*first, *second)); CHECK(squads->ConsumeInvite(*second) == first); CHECK(squads->Accept(*second, *first));
    std::string error;
    auto* weather = fixture.server.Extensions().Globals().Find<CWeatherExtension>();
    CHECK(weather->ForceWeather(EWeatherType::Rain, 0.7f, error));
    const auto path = Session().directory / "extensions.json";
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto root = LoadJsonFile(path, error); CHECK(root != nullptr); if (!root) return;
    json_t* sections = json_object_get(root.get(), "sections");
    CHECK(json_object_get(sections, "weather_diurnal") == nullptr);
    CHECK(json_object_get(sections, "extensions") != nullptr);
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, path, error));
    auto reconnect = [&]() {
        first = fixture.server.GetNetworkModule()->FindPlayerById(1);
        second = fixture.server.GetNetworkModule()->FindPlayerById(2);
        CHECK(first && second); if (!first || !second) return;
        first->AttachSocket(sf::TcpSocket{}); second->AttachSocket(sf::TcpSocket{});
    };
    reconnect();
    CHECK(world.Extensions().Find<ISquadView>()->Members(*first).size() == 2);
    CHECK(weather->IsWeatherForced());

    // 模拟旧版将队伍保存在控制器中的格式。
    json_object_set_new(root.get(), "container_version", json_integer(1));
    json_object_set_new(json_object_get(sections, "players"), "version", json_integer(1));
    json_t* extensions = json_object_get(json_object_get(sections, "extensions"), "data");
    json_t* weather_record = nullptr;
    json_t* party_record = nullptr;
    auto* globals = json_object_get(extensions, "globals");
    for (size_t i = 0; i < json_array_size(globals); ++i)
    {
        auto* record = json_array_get(globals, i);
        const auto key = CSnapshotReader(record).String("key");
        if (key == CWeatherExtension{}.Descriptor().key) weather_record = record;
        if (key == "extension.party") party_record = record;
    }
    CHECK(weather_record && party_record); if (!weather_record || !party_record) return;
    json_object_set(sections, "weather_diurnal", weather_record);
    json_t* worlds = SavedWorlds(root.get());
    for (size_t i = 0; i < json_array_size(worlds); ++i)
    {
        json_t* saved_world = json_array_get(worlds, i);
        json_object_del(saved_world, "extension_config");
        CSnapshotReader world_reader(saved_world);
        json_t* controller = json_object_get(saved_world, "controller");
        if (!json_is_object(controller)) continue;
        if (world_reader.UInt32("world_id") == world.GetId())
            json_object_set_new(controller, "type", json_string("world_controller.weather_diurnal_open"));
        if (world_reader.UInt32("world_id") == world.GetId())
        {
            auto* data = json_object_get(party_record, "data");
            json_object_set(json_object_get(controller, "data"), "squads", json_object_get(data, "squads"));
        }
    }
    json_object_del(sections, "extensions");
    const auto legacy_path = Session().directory / "legacy-extensions.json";
    CHECK(WriteJsonAtomically(legacy_path, root.get(), error));
    CHECK(CHotReloadSnapshotService::Restore(fixture.server, legacy_path, error));
    reconnect();
    CHECK(world.GetController()->SnapshotKey() == world_controller_keys::open);
    CHECK(world.ExtensionConfig().weather_spawns && world.ExtensionConfig().weather_visuals);
    CHECK(world.Extensions().Find<ISquadView>()->Members(*first).size() == 2);
    CHECK(weather->IsWeatherForced());
}

TEST(ExtensionSnapshotFailureRollsBackWorldBindingsAndState)
{
    CServerTestAccess fixture;
    auto& world = fixture.World(); auto* player = fixture.Player(world);
    const auto owner = player->GetEntity()->GetHandle();
    const auto config = world.ExtensionConfig();
    const auto path = Session().directory / "invalid-extensions.json";
    std::string error;
    CHECK(CHotReloadSnapshotService::Capture(fixture.server, path, error));
    auto root = LoadJsonFile(path, error); CHECK(root != nullptr); if (!root) return;
    json_t* data = json_object_get(json_object_get(json_object_get(root.get(), "sections"), "extensions"), "data");
    json_t* instance = json_array_get(json_object_get(json_array_get(json_object_get(data, "worlds"), 0), "instances"), 0);
    CHECK(instance != nullptr); if (!instance) return;
    json_object_set_new(instance, "key", json_string("extension.does_not_exist"));
    CHECK(WriteJsonAtomically(path, root.get(), error));
    CHECK(!CHotReloadSnapshotService::Restore(fixture.server, path, error));
    CHECK(!error.empty());
    CHECK(world.ResolveEntity(owner) != nullptr && world.ExtensionConfig() == config);
    CHECK(world.Extensions().Find<ISquadView>() != nullptr);
}

TEST(SquadSnapshotValidationIsAtomicAndRejectsMissingOrCyclicState)
{
    SExtensionTestHost host;
    CGameWorld world("data/maps/test.tmj", 206); world.SetController(nullptr);
    auto view = host.runtime.AttachWorld(world, {true, false, false});
    auto& one = host.Player(world, 1, "one"); auto& two = host.Player(world, 2, "two");
    auto* squads = host.runtime.Globals().Find<CPartyExtension>();
    CHECK(squads->Invite(one, two)); CHECK(squads->ConsumeInvite(two) == &one); CHECK(squads->Accept(two, one));
    auto saved = MakeJsonObject(); CSnapshotWriter writer(saved.get()); squads->CaptureSnapshot(writer);
    std::string error;
    auto invalid = MakeJsonObject();
    CHECK(!squads->RestoreSnapshot(CSnapshotReader(invalid.get()), 1, error));
    CHECK(!squads->RestoreSnapshot(CSnapshotReader(nullptr), 1, error));
    for (int mode = 0; mode < 3; ++mode)
    {
        invalid.reset(json_deep_copy(saved.get()));
        json_t* members = json_object_get(invalid.get(), "squads");
        json_t* first = json_array_get(members, 0);
        if (mode == 0) json_object_set_new(first, "parent_id", json_integer(2));
        if (mode == 1) json_object_set_new(first, "parent_id", json_integer(999));
        if (mode == 2) json_object_set_new(first, "session_generation", json_integer(0));
        CHECK(!squads->RestoreSnapshot(CSnapshotReader(invalid.get()), 1, error));
        CHECK(!error.empty());
        CHECK(squads->Members(one).size() == 2 && squads->RootId(two) == 1);
    }
}
