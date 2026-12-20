#include "test_framework.h"
#include "Shared/entity_presentation.h"
#include "Shared/mob_skill_rules.h"
#include "Shared/mob_type.h"
#include "Shared/petal_type.h"
#include "Shared/network_msg.h"
#include <limits>

TEST(ExpansionPreservesLegacyIdsAndSeparatesModMobSlots)
{
    CHECK(static_cast<int>(ERarity::Expensive) == 12);
    CHECK(static_cast<int>(EPetalType::Fragment) == 34);
    CHECK(static_cast<int>(EModPetalType::MagicCactus) == 80);
    CHECK(static_cast<int>(EPetalType::Square) == 81);
    CHECK(static_cast<int>(EPetalType::ChampionCrown) == 128);
    CHECK(IsKnownPetalTypeId(128));
    CHECK(!IsKnownPetalTypeId(155));
    CHECK(GetMobTypeName(EMobType::MechaWasp) == "MechaWasp");
    CHECK(IsModMobTypeId(static_cast<int>(EModMobType::EouWorker)));
    CHECK(!IsModMobTypeId(static_cast<int>(EMobType::MechaWasp)));
    CHECK(IsKnownMobTypeId(static_cast<int>(EModMobType::LeechBody)));
}

TEST(ExpensiveKeepsRarityTwelveInEntitySnapshots)
{
    ServerEntitySnap source;
    source.entity_id = 7;
    source.generation = 1;
    source.entity_type = static_cast<std::uint8_t>(EMobType::Beetle);
    source.rarity = static_cast<std::uint8_t>(ERarity::Expensive);
    std::vector<std::uint8_t> bytes(ServerEntitySnap::GetPackedSize(source));
    size_t offset = 0;
    ServerEntitySnap::pack(source, bytes.data(), offset);
    CHECK(offset == bytes.size());
    CHECK(bytes.size() > 31 && bytes[31] == 12); // Existing full-snapshot rarity byte.
    ServerEntitySnap restored;
    offset = 0;
    CHECK(ServerEntitySnap::parse(bytes.data(), bytes.size(), offset, restored));
    CHECK(offset == bytes.size() && restored.rarity == 12);
}

TEST(ExpensiveUnlocksSkillsWithoutEnablingNazarGuard)
{
    for (auto minimum : {ERarity::Common, ERarity::Super, ERarity::Eternal, ERarity::Unique, ERarity::Primordial})
        CHECK(SupportsMobSkillAtLeast(ERarity::Expensive, minimum));
    CHECK(!SupportsMobSkillAtLeast(ERarity::Ultra, ERarity::Super));

    CHECK(NazarBeetleGuardSeconds(ERarity::Expensive) == 0.f);
    CHECK(NazarBeetleGuardSeconds(ERarity::Ultra) == 0.f);
    CHECK(NazarBeetleGuardSeconds(ERarity::Super) == .5f);
    CHECK(NazarBeetleGuardSeconds(ERarity::Eternal) == 1.f);
    CHECK(NazarBeetleGuardSeconds(ERarity::Unique) == 1.f);
    CHECK(NazarBeetleGuardSeconds(ERarity::Primordial) == 3.f);
}

TEST(PresentationHasExplicitRestartAndCompletionWithoutMovementPrediction)
{
    SEntityPresentation state;
    state.Begin(EEntityAnimation::Windup, .5f, 1.f, 3);
    auto sequence = state.sequence;
    state.Advance(.25f);
    CHECK(state.elapsed == .25f);
    state.Begin(EEntityAnimation::Windup, .5f, -1.f);
    CHECK(state.sequence != sequence);
    state.Advance(.6f);
    CHECK(state.action == EEntityAnimation::Idle);
    CHECK(state.HasState());
    sequence = state.sequence;
    state.Begin(EEntityAnimation::Attack, std::numeric_limits<float>::quiet_NaN(), 0.f);
    CHECK(state.sequence == sequence);
}

TEST(PresentationSnapshotRoundTripIncludesEndStateAndRejectsTruncation)
{
    ServerEntitySnap source;
    source.entity_id = 1; source.generation = 42; source.entity_type = 3; source.radius = 20.f;
    source.presentation.Begin(EEntityAnimation::Guard, 1.25f, .5f, 2);
    source.presentation.Advance(.25f);
    source.states.push_back({EStateType::None, 0, 0});
    source.states.clear();
    const auto bytes_needed = ServerEntitySnap::GetPackedSize(source);
    std::vector<std::uint8_t> bytes(bytes_needed);
    size_t offset = 0; ServerEntitySnap::pack(source, bytes.data(), offset);
    CHECK(offset == bytes_needed); CHECK(bytes[0] == server_entity_snap_full_presentation);
    ServerEntitySnap parsed; offset = 0;
    CHECK(ServerEntitySnap::parse(bytes.data(), bytes.size(), offset, parsed));
    CHECK(parsed.presentation.action == EEntityAnimation::Guard);
    CHECK(parsed.presentation.elapsed == .25f);
    CHECK(parsed.presentation.duration == 1.25f);
    CHECK(parsed.presentation.sequence == source.presentation.sequence);
    CHECK(!ServerEntitySnap::CanPackCompact(source, {}, 2));
    offset = 0; CHECK(!ServerEntitySnap::parse(bytes.data(), bytes.size() - 1, offset, parsed));
    auto changed = source; changed.presentation.variant++;
    CHECK(!SameServerEntitySnap(source, changed));
    source.presentation.Advance(2.f);
    CHECK(source.presentation.action == EEntityAnimation::Idle);
    CHECK(source.presentation.HasState());
}

