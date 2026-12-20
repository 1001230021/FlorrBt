#include "test_framework.h"
#include "Server/Game/systems/detachment_field.h"
#include <cmath>
#include <limits>

namespace
{
constexpr florrbt::Vector2f CellCenter(int x, int y)
{
    return {(static_cast<float>(x) + 0.5f) * CDetachmentField::cell_size,
            (static_cast<float>(y) + 0.5f) * CDetachmentField::cell_size};
}

double SampleCell(const CDetachmentField& field, EWorldPlane plane, int x, int y)
{
    return field.Sample(plane, CellCenter(x, y));
}

double SumCross(const CDetachmentField& field, int x, int y)
{
    return SampleCell(field, EWorldPlane::Material, x, y) +
           SampleCell(field, EWorldPlane::Material, x - 1, y) +
           SampleCell(field, EWorldPlane::Material, x + 1, y) +
           SampleCell(field, EWorldPlane::Material, x, y - 1) +
           SampleCell(field, EWorldPlane::Material, x, y + 1);
}

double SumSquare(const CDetachmentField& field, int center_x, int center_y, int radius)
{
    double total = 0.0;
    for (int y = center_y - radius; y <= center_y + radius; ++y)
        for (int x = center_x - radius; x <= center_x + radius; ++x)
            total += SampleCell(field, EWorldPlane::Material, x, y);
    return total;
}
}

TEST(DetachmentFieldStartsAtUnifiedBackgroundAndSamplesBilinearly)
{
    CDetachmentField field;
    CHECK_NEAR(field.GetBackground(EWorldPlane::Material), 0.0, 0.000001);
    CHECK_NEAR(field.GetBackground(EWorldPlane::Pallid), 0.0, 0.000001);
    CHECK_NEAR(field.Sample(EWorldPlane::Material, {0.f, 0.f}), 0.0, 0.000001);
    CHECK_NEAR(field.Sample(EWorldPlane::Pallid, {10000.f, -500.f}), 0.0, 0.000001);

    CHECK(field.AddPulse({1, {}}, EWorldPlane::Material, CellCenter(0, 0), 0.f, 0.8f));
    field.Advance(CDetachmentField::fixed_step_seconds);
    CHECK_NEAR(field.Sample(EWorldPlane::Material, CellCenter(0, 0)), 0.8, 0.000001);
    CHECK_NEAR(field.Sample(EWorldPlane::Material, {64.f, 32.f}), 0.4, 0.000001);
    CHECK_NEAR(field.Sample(EWorldPlane::Pallid, CellCenter(0, 0)), 0.8, 0.000001);
}

TEST(DetachmentEntityExposureIsOneExponentialAcrossTheOldThreshold)
{
    SDetachmentState single;
    SDetachmentState split;
    const SDetachmentEnvironment environment{.6f, DetachmentResponseTime(.6f)};
    single.Advance(900.f, environment, .5f);
    for (int step = 0; step < 9000; ++step) split.Advance(.1f, environment, .5f);
    const double expected = .6 * (1.0 - std::exp(-900.0 / 480.0));
    CHECK_NEAR(single.value, expected, .000001);
    CHECK_NEAR(split.value, expected, .0001);
    CHECK(single.value > .5f && single.value < .6f);
    CHECK_NEAR(DetachmentResponseTime(0.f), 8.f, .000001);
    CHECK_NEAR(DetachmentResponseTime(.6f), 480.f, .000001);
    single.Advance(8.f, {0.f, 8.f}, .5f);
    CHECK_NEAR(single.value, expected * std::exp(-1.0), .000001);
    CHECK(single.phase == EDetachmentPhase::Stable);

    SDetachmentState locked{.8f, EDetachmentPhase::Collapsing, 1.f, 0.0, 0, 1, 1};
    locked.Advance(.25f, {0.f, 8.f}, .5f);
    CHECK_NEAR(locked.value, .8f, .000001);
    CHECK_NEAR(locked.DeferredDelta(), -.8 * .25 / 8, .000001);
}

TEST(DetachmentFieldMigratesTwoOldLayersIntoOneRelativeField)
{
    SDetachmentFieldSnapshot legacy;
    legacy.version = 3;
    legacy.backgrounds = {.2, .6};
    SDetachmentFieldChunkState material;
    material.revision = 1;
    material.deviations[0] = 3277;
    legacy.chunks.push_back(material);
    auto pallid = material;
    pallid.plane = EWorldPlane::Pallid;
    pallid.deviations[0] = 6553;
    pallid.deviations[1] = -3277;
    legacy.chunks.push_back(pallid);
    CDetachmentField field;
    std::string error;
    CHECK(field.RestoreSnapshot(legacy, error));
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 0, 0), .4, .00002);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Pallid, 1, 0), .1, .00002);
    CHECK_NEAR(field.GetBackground(EWorldPlane::Pallid), .2, .000001);
    CHECK(field.CaptureSnapshot().chunks.size() == 1);
}

TEST(DetachmentFieldUsesConfiguredCellSizeForPositionEdits)
{
    CDetachmentField field(96);
    CHECK(field.SetBackground(EWorldPlane::Material, .6f));
    CHECK(field.GetCellSize() == 96);
    CHECK_NEAR(field.Sample(EWorldPlane::Pallid, {144.f, 144.f}), 0.60, 0.000001);
    CHECK(field.SetCellConcentration(EWorldPlane::Pallid, {144.f, 144.f}, 0.9f));
    CHECK_NEAR(field.Sample(EWorldPlane::Pallid, {144.f, 144.f}), 0.9, 0.000001);
    CHECK_NEAR(field.Sample(EWorldPlane::Pallid, {48.f, 144.f}), 0.60, 0.000001);
    CHECK(!field.SetCellConcentration(EWorldPlane::Pallid, {144.f, 144.f}, 1.1f));
    CHECK(!field.SetCellConcentration(EWorldPlane::Pallid,
        {static_cast<float>(std::numeric_limits<float>::infinity()), 0.f}, 0.5f));
}

TEST(DetachmentFieldDiffusionIsPairwiseConservativeAndBounded)
{
    CDetachmentField field;
    CHECK(field.AddPulse({2, {}}, EWorldPlane::Material, CellCenter(4, 4), 0.f, 1.f));
    field.Advance(0.2);
    field.Advance(0.2);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 4, 4), 0.8 * std::exp(-0.2 / 120.0), 0.00001);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 3, 4), 0.05 * std::exp(-0.2 / 120.0), 0.00001);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 5, 4), 0.05 * std::exp(-0.2 / 120.0), 0.00001);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 4, 3), 0.05 * std::exp(-0.2 / 120.0), 0.00001);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 4, 5), 0.05 * std::exp(-0.2 / 120.0), 0.00001);
    CHECK_NEAR(SumCross(field, 4, 4), std::exp(-0.2 / 120.0), 0.00002);
    for (int y = 2; y <= 6; ++y)
        for (int x = 2; x <= 6; ++x)
        {
            const double value = SampleCell(field, EWorldPlane::Material, x, y);
            CHECK(value >= 0.0 && value <= 1.0);
        }
}

TEST(DetachmentFieldFixedStepsAndStablePulseKeysAreDeterministic)
{
    CDetachmentField field;
    CHECK(field.SetBackground(EWorldPlane::Material, .6f));
    const SDetachmentSourceKey pulse{30, {}};
    CHECK(field.AddPulse(pulse, EWorldPlane::Pallid, CellCenter(1, 1), 0.f, 0.25f));
    CHECK(!field.AddPulse(pulse, EWorldPlane::Pallid, CellCenter(1, 1), 0.f, 0.25f));
    field.Advance(0.1);
    CHECK(field.Stats().steps == 0);
    CHECK_NEAR(field.Sample(EWorldPlane::Pallid, CellCenter(1, 1)), 0.60, 0.000001);
    field.Advance(0.1);
    CHECK(field.Stats().steps == 1);
    CHECK_NEAR(field.Sample(EWorldPlane::Pallid, CellCenter(1, 1)), 0.85, 0.000001);
}

TEST(DetachmentFieldCombinesSourceAndSinkInOneWorld)
{
    CDetachmentField field;
    CHECK(field.SetBackground(EWorldPlane::Material, .6f));
    const double lambda = 1.0 / CDetachmentField::field_time_constant_seconds;
    CHECK(field.UpsertSource({31, {}},
        {EWorldPlane::Material, CellCenter(0, 0), 0.f, 0.5f, 0.f, 0.f}));
    CHECK(field.UpsertSource({32, {}},
        {EWorldPlane::Pallid, CellCenter(0, 0), 0.f, 0.f, 0.5f, 0.f}));
    field.Advance(CDetachmentField::fixed_step_seconds);

    const double pallid_a = .5 + lambda * 0.60;
    const double pallid_b = 0.5 + lambda * (1.0 - 0.60);
    const double pallid_equilibrium = pallid_a / (pallid_a + pallid_b);
    const double expected_pallid = pallid_equilibrium + (0.60 - pallid_equilibrium) *
        std::exp(-(pallid_a + pallid_b) * CDetachmentField::fixed_step_seconds);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 0, 0), expected_pallid, 0.000001);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Pallid, 0, 0), expected_pallid, 0.000001);
    CHECK(expected_pallid >= 0.0 && expected_pallid <= 1.0);
}

TEST(DetachmentFieldSourcesSteadyStateAndRemovalReturnToBackground)
{
    CDetachmentField field;
    const SDetachmentSourceKey source_key{7, {}};
    const SDetachmentFieldSource source{EWorldPlane::Material, CellCenter(2, 3), 0.f, 0.5f, 0.f, 0.f};
    CHECK(field.UpsertSource(source_key, source));
    for (int i = 0; i < 700; ++i) field.Advance(0.2);
    const double steady = SampleCell(field, EWorldPlane::Material, 2, 3);
    CHECK(steady > 0.0 && steady < 1.0);
    CHECK(field.Stats().sources == 1 && field.Stats().active_chunks > 0);
    for (int i = 0; i < 100; ++i) field.Advance(0.2);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 2, 3), steady, 0.001);
    CHECK(field.RemoveSource(source_key));
    for (int i = 0; i < 700; ++i) field.Advance(0.2);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 2, 3), 0.0, CDetachmentField::prune_threshold);
    CHECK(field.Stats().active_chunks == 0 && field.Stats().active_cells == 0);
}

TEST(DetachmentFieldTimedSourcesApplyOnlyTheirFinalPartialStep)
{
    CDetachmentField short_source;
    CHECK(short_source.UpsertSource({801, {}},
        {EWorldPlane::Material, CellCenter(0, 0), 0.f, 2.f, 0.f, 0.01f}));
    short_source.Advance(CDetachmentField::fixed_step_seconds);
    const double short_effect = SampleCell(short_source, EWorldPlane::Material, 0, 0);
    CHECK(short_source.Stats().sources == 0);
    CHECK(short_effect > 0.01 && short_effect < 0.03);

    CDetachmentField almostTwoSteps;
    CHECK(almostTwoSteps.UpsertSource({802, {}},
        {EWorldPlane::Material, CellCenter(0, 0), 0.f, 2.f, 0.f, 0.21f}));
    almostTwoSteps.Advance(CDetachmentField::fixed_step_seconds);
    const double afterFirstStep = SumSquare(almostTwoSteps, 0, 0, 2);
    CHECK(afterFirstStep > 0.30 && afterFirstStep < 0.35);
    almostTwoSteps.Advance(CDetachmentField::fixed_step_seconds);
    const double afterFinalPartialStep = SumSquare(almostTwoSteps, 0, 0, 2);
    CHECK(almostTwoSteps.Stats().sources == 0);
    CHECK(afterFinalPartialStep > afterFirstStep);
    CHECK(afterFinalPartialStep < 0.37);
}

TEST(DetachmentFieldBackgroundChangesPreserveSignedRelativeConcentrations)
{
    CDetachmentField field;
    CHECK(field.SetBackground(EWorldPlane::Material, .6f));
    CHECK(field.SetCellConcentration(EWorldPlane::Pallid, CellCenter(-1, -1), 0.8f));
    CHECK(field.SetCellConcentration(EWorldPlane::Pallid, CellCenter(2, 2), 0.4f));
    const auto before = field.CaptureSnapshot();
    const std::uint64_t old_revision = field.FieldRevision();
    CHECK(field.SetBackground(EWorldPlane::Pallid, 0.25f));
    CHECK(field.FieldRevision() > old_revision);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Pallid, -1, -1), 0.45, 0.000001);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Pallid, 2, 2), 0.05, 0.000001);
    CHECK_NEAR(field.Sample(EWorldPlane::Pallid, CellCenter(100, 100)), 0.25, 0.000001);
    const auto after = field.CaptureSnapshot();
    CHECK(after.chunks.size() == before.chunks.size());
    for (size_t i = 0; i < after.chunks.size(); ++i)
    {
        CHECK(after.chunks[i].deviations == before.chunks[i].deviations);
        CHECK(after.chunks[i].revision == before.chunks[i].revision);
    }
    const auto chunks = field.GetChunks(EWorldPlane::Pallid, {-1, -1, -1, -1});
    CHECK(chunks.size() == 1 && chunks[0].chunk_x == -1 && chunks[0].chunk_y == -1);
    if (!chunks.empty()) CHECK_NEAR(chunks[0].deviations.back() / 32767.0, 0.2, 0.00002);

    CDetachmentField restored;
    std::string error;
    CHECK(restored.RestoreSnapshot(after, error));
    CHECK(restored.SetBackground(EWorldPlane::Pallid, 0.5f));
    CHECK_NEAR(SampleCell(restored, EWorldPlane::Pallid, -1, -1), 0.7, 0.00002);
    CHECK_NEAR(SampleCell(restored, EWorldPlane::Pallid, 2, 2), 0.3, 0.00002);
}

TEST(DetachmentFieldBackgroundChangesClampAndRemoveSaturatedDeviations)
{
    CDetachmentField field;
    CHECK(field.SetBackground(EWorldPlane::Material, .5f));
    CHECK(field.SetCellConcentration(EWorldPlane::Material, CellCenter(0, 0), .9f));
    CHECK(field.SetCellConcentration(EWorldPlane::Material, CellCenter(1, 0), .1f));
    CHECK(field.SetBackground(EWorldPlane::Material, .9f));
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 0, 0), 1.0, .000001);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 1, 0), .5, .000001);
    CHECK(field.SetBackground(EWorldPlane::Material, 1.f));
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 0, 0), 1.0, .000001);
    CHECK(field.Stats().active_cells == 1);
    for (int step = 0; step < 700; ++step) field.Advance(.2);
    CHECK(field.Stats().active_chunks == 0);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 1, 0), 1.0, .000001);
}

TEST(DetachmentFieldLegacyPlaneIDsShareDiffusionAcrossChunkEdges)
{
    CDetachmentField field;
    CHECK(field.AddPulse({5, {}}, EWorldPlane::Material, CellCenter(15, 0), 0.f, 0.8f));
    CHECK(field.AddPulse({6, {}}, EWorldPlane::Pallid, CellCenter(15, 0), 0.f, -0.3f));
    field.Advance(0.2);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 15, 0), 0.5, 0.000001);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Pallid, 15, 0), 0.5, 0.000001);
    field.Advance(0.2);
    const auto material_chunks = field.GetChunks(EWorldPlane::Material, {0, 0, 1, 0});
    CHECK(material_chunks.size() == 2);
    CHECK(material_chunks[0].chunk_x == 0 && material_chunks[1].chunk_x == 1);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Material, 16, 0),
               0.025 * std::exp(-0.2 / 120.0), 0.00001);
    CHECK_NEAR(SampleCell(field, EWorldPlane::Pallid, 16, 0),
               0.025 * std::exp(-0.2 / 120.0), 0.00001);
}

TEST(DetachmentFieldOwnerGenerationCleanupAndSparseWorkCounters)
{
    CDetachmentField field;
    CHECK(field.SetBackground(EWorldPlane::Material, .6f));
    const SEntityHandle owner{3, 9, 2, 44};
    const SEntityHandle reused_id{3, 10, 2, 44};
    CHECK(field.UpsertSource({100, owner},
        {EWorldPlane::Pallid, CellCenter(200, 200), 0.f, 1.f, 0.f, 0.f}));
    CHECK(field.UpsertSource({100, reused_id},
        {EWorldPlane::Pallid, CellCenter(-200, -200), 0.f, 1.f, 0.f, 0.f}));
    field.Advance(0.2);
    CHECK(field.Stats().sources == 2);
    CHECK(field.Stats().active_chunks == 2);
    CHECK(field.Stats().cells_updated_last_step <= 10);
    CHECK(field.RemoveSourcesOwnedBy(owner) == 1);
    CHECK(field.Stats().sources == 1);
    CHECK(SampleCell(field, EWorldPlane::Pallid, 200, 200) > 0.6);
    CHECK(SampleCell(field, EWorldPlane::Pallid, -200, -200) > 0.6);
}

TEST(DetachmentFieldRestoreCleanupDropsOnlySourcesWhoseFullOwnerHandleIsMissing)
{
    CDetachmentField field;
    const SEntityHandle old_owner{17, 4, 8, 101};
    const SEntityHandle live_owner{17, 5, 8, 101};
    CHECK(field.UpsertSource({10, old_owner},
        {EWorldPlane::Material, CellCenter(0, 0), 0.f, 0.25f, 0.f, 0.f}));
    CHECK(field.UpsertSource({11, live_owner},
        {EWorldPlane::Material, CellCenter(2, 0), 0.f, 0.25f, 0.f, 0.f}));
    CHECK(field.UpsertSource({12, {}},
        {EWorldPlane::Material, CellCenter(4, 0), 0.f, 0.25f, 0.f, 0.f}));
    CHECK(field.RemoveSourcesWithMissingOwners([&](const SEntityHandle& handle) {
        return handle == live_owner;
    }) == 1);
    CHECK(field.Stats().sources == 2);
    CHECK(field.UpsertSource({13, {17, 6, 8, 0}},
        {EWorldPlane::Material, CellCenter(5, 0), 0.f, 0.25f, 0.f, 0.f}) == false);
}

TEST(DetachmentFieldSnapshotRestoresBackgroundsAndPendingPulseContinuity)
{
    CDetachmentField original;
    CHECK(original.SetBackground(EWorldPlane::Material, 0.2f));
    CHECK(original.SetBackground(EWorldPlane::Pallid, 0.7f));
    const SDetachmentSourceKey pulse_key{501, {}};
    CHECK(original.AddPulse(pulse_key, EWorldPlane::Pallid, CellCenter(4, -3), 0.f, 0.2f));
    original.Advance(0.1);
    const auto snapshot = original.CaptureSnapshot();
    CHECK(snapshot.valid && snapshot.pending_pulses.size() == 1);
    CHECK_NEAR(snapshot.accumulator_seconds, 0.1, 0.000001);

    CDetachmentField restored;
    std::string error;
    CHECK(restored.RestoreSnapshot(snapshot, error));
    CHECK(error.empty());
    CHECK_NEAR(restored.GetBackground(EWorldPlane::Material), 0.7, 0.000001);
    CHECK_NEAR(restored.GetBackground(EWorldPlane::Pallid), 0.7, 0.000001);
    CHECK(!restored.AddPulse(pulse_key, EWorldPlane::Pallid, CellCenter(4, -3), 0.f, 0.2f));

    original.Advance(0.1);
    restored.Advance(0.1);
    CHECK_NEAR(SampleCell(original, EWorldPlane::Pallid, 4, -3), 0.9, 0.000001);
    CHECK_NEAR(SampleCell(restored, EWorldPlane::Pallid, 4, -3), 0.9, 0.000001);
    CHECK(original.CaptureSnapshot().revision == restored.CaptureSnapshot().revision);
}

TEST(DetachmentFieldSnapshotRestoresTimedAndPersistentSources)
{
    CDetachmentField original;
    const SEntityHandle owner{8, 17, 3, 91};
    const SDetachmentSourceKey timed_key{701, owner};
    const SDetachmentSourceKey persistent_key{702, owner};
    CHECK(original.UpsertSource(timed_key,
        {EWorldPlane::Material, CellCenter(2, 2), 0.f, 0.5f, 0.f, 0.6f}));
    CHECK(original.UpsertSource(persistent_key,
        {EWorldPlane::Pallid, CellCenter(-2, -2), 0.f, 0.f, 0.25f, 0.f}));
    original.Advance(0.2);
    auto snapshot = original.CaptureSnapshot();
    CHECK(snapshot.valid && snapshot.sources.size() == 2);
    CHECK_NEAR(snapshot.sources[0].remaining_seconds, 0.4, 0.000001);

    CDetachmentField restored;
    std::string error;
    CHECK(restored.RestoreSnapshot(snapshot, error));
    CHECK(restored.Stats().sources == 2);
    CHECK(original.RemoveSourcesOwnedBy(owner) == 2);
    CHECK(restored.RemoveSourcesOwnedBy(owner) == 2);
    CHECK(restored.Stats().sources == 0);

    CHECK(original.UpsertSource(timed_key,
        {EWorldPlane::Material, CellCenter(2, 2), 0.f, 0.5f, 0.f, 0.6f}));
    original.Advance(0.2);
    snapshot = original.CaptureSnapshot();
    CHECK(snapshot.valid);
    CHECK(restored.RestoreSnapshot(snapshot, error));
    original.Advance(0.4);
    restored.Advance(0.4);
    CHECK(original.Stats().sources == 0 && restored.Stats().sources == 0);
}

TEST(DetachmentFieldSnapshotRejectsInvalidInputWithoutChangingExistingState)
{
    CDetachmentField field;
    CHECK(field.AddPulse({800, {}}, EWorldPlane::Material, CellCenter(0, 0), 0.f, 0.4f));
    field.Advance(0.2);
    const double previous_sample = field.Sample(EWorldPlane::Material, CellCenter(0, 0));
    const std::uint64_t previous_revision = field.FieldRevision();
    auto invalid = field.CaptureSnapshot();
    CHECK(invalid.valid && !invalid.chunks.empty());
    invalid.chunks.push_back(invalid.chunks.front());

    std::string error;
    CHECK(!field.RestoreSnapshot(invalid, error));
    CHECK(!error.empty());
    CHECK(field.FieldRevision() == previous_revision);
    CHECK_NEAR(field.Sample(EWorldPlane::Material, CellCenter(0, 0)), previous_sample, 0.000001);

    invalid = field.CaptureSnapshot();
    invalid.accumulator_seconds = CDetachmentField::fixed_step_seconds;
    CHECK(!field.RestoreSnapshot(invalid, error));
    CHECK(field.FieldRevision() == previous_revision);
    CHECK_NEAR(field.Sample(EWorldPlane::Material, CellCenter(0, 0)), previous_sample, 0.000001);
}
