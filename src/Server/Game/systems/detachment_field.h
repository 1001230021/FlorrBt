#pragma once

#include "../detachment.h"
#include "../entity.h"
#include "../../../Shared/math_types.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct SDetachmentSourceKey
{
    std::uint64_t id = 0;
    SEntityHandle owner;

    bool operator==(const SDetachmentSourceKey&) const = default;
};

struct SDetachmentSourceKeyHash
{
    std::size_t operator()(const SDetachmentSourceKey& key) const noexcept
    {
        std::size_t seed = std::hash<std::uint64_t>{}(key.id);
        const std::size_t owner_hash = SEntityHandleHash{}(key.owner);
        seed ^= owner_hash + 0x9e3779b9U + (seed << 6U) + (seed >> 2U);
        return seed;
    }
};

// Rates are per simulation second. A zero duration means that the source stays
// registered until removed. Source and sink rates are combined before the
// bounded exponential reaction is evaluated.
struct SDetachmentFieldSource
{
    EWorldPlane plane = EWorldPlane::Pallid;
    florrbt::Vector2f position{};
    float radius = 0.f;
    float source_rate = 0.f;
    float sink_rate = 0.f;
    float duration_seconds = 0.f;
};

struct SDetachmentChunkBounds
{
    // Inclusive chunk coordinates. Chunk coordinates are floor-divided cell
    // indices, so they may be negative for worlds using negative positions.
    int min_chunk_x = 0;
    int min_chunk_y = 0;
    int max_chunk_x = -1;
    int max_chunk_y = -1;
};

struct SDetachmentChunkSnapshot
{
    int chunk_x = 0;
    int chunk_y = 0;
    // Signed (absolute concentration - world background), in units of 1/32767.
    std::array<std::int16_t, 256> deviations{};
    std::uint64_t revision = 0;
};

struct SDetachmentFieldStats
{
    std::uint64_t steps = 0;
    std::uint64_t revision = 0;
    std::size_t active_chunks = 0;
    std::size_t active_cells = 0;
    std::size_t cells_updated_last_step = 0;
    std::size_t sources = 0;
    std::size_t pending_pulses = 0;
};

struct SDetachmentFieldChunkState
{
    EWorldPlane plane = EWorldPlane::Material;
    int chunk_x = 0;
    int chunk_y = 0;
    std::array<std::int16_t, 256> deviations{};
    std::uint64_t revision = 0;
};

struct SDetachmentFieldSourceState
{
    SDetachmentSourceKey key;
    SDetachmentFieldSource source;
    // Persistent sources have source.duration_seconds == 0 and remaining == 0.
    // Timed sources retain their remaining simulation seconds here.
    double remaining_seconds = 0.0;
};

struct SDetachmentFieldPulseState
{
    SDetachmentSourceKey key;
    EWorldPlane plane = EWorldPlane::Pallid;
    florrbt::Vector2f position{};
    float radius = 0.f;
    float impulse = 0.f;
};

struct SDetachmentFieldSnapshot
{
    static constexpr std::uint32_t current_version = 4;
    std::uint32_t version = current_version;
    bool valid = true;
    // The second entry is retained only to read legacy two-plane snapshots.
    std::array<double, 2> backgrounds{{0.0, 0.0}};
    std::vector<SDetachmentFieldChunkState> chunks;
    std::vector<SDetachmentFieldSourceState> sources;
    std::vector<SDetachmentFieldPulseState> pending_pulses;
    // Insertion/eviction order is retained so replay deduplication survives a restore.
    std::vector<SDetachmentSourceKey> recent_pulse_keys;
    double accumulator_seconds = 0.0;
    std::uint64_t revision = 1;
};

// Sparse concentration field owned by a single CGameWorld. Concentrations are
// stored as deviations from the world background; absent cells sample as
// that background. It deliberately has no dependency on map wall geometry.
class CDetachmentField
{
  public:
    static constexpr int default_cell_size = 64;
    static constexpr int minimum_cell_size = 32;
    static constexpr int maximum_cell_size = 256;
    // Compatibility constant for tests and default geometry calculations.
    static constexpr int cell_size = default_cell_size;
    static constexpr int chunk_size = 16;
    static constexpr double diffusion_coefficient = 1024.0;
    static constexpr double fixed_step_seconds = 0.2;
    static constexpr double field_time_constant_seconds = 120.0;
    static constexpr double prune_threshold = 1.0 / 255.0;
    static constexpr std::size_t maximum_snapshot_chunks = 4096;
    static constexpr std::size_t maximum_sources = 64;
    static constexpr std::size_t maximum_pending_pulses = 256;
    static constexpr std::size_t maximum_pulse_history = 4096;
    static constexpr double maximum_snapshot_accumulator_seconds = fixed_step_seconds;

    explicit CDetachmentField(int configured_cell_size = default_cell_size);

    int GetCellSize() const { return m_cell_size; }
    static constexpr int GetChunkSize() { return chunk_size; }
    float GetBackground(EWorldPlane plane) const;
    std::uint64_t FieldRevision() const { return m_revision; }
    const SDetachmentFieldStats& Stats() const { return m_stats; }

    bool SetBackground(EWorldPlane plane, float concentration);
    float Sample(EWorldPlane plane, florrbt::Vector2f position) const;
    bool SetCellConcentration(EWorldPlane plane, florrbt::Vector2f position, float concentration);

    bool UpsertSource(const SDetachmentSourceKey& key, const SDetachmentFieldSource& source);
    bool RemoveSource(const SDetachmentSourceKey& key);
    std::size_t RemoveSourcesOwnedBy(const SEntityHandle& owner);
    std::size_t RemoveSourcesWithMissingOwners(const std::function<bool(const SEntityHandle&)>& owner_exists);
    // A pulse is a signed concentration delta, applied once and bounded to
    // [0,1]. Repeated event keys are ignored for a bounded recent-key window.
    bool AddPulse(const SDetachmentSourceKey& event_key, EWorldPlane plane, florrbt::Vector2f position,
                  float radius, float impulse);

    // `elapsed_seconds` is simulation time. Partial frames accumulate and only
    // complete 0.2s field steps advance the sparse grid.
    void Advance(double elapsed_seconds);

    SDetachmentFieldSnapshot CaptureSnapshot() const;
    bool RestoreSnapshot(const SDetachmentFieldSnapshot& snapshot, std::string& error);

    // Returns only currently active/source-touched chunks in the inclusive
    // bounds. Missing chunks represent a full chunk at the plane background.
    std::vector<SDetachmentChunkSnapshot> GetChunks(EWorldPlane plane, SDetachmentChunkBounds bounds) const;

  private:
    struct SCellCoord
    {
        int x = 0;
        int y = 0;
        bool operator==(const SCellCoord&) const = default;
        bool operator<(const SCellCoord& other) const
        {
            return x < other.x || (x == other.x && y < other.y);
        }
    };
    struct SCellCoordHash
    {
        std::size_t operator()(const SCellCoord& cell) const noexcept;
    };
    struct SChunk
    {
        std::array<float, chunk_size * chunk_size> current{};
        std::array<float, chunk_size * chunk_size> next{};
        std::uint64_t revision = 0;
    };
    struct SActiveSource
    {
        SDetachmentFieldSource definition;
        double remaining_seconds = 0.0;
    };
    struct SPulse
    {
        SDetachmentSourceKey key;
        EWorldPlane plane = EWorldPlane::Pallid;
        florrbt::Vector2f position{};
        float radius = 0.f;
        float impulse = 0.f;
    };
    struct SCellRates
    {
        double source = 0.0;
        double sink = 0.0;
        bool touched = false;
    };
    struct SEdge
    {
        SCellCoord first;
        SCellCoord second;
        bool operator==(const SEdge&) const = default;
    };
    struct SEdgeHash
    {
        std::size_t operator()(const SEdge& edge) const noexcept;
    };

    using TChunks = std::map<SCellCoord, SChunk>;
    std::array<TChunks, 1> m_chunks;
    int m_cell_size = default_cell_size;
    std::array<double, 1> m_background{{0.0}};
    std::unordered_map<SDetachmentSourceKey, SActiveSource, SDetachmentSourceKeyHash> m_sources;
    std::vector<SPulse> m_pending_pulses;
    std::unordered_set<SDetachmentSourceKey, SDetachmentSourceKeyHash> m_recent_pulse_keys;
    std::deque<SDetachmentSourceKey> m_recent_pulse_order;
    double m_accumulator = 0.0;
    std::uint64_t m_revision = 1;
    SDetachmentFieldStats m_stats;

    static std::size_t PlaneIndex(EWorldPlane plane);
    static bool ValidPosition(florrbt::Vector2f position);
    bool ToCell(florrbt::Vector2f position, SCellCoord& cell) const;
    static SCellCoord ChunkForCell(SCellCoord cell);
    static std::size_t LocalIndex(SCellCoord cell);
    static std::int16_t Quantize(double deviation);
    static bool ValidSourceKey(const SDetachmentSourceKey& key);
    double CellDelta(EWorldPlane plane, SCellCoord cell) const;
    double CellConcentration(EWorldPlane plane, SCellCoord cell) const;
    SChunk& EnsureChunk(EWorldPlane plane, SCellCoord cell);
    SDetachmentChunkSnapshot Snapshot(EWorldPlane plane, SCellCoord chunk_coord, const SChunk& chunk) const;
    void RunStep();
    void AddKernel(EWorldPlane plane, florrbt::Vector2f position, float radius,
                   const std::function<void(SCellCoord, double)>& callback) const;
};
