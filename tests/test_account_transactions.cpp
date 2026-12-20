#include "test_framework.h"
#include "fixture_directory.h"
#include "Server/Persistence/account_store.h"
#include "Engine/json_value.h"
#include "Shared/game_config.h"
#include "Shared/tools.h"
#include "Server/Persistence/economy_codec.h"
#include "Server/Persistence/character_state_codec.h"
#include <climits>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>

namespace
{
TEST(FixtureDirectoriesAreExclusiveAndCleanedAfterSuccess)
{
    std::filesystem::path first;
    {
        test::FixtureDirectory outer{"isolation"};
        first = outer.path;
        std::ofstream(first / "marker") << "owned by first";
        {
            test::FixtureDirectory inner{"isolation"};
            CHECK(inner.path != first);
            CHECK(std::filesystem::is_empty(inner.path));
        }
        CHECK(std::filesystem::exists(first / "marker"));
    }
    CHECK(!std::filesystem::exists(first));
}

constexpr auto basic = static_cast<uint8_t>(EPetalType::Basic);
constexpr auto unique_rarity = static_cast<uint8_t>(ERarity::Unique);
constexpr auto super_rarity = static_cast<uint8_t>(ERarity::Super);

std::string Read(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void Write(const std::filesystem::path& path, const std::string& text)
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
    CHECK(static_cast<bool>(file));
}

struct Store
{
    test::FixtureDirectory fixture{"account-transactions"};
    const std::filesystem::path& directory = fixture.path;
    std::filesystem::path accounts = directory / "accounts.json", legacy = directory / "unique.json";
    bool loaded = false;
    std::string error;
    Store() { game_config::account_backend = "json"; }
    ~Store() { if (loaded) CAccountDataStore::ShutDown(); }
    bool Load()
    {
        loaded = CAccountDataStore::Load(accounts, &error);
        CHECK(loaded);
        return loaded;
    }
    void Close()
    {
        CHECK(CAccountDataStore::ShutDown(&error)); loaded = false;
    }
    void Register(const std::string& name)
    {
        CHECK(CAccountDataStore::CommitRegistration(name, "offline-test-hash", "", "127.0.0.1", &error));
    }
    void New()
    {
        CHECK(Load()); CHECK(CAccountDataStore::InitializeUniqueOwnership(legacy, &error));
        Register("owner"); Register("getter");
    }
};

std::string LegacyAccounts(int count = 1, bool equipped = false)
{
    const auto item = "{\"type\":" + std::to_string(basic) + ",\"rarity\":" +
        std::to_string(unique_rarity) + ",\"count\":" + std::to_string(count) + "}";
    return "{\"accounts\":[{\"name\":\"owner\",\"password\":\"fixture\",\"inventory\":[" +
        (equipped ? std::string{} : item) + "],\"slots\":[" + (equipped ? item : std::string{}) + "]}]}";
}

std::string LegacyRegistry(const std::string& owner = "owner", bool duplicate = false)
{
    const auto record = "{\"type\":" + std::to_string(basic) + ",\"cost\":5,\"owner\":\"" + owner + "\"}";
    return "{\"version\":1,\"owners\":[" + record + (duplicate ? "," + record : "") + "]}";
}
}

TEST(AccountTransactionUniqueTransferPersistsOneCompleteState)
{
    Store store; store.New();
    CAccountDataStore::AddItem("owner", basic, super_rarity, 5);
    CHECK(CAccountDataStore::ExchangeUniquePetal("owner", 5, basic, nullptr, &store.error));
    CHECK(CAccountDataStore::HasItem("owner", basic, unique_rarity));
    CAccountDataStore::AddItem("getter", basic, super_rarity, 5);
    CHECK(CAccountDataStore::ExchangeUniquePetal("getter", 5, basic, nullptr, &store.error));
    CHECK(!CAccountDataStore::HasItem("owner", basic, unique_rarity));
    CHECK(CAccountDataStore::HasItem("owner", basic, super_rarity, 4));
    CHECK(CAccountDataStore::HasItem("getter", basic, unique_rarity));
    CHECK(!CAccountDataStore::HasItem("getter", basic, super_rarity));
    CHECK(CAccountDataStore::Flush(&store.error));
    // Recover exactly the already-published snapshot, with no registry shutdown.
    const auto checkpoint = store.directory / "crash-checkpoint.json";
    std::filesystem::copy_file(store.accounts, checkpoint);
    store.Close(); store.accounts = checkpoint;
    if (!store.Load()) return;
    Write(store.legacy, "This obsolete sidecar must not be loaded again.");
    CHECK(CAccountDataStore::InitializeUniqueOwnership(store.legacy, &store.error));
    const auto* owner = CAccountDataStore::FindUniqueOwner(EPetalType::Basic);
    CHECK(owner && owner->owner == "getter" && owner->cost == 5);
    CHECK(CAccountDataStore::HasItem("getter", basic, unique_rarity));
    CHECK(!CAccountDataStore::HasItem("owner", basic, unique_rarity));
}

TEST(AccountTransactionLegacyOwnershipMigratesEquippedItemsOnce)
{
    Store store;
    Write(store.accounts, LegacyAccounts(1, true)); Write(store.legacy, LegacyRegistry());
    const auto original_registry = Read(store.legacy);
    if (!store.Load()) return;
    CHECK(CAccountDataStore::InitializeUniqueOwnership(store.legacy, &store.error));
    const auto* record = CAccountDataStore::FindUniqueOwner(EPetalType::Basic);
    CHECK(record && record->owner == "owner" && record->cost == 5);
    CHECK(Read(store.legacy) == original_registry);
    store.Register("getter");
    CAccountDataStore::AddItem("getter", basic, super_rarity, 5);
    SUniquePetalExchangeResult result;
    CHECK(CAccountDataStore::ExchangeUniquePetal("getter", 5, basic, &result, &store.error));
    CHECK(!result.account_mutations.empty());
    if (!result.account_mutations.empty()) CHECK(result.account_mutations.front().cleared_primary_slots == std::vector<uint8_t>{0});
    const auto slots = CAccountDataStore::GetSlots("owner");
    CHECK(!slots.empty() && slots.front().petal_type == 0);
    CHECK(CAccountDataStore::Flush(&store.error));
    store.Close();
    if (!store.Load()) return;
    CHECK(CAccountDataStore::InitializeUniqueOwnership(store.legacy, &store.error));
    CHECK(CAccountDataStore::FindUniqueOwner(EPetalType::Basic)->owner == "getter");
}

TEST(AccountTransactionRejectsAmbiguousLegacyOwnershipWithoutGuessing)
{
    for (int scenario = 0; scenario < 4; ++scenario)
    {
        Store store;
        Write(store.accounts, LegacyAccounts(scenario == 2 ? 2 : 1));
        if (scenario != 3) Write(store.legacy, LegacyRegistry(scenario == 1 ? "missing" : "owner", scenario == 0));
        const auto original_accounts = Read(store.accounts), original_registry = Read(store.legacy);
        if (!store.Load()) continue;
        CHECK(!CAccountDataStore::InitializeUniqueOwnership(store.legacy, &store.error));
        CHECK(!store.error.empty());
        CHECK(CAccountDataStore::UniqueOwners().empty());
        CHECK(Read(store.accounts) == original_accounts);
        CHECK(Read(store.legacy) == original_registry);
    }
}

TEST(AccountTransactionRejectedTransferRestoresLedgerAndAllItems)
{
    Store store; store.New();
    CAccountDataStore::AddItem("owner", basic, super_rarity, 5);
    CHECK(CAccountDataStore::ExchangeUniquePetal("owner", 5, basic, nullptr, &store.error));
    const auto before = CAccountDataStore::SnapshotAccounts();
    CHECK(!CAccountDataStore::ExchangeUniquePetal("getter", 5, basic, nullptr, &store.error));
    CHECK(CAccountDataStore::SnapshotAccounts() == before);
    CHECK(CAccountDataStore::FindUniqueOwner(EPetalType::Basic)->owner == "owner");
    CHECK(CAccountDataStore::SandboxCloneAccount("@sandbox:test", "owner"));
    CHECK(!CAccountDataStore::ExchangeUniquePetal("@sandbox:test", 0, basic, nullptr, &store.error));
    CHECK(CAccountDataStore::FindUniqueOwner(EPetalType::Basic)->owner == "owner");
}

TEST(AccountTransactionMigrationInvalidatesPreviouslyCapturedAccountRecords)
{
    Store store; if (!store.Load()) return;
    store.Register("owner");
    CAccountDataStore::AddItem("owner", basic, unique_rarity, 1);
    CHECK(CAccountDataStore::Flush(&store.error));
    Write(store.legacy, LegacyRegistry());
    CHECK(CAccountDataStore::InitializeUniqueOwnership(store.legacy, &store.error));
    store.Close();
    if (!store.Load()) return;
    const auto* owner = CAccountDataStore::FindUniqueOwner(EPetalType::Basic);
    CHECK(owner && owner->owner == "owner");
    CHECK(CAccountDataStore::HasItem("owner", basic, unique_rarity));
}

TEST(AccountTransactionSameOwnerKeepsOneUniqueAndRefundsPreviousCost)
{
    Store store; store.New();
    CAccountDataStore::AddItem("owner", basic, super_rarity, 6);
    CHECK(CAccountDataStore::ExchangeUniquePetal("owner", 5, basic, nullptr, &store.error));
    CHECK(CAccountDataStore::ExchangeUniquePetal("owner", 5, basic, nullptr, &store.error));
    CHECK(CAccountDataStore::UniqueOwners().size() == 1);
    CHECK(CAccountDataStore::HasItem("owner", basic, unique_rarity, 1));
    CHECK(!CAccountDataStore::HasItem("owner", basic, unique_rarity, 2));
    CHECK(!CAccountDataStore::HasItem("owner", basic, super_rarity));
    CHECK(CAccountDataStore::Flush(&store.error));
    store.Close(); CHECK(store.Load());
}

TEST(AccountTransactionFailedDiskPublishRetainsCompletePreviousGeneration)
{
    Store store; store.New();
    CAccountDataStore::AddItem("owner", basic, super_rarity, 5);
    CAccountDataStore::AddItem("getter", basic, super_rarity, 5);
    CHECK(CAccountDataStore::ExchangeUniquePetal("owner", 5, basic, nullptr, &store.error));
    CHECK(CAccountDataStore::Flush(&store.error));
    const auto published = Read(store.accounts);
    const std::filesystem::path blocked = store.accounts.string() + ".tmp";
    CHECK(std::filesystem::create_directory(blocked));
    CHECK(CAccountDataStore::ExchangeUniquePetal("getter", 5, basic, nullptr, &store.error));
    CHECK(!CAccountDataStore::Flush(&store.error));
    CHECK(Read(store.accounts) == published);
    CHECK(std::filesystem::remove(blocked));
    CHECK(CAccountDataStore::Flush(&store.error));
    store.Close();
    if (!store.Load()) return;
    const auto* owner = CAccountDataStore::FindUniqueOwner(EPetalType::Basic);
    CHECK(owner && owner->owner == "getter");
    CHECK(CAccountDataStore::HasItem("getter", basic, unique_rarity));
    CHECK(!CAccountDataStore::HasItem("owner", basic, unique_rarity));
}

namespace
{
SAccountAuthResult RegisterRecoveryUser(Store& store, const std::string& device = std::string(32, 'a'))
{
    SAccountAuthWork work;
    CHECK(CAccountDataStore::PrepareAuthentication("secured", "offline-password", "", "127.0.0.1", true,
                                                   work, &store.error, device));
    auto result = CAccountDataStore::ExecuteAuthentication(std::move(work));
    CHECK(result.success && result.recovery_token.size() == 64);
    CHECK(CAccountDataStore::CommitRegistration(result, &store.error));
    CHECK(CAccountDataStore::CommitRecoveryCredential(result, &store.error));
    CHECK(CAccountDataStore::Flush(&store.error));
    return result;
}
}

TEST(AccountRecoveryRejectsSharedIpAndAcceptsOnlyVerifiedCredential)
{
    Store store; store.New();
    const auto issued = RegisterRecoveryUser(store);
    SAccountAuthWork work;
    CHECK(!CAccountDataStore::PrepareAuthentication("secured", "", "", "127.0.0.1", false, work, &store.error));
    CHECK(CAccountDataStore::PrepareAuthentication("secured", "wrong-password", "", "127.0.0.1", false, work, &store.error));
    CHECK(!CAccountDataStore::ExecuteAuthentication(std::move(work)).success);
    CHECK(CAccountDataStore::PrepareAuthentication("secured", "", "", "192.0.2.42", false, work, &store.error,
                                                   issued.device_id, issued.recovery_token));
    auto resumed = CAccountDataStore::ExecuteAuthentication(std::move(work));
    CHECK(resumed.success && resumed.recovery_verified && !resumed.password_verified);
    CHECK(CAccountDataStore::CommitLogin(resumed, &store.error));
    CHECK(CAccountDataStore::CommitRecoveryCredential(resumed, &store.error));
    CHECK(!CAccountDataStore::PrepareAuthentication("secured", "", "", "127.0.0.1", false, work, &store.error,
                                                    std::string(32, 'b'), issued.recovery_token));
    CHECK(CAccountDataStore::PrepareAuthentication("secured", "", "", "127.0.0.1", false, work, &store.error,
                                                   issued.device_id, std::string(64, '0')));
    CHECK(!CAccountDataStore::ExecuteAuthentication(std::move(work)).success);
}

TEST(AccountIdentityLinksPersistAndCannotCrossAccountsOrTemporaryInventories)
{
    Store store; store.New(); std::string owner, getter; std::vector<SLinkedIdentity> links;
    CHECK(CAccountDataStore::GetIdentityState("owner", owner, links));
    CHECK(CAccountDataStore::GetIdentityState("getter", getter, links));
    CHECK(owner.size() == 32 && getter.size() == 32 && owner != getter);
    SLinkedIdentity discord{"discord", "fixture-app", "123456789", "测试账户", 1700000000};
    CHECK(!CAccountDataStore::LinkIdentity("owner", getter, "offline-test-hash", discord, &store.error));
    CHECK(!CAccountDataStore::LinkIdentity("owner", owner, "wrong-proof", discord, &store.error));
    CHECK(CAccountDataStore::LinkIdentity("owner", owner, "offline-test-hash", discord, &store.error));
    CHECK(CAccountDataStore::LinkIdentity("owner", owner, "offline-test-hash", discord, &store.error));
    CHECK(!CAccountDataStore::LinkIdentity("getter", getter, "offline-test-hash", discord, &store.error));
    CHECK(CAccountDataStore::SandboxCloneAccount("@sandbox:identity-test", "owner"));
    std::string temporary; CHECK(!CAccountDataStore::GetIdentityState("@sandbox:identity-test", temporary, links));
    for (const auto& account : CAccountDataStore::SnapshotAccounts())
        if (account.name.starts_with("@sandbox:")) CHECK(account.account_id.empty() && account.linked_identities.empty());
    CHECK(CAccountDataStore::Flush()); store.Close(); CHECK(store.Load());
    std::string reloaded; CHECK(CAccountDataStore::GetIdentityState("owner", reloaded, links));
    CHECK(reloaded == owner && links.size() == 1 && links.front() == discord);
    CHECK(CAccountDataStore::UnlinkIdentity("owner", owner, "offline-test-hash", "discord", &store.error));
    CHECK(CAccountDataStore::LinkIdentity("getter", getter, "offline-test-hash", discord, &store.error));
    CHECK(CAccountDataStore::Flush()); store.Close(); CHECK(store.Load());
    CHECK(CAccountDataStore::GetIdentityState("owner", reloaded, links) && links.empty());
    CHECK(CAccountDataStore::GetIdentityState("getter", reloaded, links) && links.size() == 1);
}

TEST(AccountIdentityRejectsDuplicateIdsAndExternalBindingsDuringImport)
{
    Store store; store.New(); const auto original = CAccountDataStore::SnapshotAccounts();
    auto broken = original; broken[1].account_id = broken[0].account_id;
    CHECK(!CAccountDataStore::ImportAccounts(broken, &store.error));
    CHECK(CAccountDataStore::SnapshotAccounts() == original);
    broken = original;
    const SLinkedIdentity identity{"qq", "fixture-app", std::string(32, 'a'), "QQ", 1700000000};
    broken[0].linked_identities = {identity}; broken[1].linked_identities = {identity};
    CHECK(!CAccountDataStore::ImportAccounts(broken, &store.error));
    CHECK(CAccountDataStore::SnapshotAccounts() == original);
}

TEST(AccountRecoveryPersistsVerifierAndRevocationClosesWorkerRace)
{
    Store store; store.New();
    const auto issued = RegisterRecoveryUser(store);
    CHECK(CAccountDataStore::Flush(&store.error));
    const auto text = Read(store.accounts);
    CHECK(text.find(issued.recovery_token) == std::string::npos);
    CHECK(text.find(issued.recovery_credential.verifier) != std::string::npos);
    store.Close(); if (!store.Load()) return;
    SAccountAuthWork work;
    CHECK(CAccountDataStore::PrepareAuthentication("secured", "", "", "192.0.2.42", false, work, &store.error,
                                                   issued.device_id, issued.recovery_token));
    auto in_flight = CAccountDataStore::ExecuteAuthentication(std::move(work));
    CHECK(in_flight.success);
    CHECK(CAccountDataStore::RevokeRecoveryCredential("secured", issued.device_id, &store.error));
    CHECK(!CAccountDataStore::CommitLogin(in_flight, &store.error));
    CHECK(!CAccountDataStore::CommitRecoveryCredential(in_flight, &store.error));
    CHECK(!CAccountDataStore::PrepareAuthentication("secured", "", "", "127.0.0.1", false, work, &store.error,
                                                    issued.device_id, issued.recovery_token));
}

TEST(AccountRecoveryExpiryAndPasswordChangesInvalidateOldSecrets)
{
    Store store; store.New();
    const auto issued = RegisterRecoveryUser(store);
    auto original = CAccountDataStore::SnapshotAccounts();
    auto modified = original;
    for (auto& account : modified) if (account.name == "secured") account.recovery_credentials[0].expires_at = 1;
    CHECK(CAccountDataStore::ImportAccounts(modified, &store.error));
    SAccountAuthWork work;
    CHECK(!CAccountDataStore::PrepareAuthentication("secured", "", "", "127.0.0.1", false, work, &store.error,
                                                    issued.device_id, issued.recovery_token));
    modified = original;
    for (auto& account : modified) if (account.name == "secured") account.password += "changed";
    CHECK(CAccountDataStore::ImportAccounts(modified, &store.error));
    CHECK(CAccountDataStore::PrepareAuthentication("secured", "", "", "127.0.0.1", false, work, &store.error,
                                                   issued.device_id, issued.recovery_token));
    CHECK(!CAccountDataStore::ExecuteAuthentication(std::move(work)).success);
}

TEST(AccountRecoveryDeviceLimitKeepsNewCredentialAndReplacesSameDevice)
{
    Store store; store.New();
    const auto first = RegisterRecoveryUser(store);
    SAccountAuthResult latest;
    for (char device : {'b', 'c', 'd', 'e'})
    {
        SAccountAuthWork work;
        CHECK(CAccountDataStore::PrepareAuthentication("secured", "offline-password", "", "127.0.0.1", false,
                                                       work, &store.error, std::string(32, device)));
        latest = CAccountDataStore::ExecuteAuthentication(std::move(work));
        CHECK(latest.success && CAccountDataStore::CommitLogin(latest, &store.error));
        CHECK(CAccountDataStore::CommitRecoveryCredential(latest, &store.error));
    }
    SAccountAuthWork work;
    CHECK(!CAccountDataStore::PrepareAuthentication("secured", "", "", "127.0.0.1", false, work, &store.error,
                                                    first.device_id, first.recovery_token));
    CHECK(CAccountDataStore::PrepareAuthentication("secured", "", "", "127.0.0.1", false, work, &store.error,
                                                   latest.device_id, latest.recovery_token));
    CHECK(CAccountDataStore::ExecuteAuthentication(std::move(work)).success);
    CHECK(CAccountDataStore::CommitRecoveryCredential(latest, &store.error));
    for (const auto& account : CAccountDataStore::SnapshotAccounts())
        if (account.name == "secured") CHECK(account.recovery_credentials.size() == CAccountDataStore::max_recovery_credentials);
}

TEST(EconomyRequestReplayDoesNotChargeOrRerollAndSurvivesReload)
{
    Store store; store.New();
    CAccountDataStore::AddItem("owner", basic, static_cast<uint8_t>(ERarity::Common), 10);
    std::uint64_t revision = 0, last = 0;
    CHECK(CAccountDataStore::GetEconomyCounters("owner", revision, last));
    SEconomyRequestContext request{1, revision, "owner"};
    int calls = 0;
    auto action = [&](SCraftResult& craft) {
        ++calls;
        return CAccountDataStore::CraftItem("owner", basic, static_cast<uint8_t>(ERarity::Common), 5, &craft)
            ? EEconomyOutcome::Completed : EEconomyOutcome::InsufficientItems;
    };
    auto first = CAccountDataStore::ExecuteEconomyRequest("owner", request, EEconomyOperation::Craft, "040105000000", action);
    CHECK(first.has_receipt && first.receipt.outcome == EEconomyOutcome::Completed && calls == 1);
    const auto after = CAccountDataStore::GetInventory("owner"); const auto rng = GetRng();
    auto replay = CAccountDataStore::ExecuteEconomyRequest("owner", request, EEconomyOperation::Craft, "040105000000", action);
    CHECK(replay.has_receipt && replay.receipt.craft == first.receipt.craft && calls == 1);
    CHECK(CAccountDataStore::GetInventory("owner") == after && GetRng() == rng);
    CHECK(CAccountDataStore::Flush(&store.error)); CHECK(CAccountDataStore::EconomyReceiptCommitted(first.receipt));
    store.Close(); if (!store.Load()) return;
    replay = CAccountDataStore::ExecuteEconomyRequest("owner", request, EEconomyOperation::Craft, "040105000000", action);
    CHECK(replay.has_receipt && replay.receipt.craft == first.receipt.craft && calls == 1);
    CHECK(replay.receipt.required_save_generation == 0 && CAccountDataStore::EconomyReceiptCommitted(replay.receipt));
}

TEST(EconomyRequestRejectionAndExceptionRestoreAccountsAndRng)
{
    Store store; store.New();
    const auto inventory = CAccountDataStore::GetInventory("owner"); const auto rng = GetRng();
    SEconomyRequestContext request{1, 0, "owner"};
    const auto rejected = CAccountDataStore::ExecuteEconomyRequest("owner", request, EEconomyOperation::Loadout, "00", [&](SCraftResult&) {
        CAccountDataStore::AddItem("owner", basic, 1, 1); GetRng()(); return EEconomyOutcome::Forbidden;
    });
    CHECK(rejected.has_receipt && rejected.receipt.outcome == EEconomyOutcome::Forbidden);
    CHECK(CAccountDataStore::GetInventory("owner") == inventory && GetRng() == rng);
    std::uint64_t revision = 0, last = 0;
    CHECK(CAccountDataStore::GetEconomyCounters("owner", revision, last)); CHECK(revision == 0 && last == 1);
    request.request_id = 2;
    bool threw = false;
    try {
        CAccountDataStore::ExecuteEconomyRequest("owner", request, EEconomyOperation::Loadout, "00", [&](SCraftResult&) {
            CAccountDataStore::AddItem("owner", basic, 1, 1);
            CAccountDataStore::AddItem("getter", basic, 1, 1); // undeclared participant
            return EEconomyOutcome::Completed;
        });
    } catch (const std::logic_error&) { threw = true; }
    CHECK(threw && !CAccountDataStore::IsEconomyOperationActive());
    CHECK(CAccountDataStore::GetInventory("owner") == inventory);
    CHECK(CAccountDataStore::GetInventory("getter").empty());
    CHECK(CAccountDataStore::GetEconomyCounters("owner", revision, last)); CHECK(revision == 0 && last == 1);
}

TEST(CraftCapacityFailureKeepsMaterialsAndRandomStream)
{
    Store store; if (!store.Load()) return; store.Register("owner");
    const auto common = static_cast<uint8_t>(ERarity::Common), uncommon = static_cast<uint8_t>(ERarity::Unusual);
    CAccountDataStore::AddItem("owner", basic, common, 5);
    CAccountDataStore::AddItem("owner", basic, uncommon, max_inventory_item_count);
    const auto before = CAccountDataStore::GetInventory("owner");
    const auto original_rng = GetRng();
    for (unsigned seed = 0; seed < 1000; ++seed)
    {
        GetRng().seed(seed);
        const auto candidate = GetRng();
        if (CheckChance(0.64f)) { GetRng() = candidate; break; }
    }
    const auto rng = GetRng();
    SCraftResult craft;
    CHECK(!CAccountDataStore::CraftItem("owner", basic, common, 5, &craft));
    CHECK(CAccountDataStore::GetInventory("owner") == before && GetRng() == rng);
    CHECK(!craft.changed && craft.consumed == 0 && craft.items.empty());
    GetRng() = original_rng;
}

TEST(EconomyRequestChecksScopeRevisionSequenceAndPayloadBeforeAction)
{
    Store store; store.New();
    int calls = 0;
    const auto action = [&](SCraftResult&) { ++calls; return EEconomyOutcome::Completed; };
    SEconomyRequestContext request{1, 9, "owner"};
    auto result = CAccountDataStore::ExecuteEconomyRequest("owner", request, EEconomyOperation::Loadout, "00", action);
    CHECK(result.has_receipt && result.receipt.outcome == EEconomyOutcome::StaleRevision && calls == 0);
    result = CAccountDataStore::ExecuteEconomyRequest("owner", request, EEconomyOperation::Loadout, "01", action);
    CHECK(!result.has_receipt && result.receipt.outcome == EEconomyOutcome::ConflictingRequest && calls == 0);
    request.request_id = 3;
    result = CAccountDataStore::ExecuteEconomyRequest("owner", request, EEconomyOperation::Loadout, "00", action);
    CHECK(result.receipt.outcome == EEconomyOutcome::OutOfOrder && calls == 0);
    request = {2, 0, "@sandbox:different"};
    result = CAccountDataStore::ExecuteEconomyRequest("owner", request, EEconomyOperation::Loadout, "00", action);
    CHECK(result.receipt.outcome == EEconomyOutcome::WrongScope && calls == 0);
}

TEST(EconomyRequestCannotReportCommittedUntilItsGenerationPublishes)
{
    Store store; store.New(); CHECK(CAccountDataStore::Flush(&store.error));
    const auto blocked = std::filesystem::path(store.accounts.string() + ".tmp");
    CHECK(std::filesystem::create_directory(blocked));
    int calls = 0;
    auto result = CAccountDataStore::ExecuteEconomyRequest("owner", {1, 0, "owner"}, EEconomyOperation::Loadout, "00", [&](SCraftResult&) {
        ++calls; CAccountDataStore::AddItem("owner", basic, 1, 1); return EEconomyOutcome::Completed;
    });
    CHECK(result.has_receipt && calls == 1 && !CAccountDataStore::EconomyReceiptCommitted(result.receipt));
    CHECK(!CAccountDataStore::Flush(&store.error));
    auto replay = CAccountDataStore::ExecuteEconomyRequest("owner", {1, 0, "owner"}, EEconomyOperation::Loadout, "00", [&](SCraftResult&) {
        ++calls; return EEconomyOutcome::Completed;
    });
    CHECK(replay.has_receipt && calls == 1 && !CAccountDataStore::EconomyReceiptCommitted(replay.receipt));
    CHECK(std::filesystem::remove(blocked)); CHECK(CAccountDataStore::Flush(&store.error));
    CHECK(CAccountDataStore::EconomyReceiptCommitted(result.receipt));
}

TEST(EconomyReceiptEvictionKeepsReplayHighWaterAndSandboxIsIndependent)
{
    Store store; store.New();
    const auto action = [](SCraftResult&) { return EEconomyOutcome::Completed; };
    for (std::uint64_t id = 1; id <= 40; ++id)
    {
        const auto result = CAccountDataStore::ExecuteEconomyRequest("owner", {id, 0, "owner"}, EEconomyOperation::Loadout, "00", action);
        CHECK(result.has_receipt);
        if (id % 4 == 0) CHECK(CAccountDataStore::Flush(&store.error));
    }
    const auto old = CAccountDataStore::ExecuteEconomyRequest("owner", {1, 0, "owner"}, EEconomyOperation::Loadout, "00", action);
    CHECK(!old.has_receipt && old.receipt.outcome == EEconomyOutcome::OutcomeExpired);
    CHECK(CAccountDataStore::SandboxCloneAccount("@sandbox:scope", "owner"));
    std::uint64_t revision = 0, last = 0;
    CHECK(CAccountDataStore::GetEconomyCounters("@sandbox:scope", revision, last)); CHECK(revision == 0 && last == 0);
    const auto temporary = CAccountDataStore::ExecuteEconomyRequest("@sandbox:scope", {1, 0, "@sandbox:scope"}, EEconomyOperation::Loadout, "00", action);
    CHECK(temporary.has_receipt && CAccountDataStore::EconomyReceiptCommitted(temporary.receipt));
    SPlayerAccount captured; CHECK(CAccountDataStore::CaptureSandboxAccount("@sandbox:scope", captured));
    CAccountDataStore::RemoveSandboxAccount("@sandbox:scope");
    CHECK(CAccountDataStore::RestoreSandboxAccount("@sandbox:scope", captured));
    CHECK(CAccountDataStore::GetEconomyCounters("@sandbox:scope", revision, last)); CHECK(last == 1);
    CHECK(CAccountDataStore::GetEconomyCounters("owner", revision, last)); CHECK(last == 40);
}

TEST(EconomyLoadoutIsPreparedAsAWholeAndCanSwapWithoutSpareItems)
{
    Store store; store.New();
    // Build a complete authoritative fixture through the migration/import
    // boundary, rather than inventing items through an unsafe prepared plan.
    auto accounts = CAccountDataStore::SnapshotAccounts();
    for (auto& account : accounts) if (account.name == "owner")
    {
        account.inventory.clear(); account.slots = {{basic, 1, 1}};
        account.secondary_slots = {{static_cast<uint8_t>(EPetalType::Leaf), 1, 1}};
    }
    CHECK(CAccountDataStore::ImportAccounts(accounts, &store.error));
    const auto primary = CAccountDataStore::GetSlots("owner"), secondary = CAccountDataStore::GetSecondarySlots("owner");
    auto plan = CAccountDataStore::PrepareLoadout("owner", secondary, primary, &store.error);
    CHECK(plan.has_value()); if (!plan) return;
    CHECK(CAccountDataStore::GetSlots("owner") == primary); // preparation is read-only
    auto moved = std::move(*plan);
    CHECK(!CAccountDataStore::CommitLoadout(std::move(*plan)));
    CHECK(CAccountDataStore::CommitLoadout(std::move(moved)));
    CHECK(CAccountDataStore::GetSlots("owner") == secondary && CAccountDataStore::GetSecondarySlots("owner") == primary);
    CHECK(CAccountDataStore::GetInventory("owner").empty());
    CHECK(!CAccountDataStore::CommitLoadout(std::move(moved)));
    const auto before = CAccountDataStore::SnapshotAccounts();
    auto impossible = secondary; impossible.push_back({basic, 1, 1});
    CHECK(!CAccountDataStore::PrepareLoadout("owner", impossible, primary, &store.error));
    CHECK(CAccountDataStore::SnapshotAccounts() == before);
}

TEST(EconomyLoadoutRevisionFenceAndFinalBagCapProtectAllResources)
{
    Store store; store.New();
    auto accounts = CAccountDataStore::SnapshotAccounts();
    for (auto& account : accounts) if (account.name == "owner")
    {
        account.inventory = {{basic, 1, max_inventory_item_count}};
        account.slots = {{basic, 1, 1}}; account.secondary_slots.clear();
    }
    CHECK(CAccountDataStore::ImportAccounts(accounts, &store.error));
    const std::vector<SInventoryItem> empty, one{{basic, 1, 1}};
    CHECK(!CAccountDataStore::PrepareLoadout("owner", empty, empty, &store.error));
    auto plan = CAccountDataStore::PrepareLoadout("owner", empty, one, &store.error);
    CHECK(plan.has_value()); if (!plan) return;
    CHECK(CAccountDataStore::TakeItem("owner", basic, 1));
    CHECK(!CAccountDataStore::CommitLoadout(std::move(*plan)));
    CHECK(CAccountDataStore::GetSlots("owner") == one);
    plan = CAccountDataStore::PrepareLoadout("owner", empty, one, &store.error);
    CHECK(plan && CAccountDataStore::CommitLoadout(std::move(*plan)));
    CHECK(CAccountDataStore::HasItem("owner", basic, 1, max_inventory_item_count - 1));
}

TEST(CharacterMigrationCreatesIndependentStableIdentityAndPreservesLegacyProgress)
{
    Store store;
    Write(store.accounts, "{\"accounts\":[{\"name\":\"owner\",\"password\":\"fixture\",\"level\":23,\"exp\":456,"
        "\"talent_points\":17,\"extra\":{\"legacy\":true},\"inventory\":[{\"type\":" + std::to_string(basic) +
        ",\"rarity\":1,\"count\":9}]}]}");
    if (!store.Load()) return;
    CHECK(CAccountDataStore::InitializeUniqueOwnership(store.legacy, &store.error));
    std::string character_id, account_id; std::vector<SLinkedIdentity> links;
    CHECK(CAccountDataStore::GetCharacterId("owner", character_id));
    CHECK(CAccountDataStore::GetIdentityState("owner", account_id, links));
    CHECK(character_id.size() == 32 && character_id != account_id);
    SCharacterLocation initial;
    CHECK(CAccountDataStore::LoadCharacterLocation("owner", initial));
    CHECK(initial.map_key.empty() && !initial.has_position && initial.alive);
    int level = 0; std::int64_t exp = 0;
    CHECK(CAccountDataStore::GetProgress("owner", level, exp)); CHECK(level == 23 && exp == 456);
    CHECK(CAccountDataStore::GetTalentPoints("owner") == 17);
    CHECK(CAccountDataStore::HasItem("owner", basic, 1, 9));
    CHECK(CAccountDataStore::Flush(&store.error)); store.Close(); if (!store.Load()) return;
    std::string reloaded; CHECK(CAccountDataStore::GetCharacterId("owner", reloaded)); CHECK(reloaded == character_id);
    CHECK(CAccountDataStore::GetProgress("owner", level, exp) && level == 23 && exp == 456);
    CHECK(CAccountDataStore::SnapshotAccounts()[0].extra_json.find("legacy") != std::string::npos);
}

TEST(CharacterLocationPreservesPlaneDeathCheckpointsAndDetachmentAcrossReload)
{
    Store store; store.New();
    SCharacterLocation location;
    location.map_key = "region/\"pallid\""; location.plane = ECharacterPlane::Pallid;
    location.x = 123.125; location.y = -75.5; location.has_position = true; location.alive = false;
    location.checkpoints = {{UINT32_MAX, 8, 3}, {42, 19, 2}};
    location.detachment = 0.74625; location.detachment_phase = 1; location.detachment_lock_remaining = 7.5;
    CHECK(CAccountDataStore::SaveCharacterLocation("owner", location, &store.error));
    CHECK(CAccountDataStore::Flush(&store.error)); store.Close(); if (!store.Load()) return;
    SCharacterLocation loaded;
    CHECK(CAccountDataStore::LoadCharacterLocation("owner", loaded) && loaded == location);
    CHECK(CAccountDataStore::SandboxCloneAccount("@sandbox:character", "owner"));
    std::string id;
    CHECK(!CAccountDataStore::GetCharacterId("@sandbox:character", id));
    CHECK(!CAccountDataStore::SaveCharacterLocation("@sandbox:character", location, &store.error));
    location.x = std::numeric_limits<double>::infinity();
    CHECK(!CAccountDataStore::SaveCharacterLocation("owner", location, &store.error));
    SCharacterLocation unchanged; CHECK(CAccountDataStore::LoadCharacterLocation("owner", unchanged) && unchanged == loaded);
    store.Close();
    location.x = 99;
    CHECK(!CAccountDataStore::SaveCharacterLocation("owner", location, &store.error));
    CHECK(CAccountDataStore::LoadCharacterLocation("owner", unchanged) && unchanged == loaded);
}

TEST(CharacterImportRejectsDuplicateIdentityAndMalformedLocationWithoutChangingAccounts)
{
    Store store; store.New();
    const auto original = CAccountDataStore::SnapshotAccounts();
    auto broken = original; broken[1].character.character_id = broken[0].character.character_id;
    CHECK(!CAccountDataStore::ImportAccounts(broken, &store.error));
    CHECK(CAccountDataStore::SnapshotAccounts() == original);
    broken = original; broken[0].character.character_id = broken[0].account_id;
    CHECK(!CAccountDataStore::ImportAccounts(broken, &store.error));
    broken = original; broken[0].character.location.has_position = true;
    CHECK(!CAccountDataStore::ImportAccounts(broken, &store.error));
    broken = original; broken[0].character.location.detachment_phase = 3;
    CHECK(!CAccountDataStore::ImportAccounts(broken, &store.error));
    broken = original; broken[0].character.location.detachment = 1.01;
    CHECK(!CAccountDataStore::ImportAccounts(broken, &store.error));
    CHECK(CAccountDataStore::SnapshotAccounts() == original);
}

TEST(ServerRewardBundlesItemsProgressAndReceiptWithoutConsumingClientRequests)
{
    Store store; store.New();
    const std::vector<SInventoryItem> items{{basic, 1, 2}, {basic, 1, 3}};
    std::uint64_t sequence = 0; CHECK(CAccountDataStore::GetNextRewardSequence("owner", sequence) && sequence == 1);
    const auto experience = RequiredCharacterExperience(1) + 3;
    const auto first = CAccountDataStore::GrantReward("owner", sequence, items, experience);
    CHECK(first.accepted && first.newly_applied && first.outcome == ERewardGrantOutcome::Completed);
    CHECK(first.receipt.result_level == 2 && first.receipt.result_exp == 3);
    CHECK(first.receipt.result_talent_points == CharacterTalentPointsForLevel(2));
    CHECK(first.receipt.items == std::vector<SInventoryItem>({{basic, 1, 5}}));
    CHECK(CAccountDataStore::HasItem("owner", basic, 1, 5));
    const auto snapshot = CAccountDataStore::SnapshotAccounts();
    auto replay = CAccountDataStore::GrantReward("owner", sequence, items, experience);
    CHECK(replay.accepted && !replay.newly_applied && replay.receipt == first.receipt);
    CHECK(CAccountDataStore::SnapshotAccounts() == snapshot);
    const auto conflict = CAccountDataStore::GrantReward("owner", sequence, items, experience + 1);
    CHECK(!conflict.accepted && conflict.outcome == ERewardGrantOutcome::ConflictingRequest);
    const auto future = CAccountDataStore::GrantReward("owner", sequence + 2, items, experience);
    CHECK(!future.accepted && future.outcome == ERewardGrantOutcome::OutOfOrder);
    std::uint64_t revision = 0, last_client_request = 99;
    CHECK(CAccountDataStore::GetEconomyCounters("owner", revision, last_client_request));
    CHECK(revision == first.receipt.result_revision && last_client_request == 0);
    CHECK(CAccountDataStore::Flush(&store.error)); CHECK(CAccountDataStore::IsSaveCommitted(first.receipt.save_generation));
    store.Close(); if (!store.Load()) return;
    replay = CAccountDataStore::GrantReward("owner", sequence, items, experience);
    CHECK(replay.accepted && !replay.newly_applied && replay.receipt.save_generation == 0);
    CHECK(replay.receipt.result_level == 2 && replay.receipt.result_exp == 3);
    CHECK(CAccountDataStore::HasItem("owner", basic, 1, 5) && !CAccountDataStore::HasItem("owner", basic, 1, 6));
}

TEST(ServerRewardEvictionKeepsDurableReplayHighWatermark)
{
    Store store; store.New(); const std::vector<SInventoryItem> items{{basic, 1, 1}};
    for (std::uint64_t id = 1; id <= SCharacterRewardState::receipt_limit + 8; ++id) {
        const auto grant = CAccountDataStore::GrantReward("owner", id, items, 0);
        CHECK(grant.accepted && grant.newly_applied);
        if (id % 4 == 0) CHECK(CAccountDataStore::Flush(&store.error));
    }
    store.Close(); if (!store.Load()) return;
    const auto before = CAccountDataStore::SnapshotAccounts();
    const auto expired = CAccountDataStore::GrantReward("owner", 1, items, 0);
    CHECK(!expired.accepted && expired.outcome == ERewardGrantOutcome::OutcomeExpired);
    CHECK(CAccountDataStore::SnapshotAccounts() == before);
    for (const auto& account : before) if (account.name == "owner") {
        CHECK(account.server_rewards.receipts.size() == SCharacterRewardState::receipt_limit);
        CHECK(account.server_rewards.last_sequence == SCharacterRewardState::receipt_limit + 8);
    }
}

TEST(ServerRewardPendingLimitAndSaveFenceSurviveDiskPublishFailure)
{
    Store store; store.New(); CHECK(CAccountDataStore::Flush(&store.error));
    const auto published = Read(store.accounts);
    const auto blocked = std::filesystem::path(store.accounts.string() + ".tmp");
    CHECK(std::filesystem::create_directory(blocked));
    const std::vector<SInventoryItem> items{{basic, 1, 1}};
    SRewardGrantResult first;
    for (std::uint64_t id = 1; id <= SCharacterRewardState::pending_limit; ++id) {
        const auto grant = CAccountDataStore::GrantReward("owner", id, items, 2);
        CHECK(grant.accepted && grant.newly_applied);
        if (id == 1) first = grant;
    }
    const auto before = CAccountDataStore::SnapshotAccounts();
    const auto refused = CAccountDataStore::GrantReward("owner", SCharacterRewardState::pending_limit + 1, items, 2);
    CHECK(!refused.accepted && refused.outcome == ERewardGrantOutcome::StorageBusy);
    CHECK(CAccountDataStore::SnapshotAccounts() == before);
    CHECK(!CAccountDataStore::Flush(&store.error));
    CHECK(!CAccountDataStore::IsSaveCommitted(first.receipt.save_generation));
    CHECK(Read(store.accounts) == published);
    CHECK(std::filesystem::remove(blocked)); CHECK(CAccountDataStore::Flush(&store.error));
    CHECK(CAccountDataStore::IsSaveCommitted(first.receipt.save_generation));
    store.Close(); if (!store.Load()) return;
    const auto replay = CAccountDataStore::GrantReward("owner", 1, items, 2);
    CHECK(replay.accepted && !replay.newly_applied && CAccountDataStore::IsSaveCommitted(replay.receipt.save_generation));
}

TEST(ServerRewardRejectsCapacityFailureAndUnavailableQueueAtomically)
{
    Store store; store.New(); CAccountDataStore::AddItem("owner", basic, 1, max_inventory_item_count);
    CHECK(CAccountDataStore::Flush(&store.error));
    const auto before = CAccountDataStore::SnapshotAccounts();
    const std::vector<SInventoryItem> items{{basic, 1, 1}};
    const auto invalid = CAccountDataStore::GrantReward("owner", 1, items, 1000);
    CHECK(!invalid.accepted && invalid.outcome == ERewardGrantOutcome::Invalid);
    CHECK(CAccountDataStore::SnapshotAccounts() == before);
    CHECK(CAccountDataStore::SandboxCloneAccount("@sandbox:reward", "owner"));
    CHECK(!CAccountDataStore::GrantReward("@sandbox:reward", 1, {}, 1000).accepted);
    store.Close();
    const auto closed = CAccountDataStore::SnapshotAccounts();
    const auto unavailable = CAccountDataStore::GrantReward("owner", 1, {}, 1000);
    CHECK(!unavailable.accepted && unavailable.outcome == ERewardGrantOutcome::StorageBusy);
    CHECK(CAccountDataStore::SnapshotAccounts() == closed);
}

namespace
{
struct InvitationGate
{
    bool previous = game_config::account_registration_requires_invite;
    explicit InvitationGate(bool enabled = true) { game_config::account_registration_requires_invite = enabled; }
    ~InvitationGate() { game_config::account_registration_requires_invite = previous; }
};

SAccountAuthResult InvitationRegistration(const std::string& name, const std::string& invitation)
{
    SAccountAuthResult result;
    result.account_name = name;
    result.email = name + "@example.test";
    result.client_ip = "127.0.0.1";
    result.generated_password_hash = "offline-invitation-test-hash";
    result.invitation_code = invitation;
    result.register_mode = true;
    result.success = true;
    return result;
}
}

TEST(RegistrationInvitationPersistsWithoutAccountsAndUsesSixAsciiCharacters)
{
    Store store; if (!store.Load()) return; InvitationGate gate;
    std::vector<std::string> codes;
    CHECK(!CAccountDataStore::GenerateInvitations(0, codes, &store.error));
    CHECK(!CAccountDataStore::GenerateInvitations(101, codes, &store.error));
    CHECK(CAccountDataStore::GenerateInvitations(100, codes, &store.error));
    CHECK(codes.size() == 100 && CAccountDataStore::SnapshotAccounts().empty());
    for (const auto& code : codes)
    {
        CHECK(code.size() == 6);
        for (char ch : code) CHECK((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'));
        CHECK(CAccountDataStore::ValidateInvitation(code, &store.error));
    }
    CHECK(CAccountDataStore::Flush(&store.error)); store.Close(); if (!store.Load()) return;
    CHECK(CAccountDataStore::SnapshotInvitations() == codes && CAccountDataStore::SnapshotAccounts().empty());
}

TEST(RegistrationInvitationSurvivesPreparationAndFailedRegistrationThenConsumesOnce)
{
    Store store; if (!store.Load()) return; InvitationGate gate;
    std::vector<std::string> codes; CHECK(CAccountDataStore::GenerateInvitations(1, codes, &store.error));
    if (codes.empty()) return;
    CHECK(CAccountDataStore::Flush(&store.error));
    SAccountAuthWork first, second;
    CHECK(!CAccountDataStore::PrepareAuthentication("first", "password", "first@example.test", "127.0.0.1", true, first, &store.error));
    CHECK(!CAccountDataStore::PrepareAuthentication("first", "password", "first@example.test", "127.0.0.1", true, first, &store.error, {}, {}, "bad!"));
    CHECK(CAccountDataStore::PrepareAuthentication("first", "password", "first@example.test", "127.0.0.1", true, first, &store.error, {}, {}, codes[0]));
    CHECK(CAccountDataStore::PrepareAuthentication("second", "password", "second@example.test", "127.0.0.1", true, second, &store.error, {}, {}, codes[0]));
    CHECK(first.invitation_code == codes[0] && second.invitation_code == codes[0]);
    CHECK(CAccountDataStore::ValidateInvitation(codes[0], &store.error));
    auto failed = InvitationRegistration("failed", codes[0]); failed.email = "invalid-email";
    CHECK(!CAccountDataStore::CommitVerifiedRegistration(failed, &store.error));
    CHECK(CAccountDataStore::ValidateInvitation(codes[0], &store.error));
    auto result = CAccountDataStore::ExecuteAuthentication(std::move(first));
    CHECK(result.success && result.invitation_code == codes[0]);
    CHECK(CAccountDataStore::CommitVerifiedRegistration(result, &store.error));
    CHECK(!CAccountDataStore::CommitVerifiedRegistration(InvitationRegistration("second", codes[0]), &store.error));
    CHECK(!CAccountDataStore::ValidateInvitation(codes[0], &store.error));
    CHECK(CAccountDataStore::Flush(&store.error));
    const auto json = CJsonValue::LoadFromFile(store.accounts, &store.error);
    CHECK(json && json->Find("accounts") && json->Find("accounts")->AsArray().size() == 1);
    CHECK(Read(store.accounts).find(codes[0]) == std::string::npos);
    const auto* saved_accounts = json ? json->Find("accounts") : nullptr;
    if (saved_accounts && saved_accounts->AsArray().size() == 1)
    {
        CHECK(!saved_accounts->AsArray()[0].Find("invitation_code"));
        CHECK(!saved_accounts->AsArray()[0].Find("invitation"));
    }
    store.Close(); if (!store.Load()) return;
    CHECK(CAccountDataStore::SnapshotInvitations().empty());
    CHECK(!CAccountDataStore::CommitVerifiedRegistration(InvitationRegistration("replay", codes[0]), &store.error));
}

TEST(RegistrationInvitationDiskFailureKeepsAtomicOldStateAndBlocksLoginUntilDurable)
{
    Store store; if (!store.Load()) return; InvitationGate gate;
    std::vector<std::string> codes; CHECK(CAccountDataStore::GenerateInvitations(1, codes, &store.error));
    if (codes.empty()) return;
    CHECK(CAccountDataStore::Flush(&store.error));
    const auto published = Read(store.accounts);
    const auto blocked = std::filesystem::path(store.accounts.string() + ".tmp");
    CHECK(std::filesystem::create_directory(blocked));
    CHECK(CAccountDataStore::CommitVerifiedRegistration(InvitationRegistration("pending", codes[0]), &store.error));
    const auto fence = CAccountDataStore::CurrentSaveFence();
    CHECK(!CAccountDataStore::Flush(&store.error));
    CHECK(!CAccountDataStore::IsSaveCommitted(fence) && Read(store.accounts) == published);
    SAccountAuthWork work;
    CHECK(!CAccountDataStore::PrepareAuthentication("pending", "password", "", "127.0.0.1", false, work, &store.error));
    auto login = InvitationRegistration("pending", {}); login.register_mode = false; login.password_verified = true;
    login.observed_password_hash = "offline-invitation-test-hash";
    CHECK(!CAccountDataStore::CommitLogin(login, &store.error));
    CHECK(std::filesystem::remove(blocked)); CHECK(CAccountDataStore::Flush(&store.error));
    CHECK(CAccountDataStore::IsSaveCommitted(fence) && CAccountDataStore::CommitLogin(login, &store.error));
    CHECK(Read(store.accounts).find(codes[0]) == std::string::npos);
    store.Close(); if (!store.Load()) return;
    CHECK(CAccountDataStore::SnapshotAccounts().size() == 1 && CAccountDataStore::SnapshotInvitations().empty());
    CHECK(CAccountDataStore::CommitLogin(login, &store.error));
}

TEST(RegistrationInvitationQueueRefusalRollsBackAccountAndCodeEvenInsideSaveBatch)
{
    Store store; if (!store.Load()) return; InvitationGate gate;
    std::vector<std::string> codes; CHECK(CAccountDataStore::GenerateInvitations(1, codes, &store.error));
    if (codes.empty()) return;
    store.Close();
    {
        CAccountDataStore::CSaveBatch batch;
        CHECK(!CAccountDataStore::CommitVerifiedRegistration(InvitationRegistration("refused", codes[0]), &store.error));
    }
    CHECK(CAccountDataStore::SnapshotAccounts().empty());
    CHECK(CAccountDataStore::ValidateInvitation(codes[0], &store.error));
    const auto pool = CAccountDataStore::SnapshotInvitations();
    CHECK(!CAccountDataStore::GenerateInvitations(1, codes, &store.error));
    CHECK(codes.empty() && CAccountDataStore::SnapshotInvitations() == pool);
}

TEST(RegistrationInvitationOptionalGateLeavesExistingLoginIndependent)
{
    Store store; if (!store.Load()) return; InvitationGate gate(false);
    auto no_invitation = InvitationRegistration("public", {});
    CHECK(CAccountDataStore::CommitVerifiedRegistration(no_invitation, &store.error));
    CHECK(CAccountDataStore::Flush(&store.error));
    game_config::account_registration_requires_invite = true;
    SAccountAuthWork work;
    CHECK(CAccountDataStore::PrepareAuthentication("public", "password", "", "127.0.0.1", false, work, &store.error, {}, {}, "invalid-code-ignored-for-login"));
    CHECK(work.invitation_code.empty());
    auto login = no_invitation; login.register_mode = false; login.password_verified = true;
    login.observed_password_hash = no_invitation.generated_password_hash;
    CHECK(CAccountDataStore::CommitLogin(login, &store.error));
    CHECK(!CAccountDataStore::CommitVerifiedRegistration(InvitationRegistration("gated", {}), &store.error));
    std::vector<std::string> codes; CHECK(CAccountDataStore::GenerateInvitations(1, codes, &store.error));
    if (codes.empty()) return;
    std::string lowercase = codes[0]; for (char& ch : lowercase) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    game_config::account_registration_requires_invite = false;
    CHECK(CAccountDataStore::CommitVerifiedRegistration(InvitationRegistration("optional", " " + lowercase + "\t"), &store.error));
    CHECK(CAccountDataStore::SnapshotInvitations().empty());
}

TEST(RegistrationInvitationSnapshotImportPreservesPoolUnlessExplicitlyReplaced)
{
    Store store; if (!store.Load()) return;
    std::vector<std::string> codes; CHECK(CAccountDataStore::GenerateInvitations(2, codes, &store.error));
    CHECK(CAccountDataStore::ImportAccounts({}, &store.error));
    CHECK(CAccountDataStore::SnapshotInvitations() == codes);
    const std::vector<std::string> replacement{"ABC123", "XYZ789"};
    CHECK(CAccountDataStore::ImportAccounts({}, &store.error, &replacement));
    CHECK(CAccountDataStore::Flush(&store.error)); store.Close(); if (!store.Load()) return;
    CHECK(CAccountDataStore::SnapshotInvitations() == replacement);
    const std::vector<std::string> duplicate{"ABC123", "ABC123"};
    CHECK(!CAccountDataStore::ImportAccounts({}, &store.error, &duplicate));
    CHECK(CAccountDataStore::SnapshotInvitations() == replacement);
}

TEST(RegistrationInvitationAcceptedInsideBatchAllocatesActualSaveFence)
{
    Store store; if (!store.Load()) return; InvitationGate gate;
    std::vector<std::string> codes; CHECK(CAccountDataStore::GenerateInvitations(1, codes, &store.error));
    if (codes.empty()) return;
    CHECK(CAccountDataStore::Flush(&store.error));
    const auto before = CAccountDataStore::CurrentSaveFence();
    std::uint64_t accepted = 0;
    {
        CAccountDataStore::CSaveBatch batch;
        CHECK(CAccountDataStore::CommitVerifiedRegistration(InvitationRegistration("batched", codes[0]), &store.error));
        accepted = CAccountDataStore::CurrentSaveFence(); CHECK(accepted > before);
    }
    CHECK(CAccountDataStore::Flush(&store.error)); CHECK(CAccountDataStore::IsSaveCommitted(accepted));
    store.Close(); if (!store.Load()) return;
    CHECK(CAccountDataStore::SnapshotAccounts().size() == 1 && CAccountDataStore::SnapshotInvitations().empty());
}

TEST(CharacterRewardCodecPreservesFullWidthCountersAndRejectsInconsistentHighWatermark)
{
    SCharacterRewardState state;
    state.last_sequence = UINT64_MAX;
    state.receipts.push_back({UINT64_MAX, {{basic, 1, 1}}, INT64_MAX, INT_MAX, INT64_MAX, INT_MAX, UINT64_MAX, 9});
    const auto json = CJsonValue::Parse(CharacterRewardsJson(state)); CHECK(json.has_value()); if (!json) return;
    SCharacterRewardState restored; std::string error;
    CHECK(ReadCharacterRewards(&*json, restored, &error));
    state.receipts[0].save_generation = 0; CHECK(restored == state);
    const auto bad = CJsonValue::Parse("{\"version\":1,\"last_sequence\":\"3\",\"receipts\":[]}");
    CHECK(bad.has_value() && !ReadCharacterRewards(&*bad, restored, &error));
}

TEST(ServerRewardProgressBeyondJsonDoublePrecisionSurvivesRestartExactly)
{
    Store store; store.New();
    constexpr std::int64_t starting_exp = 9007199254740992LL;
    CHECK(RequiredCharacterExperience(200) > starting_exp + 1);
    CAccountDataStore::SetProgress("owner", 200, starting_exp);
    const auto granted = CAccountDataStore::GrantReward("owner", 1, {}, 1);
    CHECK(granted.accepted && granted.receipt.result_level == 200 && granted.receipt.result_exp == starting_exp + 1);
    CHECK(CAccountDataStore::Flush(&store.error)); store.Close(); if (!store.Load()) return;
    int level = 0; std::int64_t exp = 0;
    CHECK(CAccountDataStore::GetProgress("owner", level, exp) && level == 200 && exp == starting_exp + 1);
    const auto replay = CAccountDataStore::GrantReward("owner", 1, {}, 1);
    CHECK(replay.accepted && !replay.newly_applied && replay.receipt.result_exp == exp);
}
