#include "detachment_field.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>
#include <tuple>

namespace
{
constexpr double kSourceRadiusLimit = 1024.0;
constexpr double kSourceRateLimit = 10.0;
constexpr double kSourceDurationLimit = 365.0 * 24.0 * 60.0 * 60.0;
constexpr double kMaximumFieldCatchUp = 30.0;
constexpr double kPiOverFourRoot = 0.7071067811865475244;

int FloorDiv(int value, int divisor)
{
    const int quotient = value / divisor;
    const int remainder = value % divisor;
    return remainder < 0 ? quotient - 1 : quotient;
}

int PositiveMod(int value, int divisor)
{
    const int remainder = value % divisor;
    return remainder < 0 ? remainder + divisor : remainder;
}

bool ValidKernelBounds(florrbt::Vector2f position, float radius, int cell_size)
{
    const double padding = static_cast<double>(radius) + cell_size * kPiOverFourRoot;
    const double lower = static_cast<double>((std::numeric_limits<std::int16_t>::min)()) *
                         CDetachmentField::chunk_size * cell_size;
    const double upper = (static_cast<double>((std::numeric_limits<std::int16_t>::max)()) + 1.0) *
                         CDetachmentField::chunk_size * cell_size;
    return static_cast<double>(position.x) - padding >= lower &&
           static_cast<double>(position.x) + padding < upper &&
           static_cast<double>(position.y) - padding >= lower &&
           static_cast<double>(position.y) + padding < upper;
}
}

CDetachmentField::CDetachmentField(int configured_cell_size)
    : m_cell_size(configured_cell_size >= minimum_cell_size && configured_cell_size <= maximum_cell_size
                      ? configured_cell_size : default_cell_size)
{
    m_stats.revision = m_revision;
}

std::size_t CDetachmentField::PlaneIndex(EWorldPlane plane)
{
    return static_cast<std::size_t>(plane) <= 1 ? 0 : 1;
}

bool CDetachmentField::ValidPosition(florrbt::Vector2f position)
{
    return std::isfinite(position.x) && std::isfinite(position.y);
}

bool CDetachmentField::ToCell(florrbt::Vector2f position, SCellCoord& cell) const
{
    if (!ValidPosition(position)) return false;
    const double x = std::floor(static_cast<double>(position.x) / m_cell_size);
    const double y = std::floor(static_cast<double>(position.y) / m_cell_size);
    if (x < (std::numeric_limits<int>::min)() || x > (std::numeric_limits<int>::max)() ||
        y < (std::numeric_limits<int>::min)() || y > (std::numeric_limits<int>::max)())
        return false;
    cell = {static_cast<int>(x), static_cast<int>(y)};
    return true;
}

CDetachmentField::SCellCoord CDetachmentField::ChunkForCell(SCellCoord cell)
{
    return {FloorDiv(cell.x, chunk_size), FloorDiv(cell.y, chunk_size)};
}

std::size_t CDetachmentField::LocalIndex(SCellCoord cell)
{
    const int local_x = PositiveMod(cell.x, chunk_size);
    const int local_y = PositiveMod(cell.y, chunk_size);
    return static_cast<std::size_t>(local_y * chunk_size + local_x);
}

std::size_t CDetachmentField::SCellCoordHash::operator()(const SCellCoord& cell) const noexcept
{
    std::size_t seed = std::hash<int>{}(cell.x);
    seed ^= std::hash<int>{}(cell.y) + 0x9e3779b9U + (seed << 6U) + (seed >> 2U);
    return seed;
}

std::size_t CDetachmentField::SEdgeHash::operator()(const SEdge& edge) const noexcept
{
    const SCellCoordHash hash_cell;
    std::size_t seed = hash_cell(edge.first);
    seed ^= hash_cell(edge.second) + 0x9e3779b9U + (seed << 6U) + (seed >> 2U);
    return seed;
}

float CDetachmentField::GetBackground(EWorldPlane plane) const
{
    const std::size_t index = PlaneIndex(plane);
    return index < m_background.size() ? static_cast<float>(m_background[index]) : 0.f;
}

std::int16_t CDetachmentField::Quantize(double deviation)
{
    const double bounded = std::clamp(deviation, -1.0, 1.0);
    return static_cast<std::int16_t>(std::lround(bounded * 32767.0));
}

bool CDetachmentField::ValidSourceKey(const SDetachmentSourceKey& key)
{
    if (key.id == 0) return false;
    if (key.owner.IsValid()) return key.owner.HasWorldIdentity();
    return key.owner.id == -1 && key.owner.generation == 0 && key.owner.world_id == 0 &&
           key.owner.world_instance_generation == 0;
}

double CDetachmentField::CellDelta(EWorldPlane plane, SCellCoord cell) const
{
    const std::size_t index = PlaneIndex(plane);
    if (index >= m_chunks.size()) return 0.0;
    const auto& chunks = m_chunks[index];
    const auto it = chunks.find(ChunkForCell(cell));
    return it == chunks.end() ? 0.0 : it->second.current[LocalIndex(cell)];
}

double CDetachmentField::CellConcentration(EWorldPlane plane, SCellCoord cell) const
{
    const std::size_t index = PlaneIndex(plane);
    if (index >= m_background.size()) return 0.0;
    return std::clamp(m_background[index] + CellDelta(plane, cell), 0.0, 1.0);
}

CDetachmentField::SChunk& CDetachmentField::EnsureChunk(EWorldPlane plane, SCellCoord cell)
{
    return m_chunks[PlaneIndex(plane)][ChunkForCell(cell)];
}

SDetachmentChunkSnapshot CDetachmentField::Snapshot(EWorldPlane plane, SCellCoord chunk_coord,
                                                     const SChunk& chunk) const
{
    SDetachmentChunkSnapshot result;
    result.chunk_x = chunk_coord.x;
    result.chunk_y = chunk_coord.y;
    result.revision = chunk.revision;
    (void)plane;
    for (std::size_t index = 0; index < chunk.current.size(); ++index)
        result.deviations[index] = Quantize(chunk.current[index]);
    return result;
}

bool CDetachmentField::SetBackground(EWorldPlane plane, float concentration)
{
    const std::size_t plane_index = PlaneIndex(plane);
    if (plane_index >= m_background.size() || !std::isfinite(concentration) || concentration < 0.f ||
        concentration > 1.f)
        return false;
    const double next_background = concentration;
    if (m_background[plane_index] == next_background) return true;

    auto& chunks = m_chunks[plane_index];
    m_background[plane_index] = next_background;
    ++m_revision;
    for (auto& [coord, chunk] : chunks)
    {
        (void)coord;
        bool changed = false;
        for (float& value : chunk.current)
        {
            const float bounded = static_cast<float>(std::clamp(static_cast<double>(value),
                -next_background, 1.0 - next_background));
            changed |= bounded != value;
            value = bounded;
        }
        chunk.next.fill(0.f);
        if (changed) chunk.revision = m_revision;
    }
    std::erase_if(chunks, [](const auto& entry) {
        return std::all_of(entry.second.current.begin(), entry.second.current.end(),
            [](float value) { return value == 0.f; });
    });
    m_stats.active_chunks = m_chunks[0].size();
    m_stats.active_cells = 0;
    for (const auto& plane_chunks : m_chunks)
        for (const auto& [coord, chunk] : plane_chunks)
        {
            (void)coord;
            m_stats.active_cells += static_cast<std::size_t>(std::count_if(
                chunk.current.begin(), chunk.current.end(), [](float value) { return value != 0.f; }));
        }
    m_stats.revision = m_revision;
    return true;
}

float CDetachmentField::Sample(EWorldPlane plane, florrbt::Vector2f position) const
{
    const std::size_t plane_index = PlaneIndex(plane);
    if (plane_index >= m_background.size()) return 0.f;
    if (!ValidPosition(position)) return static_cast<float>(m_background[plane_index]);
    const double grid_x = static_cast<double>(position.x) / m_cell_size - 0.5;
    const double grid_y = static_cast<double>(position.y) / m_cell_size - 0.5;
    const double floor_x = std::floor(grid_x);
    const double floor_y = std::floor(grid_y);
    if (floor_x < (std::numeric_limits<int>::min)() || floor_x >= (std::numeric_limits<int>::max)() ||
        floor_y < (std::numeric_limits<int>::min)() || floor_y >= (std::numeric_limits<int>::max)())
        return static_cast<float>(m_background[plane_index]);

    const int x0 = static_cast<int>(floor_x);
    const int y0 = static_cast<int>(floor_y);
    const double fx = grid_x - floor_x;
    const double fy = grid_y - floor_y;
    const double c00 = CellConcentration(plane, {x0, y0});
    const double c10 = CellConcentration(plane, {x0 + 1, y0});
    const double c01 = CellConcentration(plane, {x0, y0 + 1});
    const double c11 = CellConcentration(plane, {x0 + 1, y0 + 1});
    const double top = c00 + (c10 - c00) * fx;
    const double bottom = c01 + (c11 - c01) * fx;
    return static_cast<float>(std::clamp(top + (bottom - top) * fy, 0.0, 1.0));
}

bool CDetachmentField::SetCellConcentration(EWorldPlane plane, florrbt::Vector2f position, float concentration)
{
    const std::size_t plane_index = PlaneIndex(plane);
    SCellCoord cell;
    if (plane_index >= m_chunks.size() || !ValidPosition(position) || !std::isfinite(concentration) ||
        concentration < 0.f || concentration > 1.f || !ToCell(position, cell))
        return false;

    double deviation = static_cast<double>(concentration) - m_background[plane_index];
    if (std::abs(deviation) < prune_threshold) deviation = 0.0;
    const SCellCoord chunk_coord = ChunkForCell(cell);
    if (chunk_coord.x < (std::numeric_limits<std::int16_t>::min)() ||
        chunk_coord.x > (std::numeric_limits<std::int16_t>::max)() ||
        chunk_coord.y < (std::numeric_limits<std::int16_t>::min)() ||
        chunk_coord.y > (std::numeric_limits<std::int16_t>::max)())
        return false;
    auto& chunks = m_chunks[plane_index];
    auto chunk_it = chunks.find(chunk_coord);
    if (chunk_it == chunks.end() && deviation == 0.0) return true;

    SChunk& chunk = chunk_it == chunks.end() ? EnsureChunk(plane, cell) : chunk_it->second;
    const std::size_t local_index = LocalIndex(cell);
    const float next = static_cast<float>(deviation);
    if (chunk.current[local_index] == next) return true;

    chunk.current[local_index] = next;
    chunk.next[local_index] = 0.f;
    ++m_revision;
    if (m_revision == 0) ++m_revision;
    chunk.revision = m_revision;

    if (std::all_of(chunk.current.begin(), chunk.current.end(), [](float value) { return value == 0.f; }))
        chunks.erase(chunk_coord);

    m_stats.revision = m_revision;
    m_stats.active_chunks = m_chunks[0].size();
    m_stats.active_cells = 0;
    for (const auto& plane_chunks : m_chunks)
        for (const auto& [coord, active_chunk] : plane_chunks)
        {
            (void)coord;
            m_stats.active_cells += static_cast<std::size_t>(std::count_if(
                active_chunk.current.begin(), active_chunk.current.end(), [](float value) { return value != 0.f; }));
        }
    return true;
}

bool CDetachmentField::UpsertSource(const SDetachmentSourceKey& key, const SDetachmentFieldSource& source)
{
    if (!ValidSourceKey(key) || PlaneIndex(source.plane) >= m_background.size() ||
        !ValidPosition(source.position) || !std::isfinite(source.radius) || source.radius < 0.f ||
        source.radius > kSourceRadiusLimit || !std::isfinite(source.source_rate) || source.source_rate < 0.f ||
        source.source_rate > kSourceRateLimit || !std::isfinite(source.sink_rate) || source.sink_rate < 0.f ||
        source.sink_rate > kSourceRateLimit || !std::isfinite(source.duration_seconds) ||
        source.duration_seconds < 0.f || source.duration_seconds > kSourceDurationLimit ||
        (source.source_rate == 0.f && source.sink_rate == 0.f) ||
        !ValidKernelBounds(source.position, source.radius, m_cell_size))
        return false;
    if (!m_sources.contains(key) && m_sources.size() >= maximum_sources) return false;
    auto normalized = source;
    normalized.plane = EWorldPlane::Material;
    m_sources.insert_or_assign(key, SActiveSource{normalized, source.duration_seconds});
    m_stats.sources = m_sources.size();
    return true;
}

bool CDetachmentField::RemoveSource(const SDetachmentSourceKey& key)
{
    const bool removed = m_sources.erase(key) != 0;
    m_stats.sources = m_sources.size();
    return removed;
}

std::size_t CDetachmentField::RemoveSourcesOwnedBy(const SEntityHandle& owner)
{
    if (!owner.IsValid()) return 0;
    std::size_t removed = 0;
    for (auto it = m_sources.begin(); it != m_sources.end();)
    {
        if (it->first.owner.RefersTo(owner))
        {
            it = m_sources.erase(it);
            ++removed;
        }
        else ++it;
    }
    const auto pulse_end = std::remove_if(m_pending_pulses.begin(), m_pending_pulses.end(), [&](const SPulse& pulse) {
        return pulse.key.owner.RefersTo(owner);
    });
    m_pending_pulses.erase(pulse_end, m_pending_pulses.end());
    m_stats.sources = m_sources.size();
    m_stats.pending_pulses = m_pending_pulses.size();
    return removed;
}

std::size_t CDetachmentField::RemoveSourcesWithMissingOwners(
    const std::function<bool(const SEntityHandle&)>& owner_exists)
{
    if (!owner_exists) return 0;
    std::size_t removed = 0;
    for (auto it = m_sources.begin(); it != m_sources.end();)
    {
        const SEntityHandle& owner = it->first.owner;
        if (owner.IsValid() && !owner_exists(owner))
        {
            it = m_sources.erase(it);
            ++removed;
        }
        else ++it;
    }
    const auto pulse_end = std::remove_if(m_pending_pulses.begin(), m_pending_pulses.end(), [&](const SPulse& pulse) {
        return pulse.key.owner.IsValid() && !owner_exists(pulse.key.owner);
    });
    m_pending_pulses.erase(pulse_end, m_pending_pulses.end());
    m_stats.sources = m_sources.size();
    m_stats.pending_pulses = m_pending_pulses.size();
    return removed;
}

bool CDetachmentField::AddPulse(const SDetachmentSourceKey& event_key, EWorldPlane plane,
                                florrbt::Vector2f position, float radius, float impulse)
{
    if (!ValidSourceKey(event_key) || PlaneIndex(plane) >= m_background.size() || !ValidPosition(position) ||
        !std::isfinite(radius) || radius < 0.f || radius > kSourceRadiusLimit ||
        !std::isfinite(impulse) ||
        impulse < -1.f || impulse > 1.f || impulse == 0.f ||
        m_pending_pulses.size() >= maximum_pending_pulses ||
        m_recent_pulse_keys.contains(event_key) || !ValidKernelBounds(position, radius, m_cell_size))
        return false;
    m_pending_pulses.push_back({event_key, EWorldPlane::Material, position, radius, impulse});
    m_recent_pulse_keys.insert(event_key);
    m_recent_pulse_order.push_back(event_key);
    while (m_recent_pulse_order.size() > maximum_pulse_history)
    {
        m_recent_pulse_keys.erase(m_recent_pulse_order.front());
        m_recent_pulse_order.pop_front();
    }
    m_stats.pending_pulses = m_pending_pulses.size();
    return true;
}

void CDetachmentField::AddKernel(EWorldPlane plane, florrbt::Vector2f position, float radius,
                                 const std::function<void(SCellCoord, double)>& callback) const
{
    if (radius == 0.f)
    {
        SCellCoord cell;
        if (ToCell(position, cell)) callback(cell, 1.0);
        return;
    }
    (void)plane;
    const double effective_radius = static_cast<double>(radius) + m_cell_size * kPiOverFourRoot;
    const double minimum_x = std::floor((static_cast<double>(position.x) - effective_radius - m_cell_size * 0.5) /
                                        m_cell_size);
    const double maximum_x = std::floor((static_cast<double>(position.x) + effective_radius - m_cell_size * 0.5) /
                                        m_cell_size);
    const double minimum_y = std::floor((static_cast<double>(position.y) - effective_radius - m_cell_size * 0.5) /
                                        m_cell_size);
    const double maximum_y = std::floor((static_cast<double>(position.y) + effective_radius - m_cell_size * 0.5) /
                                        m_cell_size);
    if (minimum_x < (std::numeric_limits<int>::min)() || maximum_x > (std::numeric_limits<int>::max)() ||
        minimum_y < (std::numeric_limits<int>::min)() || maximum_y > (std::numeric_limits<int>::max)()) return;
    for (std::int64_t y = static_cast<std::int64_t>(minimum_y); y <= static_cast<std::int64_t>(maximum_y); ++y)
        for (std::int64_t x = static_cast<std::int64_t>(minimum_x); x <= static_cast<std::int64_t>(maximum_x); ++x)
        {
            const double center_x = (static_cast<double>(x) + 0.5) * m_cell_size;
            const double center_y = (static_cast<double>(y) + 0.5) * m_cell_size;
            const double dx = center_x - position.x;
            const double dy = center_y - position.y;
            const double distance = std::sqrt(dx * dx + dy * dy);
            const double weight = 1.0 - distance / effective_radius;
            if (weight > 0.0) callback({static_cast<int>(x), static_cast<int>(y)}, weight);
        }
}

void CDetachmentField::Advance(double elapsed_seconds)
{
    if (!(elapsed_seconds > 0.0) || !std::isfinite(elapsed_seconds)) return;
    // Bound one world dispatch to 150 field steps; normal world frames are much
    // smaller, while this prevents corrupt synthetic time jumps from stalling.
    m_accumulator += std::min(elapsed_seconds, kMaximumFieldCatchUp);
    std::size_t steps = 0;
    while (m_accumulator + 1e-12 >= fixed_step_seconds && steps < 150)
    {
        RunStep();
        m_accumulator = std::max(0.0, m_accumulator - fixed_step_seconds);
        ++steps;
    }
    m_stats.steps += steps;
    m_stats.revision = m_revision;
}

void CDetachmentField::RunStep()
{
    const double alpha = diffusion_coefficient * fixed_step_seconds /
                         (static_cast<double>(m_cell_size) * m_cell_size);
    if (4.0 * alpha > 0.8 + 1e-12) throw std::logic_error("Unstable detachment field diffusion coefficient");

    std::array<std::map<SCellCoord, SDetachmentChunkSnapshot>, 1> before;
    for (std::size_t plane_index = 0; plane_index < m_chunks.size(); ++plane_index)
    {
        const EWorldPlane plane = static_cast<EWorldPlane>(plane_index);
        for (const auto& [coord, chunk] : m_chunks[plane_index])
            before[plane_index].emplace(coord, Snapshot(plane, coord, chunk));
        for (auto& [coord, chunk] : m_chunks[plane_index])
        {
            (void)coord;
            chunk.next.fill(0.f);
        }
    }

    std::array<std::unordered_map<SCellCoord, SCellRates, SCellCoordHash>, 1> cell_rates;
    std::array<std::unordered_map<SCellCoord, double, SCellCoordHash>, 1> pulse_impulses;
    std::array<std::unordered_set<SCellCoord, SCellCoordHash>, 1> source_chunks;
    std::array<std::unordered_set<SCellCoord, SCellCoordHash>, 1> candidates;
    std::vector<const std::pair<const SDetachmentSourceKey, SActiveSource>*> ordered_sources;
    ordered_sources.reserve(m_sources.size());
    for (const auto& source : m_sources) ordered_sources.push_back(&source);
    std::sort(ordered_sources.begin(), ordered_sources.end(), [](const auto* lhs, const auto* rhs) {
        const auto& a = lhs->first;
        const auto& b = rhs->first;
        return std::tie(a.id, a.owner.world_id, a.owner.world_instance_generation, a.owner.id, a.owner.generation) <
               std::tie(b.id, b.owner.world_id, b.owner.world_instance_generation, b.owner.id, b.owner.generation);
    });
    for (const auto* source_ptr : ordered_sources)
    {
        const auto& active = source_ptr->second;
        const std::size_t plane_index = PlaneIndex(active.definition.plane);
        // Sources can expire between 5 Hz field steps. Apply the final partial
        // interval as a step-averaged rate so the source contributes for no
        // more than its remaining simulation duration (sub-step timing error
        // is bounded by one field step).
        const double active_fraction = active.definition.duration_seconds > 0.0
            ? std::clamp(active.remaining_seconds / fixed_step_seconds, 0.0, 1.0)
            : 1.0;
        AddKernel(active.definition.plane, active.definition.position, active.definition.radius,
                  [&](SCellCoord cell, double weight) {
            auto& rates = cell_rates[plane_index][cell];
            rates.source += static_cast<double>(active.definition.source_rate) * weight * active_fraction;
            rates.sink += static_cast<double>(active.definition.sink_rate) * weight * active_fraction;
            rates.touched = true;
            candidates[plane_index].insert(cell);
            source_chunks[plane_index].insert(ChunkForCell(cell));
        });
    }

    for (std::size_t plane_index = 0; plane_index < m_chunks.size(); ++plane_index)
    {
        auto& chunks = m_chunks[plane_index];
        for (const auto& [chunk_coord, chunk] : chunks)
            for (int local_y = 0; local_y < chunk_size; ++local_y)
                for (int local_x = 0; local_x < chunk_size; ++local_x)
                {
                    const std::size_t local = static_cast<std::size_t>(local_y * chunk_size + local_x);
                    if (chunk.current[local] == 0.0) continue;
                    candidates[plane_index].insert({chunk_coord.x * chunk_size + local_x,
                                                    chunk_coord.y * chunk_size + local_y});
                }
    }

    for (const SPulse& pulse : m_pending_pulses)
    {
        const std::size_t plane_index = PlaneIndex(pulse.plane);
        AddKernel(pulse.plane, pulse.position, pulse.radius, [&](SCellCoord cell, double weight) {
            pulse_impulses[plane_index][cell] += static_cast<double>(pulse.impulse) * weight;
            candidates[plane_index].insert(cell);
        });
    }

    for (std::size_t plane_index = 0; plane_index < m_chunks.size(); ++plane_index)
    {
        const EWorldPlane plane = static_cast<EWorldPlane>(plane_index);
        for (const SCellCoord cell : candidates[plane_index])
        {
            SChunk& chunk = EnsureChunk(plane, cell);
            chunk.next[LocalIndex(cell)] = static_cast<float>(CellDelta(plane, cell));
        }
    }

    std::array<std::unordered_set<SEdge, SEdgeHash>, 1> edges;
    constexpr std::array<SCellCoord, 4> neighbors{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    const auto less_cell = [](SCellCoord lhs, SCellCoord rhs) {
        return lhs.x < rhs.x || (lhs.x == rhs.x && lhs.y < rhs.y);
    };
    for (std::size_t plane_index = 0; plane_index < m_chunks.size(); ++plane_index)
        for (const SCellCoord cell : candidates[plane_index])
            for (const SCellCoord offset : neighbors)
            {
                const std::int64_t nx = static_cast<std::int64_t>(cell.x) + offset.x;
                const std::int64_t ny = static_cast<std::int64_t>(cell.y) + offset.y;
                if (nx < (std::numeric_limits<int>::min)() || nx > (std::numeric_limits<int>::max)() ||
                    ny < (std::numeric_limits<int>::min)() || ny > (std::numeric_limits<int>::max)()) continue;
                const SCellCoord neighbor{static_cast<int>(nx), static_cast<int>(ny)};
                edges[plane_index].insert(less_cell(cell, neighbor) ? SEdge{cell, neighbor} : SEdge{neighbor, cell});
            }

    std::array<std::unordered_set<SCellCoord, SCellCoordHash>, 1> touched_cells = candidates;
    std::size_t updated_cell_count = 0;
    for (std::size_t plane_index = 0; plane_index < m_chunks.size(); ++plane_index)
    {
        const EWorldPlane plane = static_cast<EWorldPlane>(plane_index);
        std::vector<SEdge> ordered_edges(edges[plane_index].begin(), edges[plane_index].end());
        std::sort(ordered_edges.begin(), ordered_edges.end(), [](const SEdge& lhs, const SEdge& rhs) {
            return std::tie(lhs.first.x, lhs.first.y, lhs.second.x, lhs.second.y) <
                   std::tie(rhs.first.x, rhs.first.y, rhs.second.x, rhs.second.y);
        });
        for (const SEdge& edge : ordered_edges)
        {
            const double first = CellDelta(plane, edge.first);
            const double second = CellDelta(plane, edge.second);
            const double flux = alpha * (first - second);
            if (flux == 0.0) continue;
            auto& first_next = EnsureChunk(plane, edge.first).next[LocalIndex(edge.first)];
            auto& second_next = EnsureChunk(plane, edge.second).next[LocalIndex(edge.second)];
            first_next = static_cast<float>(static_cast<double>(first_next) - flux);
            second_next = static_cast<float>(static_cast<double>(second_next) + flux);
            touched_cells[plane_index].insert(edge.first);
            touched_cells[plane_index].insert(edge.second);
        }
    }

    // Exact reaction towards the environmental background, with all sources
    // and sinks for a cell combined before integration.
    const double lambda = 1.0 / field_time_constant_seconds;
    for (std::size_t plane_index = 0; plane_index < m_chunks.size(); ++plane_index)
    {
        const EWorldPlane plane = static_cast<EWorldPlane>(plane_index);
        const double background = m_background[plane_index];
        for (const SCellCoord cell : touched_cells[plane_index])
        {
            SChunk& chunk = EnsureChunk(plane, cell);
            double concentration = background + chunk.next[LocalIndex(cell)];
            const auto rate_it = cell_rates[plane_index].find(cell);
            const double source_rate = rate_it == cell_rates[plane_index].end() ? 0.0 : rate_it->second.source;
            const double sink_rate = rate_it == cell_rates[plane_index].end() ? 0.0 : rate_it->second.sink;
            const double a = source_rate + lambda * background;
            const double b = sink_rate + lambda * (1.0 - background);
            const double total_rate = a + b;
            if (total_rate > 0.0)
            {
                const double equilibrium = a / total_rate;
                concentration = equilibrium + (concentration - equilibrium) * std::exp(-total_rate * fixed_step_seconds);
            }

            // Apply queued one-shot impulses after the continuous reaction.
            if (const auto pulse_it = pulse_impulses[plane_index].find(cell);
                pulse_it != pulse_impulses[plane_index].end())
                concentration += pulse_it->second;
            concentration = std::clamp(concentration, 0.0, 1.0);
            const double deviation = concentration - background;
            const bool source_touches = rate_it != cell_rates[plane_index].end() && rate_it->second.touched;
            chunk.next[LocalIndex(cell)] = std::abs(deviation) < prune_threshold && !source_touches
                                                ? 0.f : static_cast<float>(deviation);
            ++updated_cell_count;
        }
    }

    for (std::size_t plane_index = 0; plane_index < m_chunks.size(); ++plane_index)
    {
        auto& chunks = m_chunks[plane_index];
        const EWorldPlane plane = static_cast<EWorldPlane>(plane_index);
        for (auto& [coord, chunk] : chunks)
        {
            (void)coord;
            chunk.current.swap(chunk.next);
            chunk.next.fill(0.f);
        }
        for (auto it = chunks.begin(); it != chunks.end();)
        {
            const bool has_deviation = std::any_of(it->second.current.begin(), it->second.current.end(),
                                                   [](double delta) { return delta != 0.0; });
            const bool has_source = source_chunks[plane_index].contains(it->first);
            if (!has_deviation && !has_source) it = chunks.erase(it);
            else ++it;
        }
        (void)plane;
    }

    // Quantized changes are the observable changes needed by chunk replication.
    std::array<std::unordered_set<SCellCoord, SCellCoordHash>, 1> changed_chunks;
    for (std::size_t plane_index = 0; plane_index < m_chunks.size(); ++plane_index)
    {
        const EWorldPlane plane = static_cast<EWorldPlane>(plane_index);
        auto& chunks = m_chunks[plane_index];
        for (const auto& [coord, chunk] : chunks)
        {
            const auto old = before[plane_index].find(coord);
            const bool changed = old == before[plane_index].end() ||
                old->second.deviations != Snapshot(plane, coord, chunk).deviations;
            if (changed) changed_chunks[plane_index].insert(coord);
        }
        for (const auto& [coord, old_snapshot] : before[plane_index])
        {
            if (chunks.contains(coord)) continue;
            if (std::any_of(old_snapshot.deviations.begin(), old_snapshot.deviations.end(),
                            [](std::int16_t value) { return value != 0; }))
                changed_chunks[plane_index].insert(coord);
        }
    }
    const bool any_change = !changed_chunks[0].empty();
    if (any_change) ++m_revision;
    for (std::size_t plane_index = 0; plane_index < m_chunks.size(); ++plane_index)
        for (const SCellCoord coord : changed_chunks[plane_index])
            if (auto it = m_chunks[plane_index].find(coord); it != m_chunks[plane_index].end())
                it->second.revision = m_revision;

    for (auto it = m_sources.begin(); it != m_sources.end();)
    {
        if (it->second.definition.duration_seconds > 0.0)
        {
            it->second.remaining_seconds = std::max(0.0, it->second.remaining_seconds - fixed_step_seconds);
            if (it->second.remaining_seconds <= 1e-6)
            {
                it = m_sources.erase(it);
                continue;
            }
        }
        ++it;
    }
    m_pending_pulses.clear();

    m_stats.revision = m_revision;
    m_stats.active_chunks = m_chunks[0].size();
    m_stats.active_cells = 0;
    for (const auto& plane_chunks : m_chunks)
        for (const auto& [coord, chunk] : plane_chunks)
        {
            (void)coord;
            m_stats.active_cells += static_cast<std::size_t>(std::count_if(
                chunk.current.begin(), chunk.current.end(), [](float delta) { return delta != 0.f; }));
        }
    m_stats.cells_updated_last_step = updated_cell_count;
    m_stats.sources = m_sources.size();
    m_stats.pending_pulses = 0;
}

std::vector<SDetachmentChunkSnapshot> CDetachmentField::GetChunks(EWorldPlane plane,
                                                                  SDetachmentChunkBounds bounds) const
{
    std::vector<SDetachmentChunkSnapshot> result;
    const std::size_t plane_index = PlaneIndex(plane);
    if (plane_index >= m_chunks.size() || bounds.min_chunk_x > bounds.max_chunk_x ||
        bounds.min_chunk_y > bounds.max_chunk_y)
        return result;
    const auto& chunks = m_chunks[plane_index];
    for (std::int64_t x = bounds.min_chunk_x; x <= static_cast<std::int64_t>(bounds.max_chunk_x); ++x)
    {
        auto it = chunks.lower_bound({static_cast<int>(x), bounds.min_chunk_y});
        for (; it != chunks.end() && it->first.x == x && it->first.y <= bounds.max_chunk_y; ++it)
            result.push_back(Snapshot(plane, it->first, it->second));
    }
    return result;
}

SDetachmentFieldSnapshot CDetachmentField::CaptureSnapshot() const
{
    SDetachmentFieldSnapshot snapshot;
    snapshot.backgrounds = {m_background[0], m_background[0]};
    snapshot.accumulator_seconds = m_accumulator;
    snapshot.revision = m_revision;
    const std::size_t chunk_count = m_chunks[0].size();
    if (chunk_count > maximum_snapshot_chunks || m_sources.size() > maximum_sources ||
        m_pending_pulses.size() > maximum_pending_pulses || m_recent_pulse_order.size() > maximum_pulse_history ||
        !std::isfinite(m_accumulator) || m_accumulator < 0.0 || m_accumulator >= fixed_step_seconds || m_revision == 0)
    {
        snapshot.valid = false;
        return snapshot;
    }

    snapshot.chunks.reserve(chunk_count);
    for (std::size_t plane_index = 0; plane_index < m_chunks.size(); ++plane_index)
    {
        const EWorldPlane plane = static_cast<EWorldPlane>(plane_index);
        for (const auto& [coord, chunk] : m_chunks[plane_index])
        {
            if (coord.x < (std::numeric_limits<std::int16_t>::min)() ||
                coord.x > (std::numeric_limits<std::int16_t>::max)() ||
                coord.y < (std::numeric_limits<std::int16_t>::min)() ||
                coord.y > (std::numeric_limits<std::int16_t>::max)() || chunk.revision > m_revision)
            {
                snapshot.valid = false;
                snapshot.chunks.clear();
                return snapshot;
            }
            const SDetachmentChunkSnapshot encoded = Snapshot(plane, coord, chunk);
            SDetachmentFieldChunkState state;
            state.plane = plane;
            state.chunk_x = coord.x;
            state.chunk_y = coord.y;
            state.deviations = encoded.deviations;
            state.revision = chunk.revision;
            snapshot.chunks.push_back(std::move(state));
        }
    }

    std::vector<const std::pair<const SDetachmentSourceKey, SActiveSource>*> ordered_sources;
    ordered_sources.reserve(m_sources.size());
    for (const auto& source : m_sources) ordered_sources.push_back(&source);
    std::sort(ordered_sources.begin(), ordered_sources.end(), [](const auto* lhs, const auto* rhs) {
        const auto& a = lhs->first;
        const auto& b = rhs->first;
        return std::tie(a.id, a.owner.world_id, a.owner.world_instance_generation, a.owner.id, a.owner.generation) <
               std::tie(b.id, b.owner.world_id, b.owner.world_instance_generation, b.owner.id, b.owner.generation);
    });
    snapshot.sources.reserve(ordered_sources.size());
    for (const auto* source : ordered_sources)
        snapshot.sources.push_back({source->first, source->second.definition, source->second.remaining_seconds});

    snapshot.pending_pulses.reserve(m_pending_pulses.size());
    for (const SPulse& pulse : m_pending_pulses)
        snapshot.pending_pulses.push_back({pulse.key, pulse.plane, pulse.position, pulse.radius, pulse.impulse});
    snapshot.recent_pulse_keys.assign(m_recent_pulse_order.begin(), m_recent_pulse_order.end());
    return snapshot;
}

bool CDetachmentField::RestoreSnapshot(const SDetachmentFieldSnapshot& snapshot, std::string& error)
{
    const auto reject = [&](const char* reason) {
        error = reason;
        return false;
    };
    if (!snapshot.valid || (snapshot.version != 3 && snapshot.version != SDetachmentFieldSnapshot::current_version))
        return reject("unsupported or invalid detachment field snapshot");
    if (snapshot.revision == 0 || !std::isfinite(snapshot.accumulator_seconds) ||
        snapshot.accumulator_seconds < 0.0 || snapshot.accumulator_seconds >= fixed_step_seconds)
        return reject("invalid detachment field revision or accumulator");
    for (double background : snapshot.backgrounds)
        if (!std::isfinite(background) || background < 0.0 || background > 1.0)
            return reject("invalid detachment field background");
    if (snapshot.chunks.size() > maximum_snapshot_chunks || snapshot.sources.size() > maximum_sources ||
        snapshot.pending_pulses.size() > maximum_pending_pulses ||
        snapshot.recent_pulse_keys.size() > maximum_pulse_history)
        return reject("detachment field snapshot exceeds bounded capacity");

    std::array<TChunks, 1> restored_chunks;
    std::array<std::set<SCellCoord>, 2> seen_chunks;
    std::unordered_set<SDetachmentSourceKey, SDetachmentSourceKeyHash> seen_sources;
    std::unordered_set<SDetachmentSourceKey, SDetachmentSourceKeyHash> seen_pulses;
    std::unordered_set<SDetachmentSourceKey, SDetachmentSourceKeyHash> recent_pulses;
    std::unordered_map<SDetachmentSourceKey, SActiveSource, SDetachmentSourceKeyHash> restored_sources;
    std::vector<SPulse> restored_pending_pulses;
    std::deque<SDetachmentSourceKey> restored_recent_order;

    try
    {
        for (const SDetachmentFieldChunkState& state : snapshot.chunks)
        {
            const std::size_t legacy_plane = static_cast<std::size_t>(state.plane);
            const std::size_t plane_index = PlaneIndex(state.plane);
            if (plane_index >= restored_chunks.size() ||
                state.chunk_x < (std::numeric_limits<std::int16_t>::min)() ||
                state.chunk_x > (std::numeric_limits<std::int16_t>::max)() ||
                state.chunk_y < (std::numeric_limits<std::int16_t>::min)() ||
                state.chunk_y > (std::numeric_limits<std::int16_t>::max)() || state.revision == 0 ||
                state.revision > snapshot.revision)
                return reject("invalid detachment field chunk coordinate or revision");
            const SCellCoord coord{state.chunk_x, state.chunk_y};
            if (!seen_chunks[legacy_plane].insert(coord).second ||
                (snapshot.version >= 4 && legacy_plane != 0))
                return reject("duplicate detachment field chunk");

            SChunk chunk;
            for (std::size_t cell = 0; cell < state.deviations.size(); ++cell)
            {
                const std::int16_t deviation = state.deviations[cell];
                if (deviation == (std::numeric_limits<std::int16_t>::min)())
                    return reject("invalid detachment field relative concentration");
                chunk.current[cell] = static_cast<float>(std::clamp(static_cast<double>(deviation) / 32767.0,
                    -snapshot.backgrounds[0], 1.0 - snapshot.backgrounds[0]));
            }
            chunk.revision = state.revision;
            auto [existing, inserted] = restored_chunks[plane_index].try_emplace(coord, chunk);
            if (!inserted)
            {
                // Merge old layers without adding their ambient backgrounds.
                // At an overlap, retain the anomaly with the greater magnitude.
                for (std::size_t cell = 0; cell < chunk.current.size(); ++cell)
                    if (std::abs(chunk.current[cell]) > std::abs(existing->second.current[cell]))
                        existing->second.current[cell] = chunk.current[cell];
                existing->second.revision = std::max(existing->second.revision, chunk.revision);
            }
        }

        for (const SDetachmentSourceKey& key : snapshot.recent_pulse_keys)
        {
            if (!ValidSourceKey(key) || !recent_pulses.insert(key).second)
                return reject("invalid or duplicate detachment pulse history key");
            restored_recent_order.push_back(key);
        }

        for (const SDetachmentFieldSourceState& state : snapshot.sources)
        {
            const SDetachmentFieldSource& source = state.source;
            if (!ValidSourceKey(state.key) || !seen_sources.insert(state.key).second ||
                PlaneIndex(source.plane) >= m_background.size() || !ValidPosition(source.position) ||
                !std::isfinite(source.radius) || source.radius < 0.f || source.radius > kSourceRadiusLimit ||
                !ValidKernelBounds(source.position, source.radius, m_cell_size) ||
                !std::isfinite(source.source_rate) || source.source_rate < 0.f ||
                source.source_rate > kSourceRateLimit || !std::isfinite(source.sink_rate) ||
                source.sink_rate < 0.f || source.sink_rate > kSourceRateLimit ||
                (source.source_rate == 0.f && source.sink_rate == 0.f) ||
                !std::isfinite(source.duration_seconds) || source.duration_seconds < 0.f ||
                source.duration_seconds > kSourceDurationLimit ||
                !std::isfinite(state.remaining_seconds) || state.remaining_seconds < 0.0 ||
                (source.duration_seconds == 0.f ? state.remaining_seconds != 0.0
                                                 : state.remaining_seconds <= 0.0 ||
                                                       state.remaining_seconds > source.duration_seconds))
                return reject("invalid or duplicate detachment field source");
            auto normalized = source;
            normalized.plane = EWorldPlane::Material;
            restored_sources.emplace(state.key, SActiveSource{normalized, state.remaining_seconds});
        }

        for (const SDetachmentFieldPulseState& pulse : snapshot.pending_pulses)
        {
            if (!ValidSourceKey(pulse.key) || !seen_pulses.insert(pulse.key).second ||
                !recent_pulses.contains(pulse.key) || PlaneIndex(pulse.plane) >= m_background.size() ||
                !ValidPosition(pulse.position) || !std::isfinite(pulse.radius) || pulse.radius < 0.f ||
                pulse.radius > kSourceRadiusLimit || !std::isfinite(pulse.impulse) || pulse.impulse == 0.f ||
                pulse.impulse < -1.f || pulse.impulse > 1.f ||
                !ValidKernelBounds(pulse.position, pulse.radius, m_cell_size))
                return reject("invalid or duplicate pending detachment pulse");
            restored_pending_pulses.push_back({pulse.key, EWorldPlane::Material, pulse.position, pulse.radius, pulse.impulse});
        }
    }
    catch (const std::bad_alloc&)
    {
        return reject("out of memory restoring detachment field snapshot");
    }

    m_chunks.swap(restored_chunks);
    m_background[0] = snapshot.backgrounds[0];
    m_sources.swap(restored_sources);
    m_pending_pulses.swap(restored_pending_pulses);
    m_recent_pulse_keys.swap(recent_pulses);
    m_recent_pulse_order.swap(restored_recent_order);
    m_accumulator = snapshot.accumulator_seconds;
    m_revision = snapshot.revision;
    m_stats = {};
    m_stats.revision = m_revision;
    m_stats.active_chunks = m_chunks[0].size();
    for (const auto& plane_chunks : m_chunks)
        for (const auto& [coord, chunk] : plane_chunks)
        {
            (void)coord;
            m_stats.active_cells += static_cast<std::size_t>(std::count_if(
                chunk.current.begin(), chunk.current.end(), [](float delta) { return delta != 0.f; }));
        }
    m_stats.sources = m_sources.size();
    m_stats.pending_pulses = m_pending_pulses.size();
    error.clear();
    return true;
}
