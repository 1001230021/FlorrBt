#include "gameworld_internal.h"

using namespace gameworld_detail;

namespace gameworld_detail
{
florrbt::Vector2f ClosestPointOnSegment(florrbt::Vector2f point, florrbt::Vector2f a, florrbt::Vector2f b)
{
    florrbt::Vector2f ab = b - a;
    float len_sq = LengthSq(ab);
    if (len_sq <= game_config::entity_collision_epsilon) return a;
    float t = std::clamp(Dot(point - a, ab) / len_sq, 0.f, 1.f);
    return a + ab * t;
}

bool SegmentIntersectsSegment(florrbt::Vector2f a, florrbt::Vector2f b, florrbt::Vector2f c, florrbt::Vector2f d)
{
    florrbt::Vector2f r = b - a;
    florrbt::Vector2f s = d - c;
    float denom = Cross(r, s);
    float numer = Cross(c - a, r);
    if (std::abs(denom) <= game_config::entity_collision_epsilon)
    {
        if (std::abs(numer) > game_config::entity_collision_epsilon) return false;
        float rr = LengthSq(r);
        if (rr <= game_config::entity_collision_epsilon)
            return DistanceSq(a, c) <= game_config::entity_collision_epsilon;
        float t0 = Dot(c - a, r) / rr;
        float t1 = Dot(d - a, r) / rr;
        if (t0 > t1) std::swap(t0, t1);
        return t0 <= 1.f && t1 >= 0.f;
    }

    float t = Cross(c - a, s) / denom;
    float u = Cross(c - a, r) / denom;
    return t >= 0.f && t <= 1.f && u >= 0.f && u <= 1.f;
}

float SegmentDistanceSq(florrbt::Vector2f a, florrbt::Vector2f b, florrbt::Vector2f c, florrbt::Vector2f d)
{
    if (SegmentIntersectsSegment(a, b, c, d)) return 0.f;
    float best = DistanceSq(a, ClosestPointOnSegment(a, c, d));
    best = std::min(best, DistanceSq(b, ClosestPointOnSegment(b, c, d)));
    best = std::min(best, DistanceSq(c, ClosestPointOnSegment(c, a, b)));
    best = std::min(best, DistanceSq(d, ClosestPointOnSegment(d, a, b)));
    return best;
}

bool PointInWallPolygon(florrbt::Vector2f point, const FlorrBtMap::Wall& wall)
{
    if (!wall.closed || wall.vertices.size() < 3) return false;

    bool inside = false;
    size_t count = wall.vertices.size();
    for (size_t i = 0, j = count - 1; i < count; j = i++)
    {
        florrbt::Vector2f a = WallPoint(wall.vertices[i]);
        florrbt::Vector2f b = WallPoint(wall.vertices[j]);
        bool intersects =
            ((a.y > point.y) != (b.y > point.y)) &&
            (point.x <
             (b.x - a.x) * (point.y - a.y) / (b.y - a.y + game_config::gameworld_wall_point_test_epsilon) + a.x);
        if (intersects) inside = !inside;
    }
    return inside;
}

int WallSegmentCount(const FlorrBtMap::Wall& wall)
{
    if (wall.vertices.size() < 2) return 0;
    return wall.closed ? static_cast<int>(wall.vertices.size()) : static_cast<int>(wall.vertices.size() - 1);
}

bool ExpandedWallBoundsMayTouch(const FlorrBtMap::Wall& wall, florrbt::Vector2f min_pos, florrbt::Vector2f max_pos, float padding)
{
    return max_pos.x + padding >= wall.min_x && min_pos.x - padding <= wall.max_x &&
           max_pos.y + padding >= wall.min_y && min_pos.y - padding <= wall.max_y;
}

bool SweptCircleHitsWall(florrbt::Vector2f start, florrbt::Vector2f end, float radius, const FlorrBtMap::Wall& wall)
{
    florrbt::Vector2f min_pos{ std::min(start.x, end.x), std::min(start.y, end.y) };
    florrbt::Vector2f max_pos{ std::max(start.x, end.x), std::max(start.y, end.y) };
    if (!ExpandedWallBoundsMayTouch(wall, min_pos, max_pos, radius)) return false;

    float radius_sq = radius * radius;
    int segment_count = WallSegmentCount(wall);
    for (int i = 0; i < segment_count; ++i)
    {
        florrbt::Vector2f a = WallPoint(wall.vertices[i]);
        florrbt::Vector2f b = WallPoint(wall.vertices[(i + 1) % wall.vertices.size()]);
        if (SegmentDistanceSq(start, end, a, b) <= radius_sq) return true;
    }

    return PointInWallPolygon(start, wall) || PointInWallPolygon(end, wall);
}

int FindBlockingWallSegment(florrbt::Vector2f start, florrbt::Vector2f end, float radius, const FlorrBtMap::Wall& wall)
{
    float radius_sq = radius * radius;
    int segment_count = WallSegmentCount(wall);
    int best_segment = -1;
    float best_dist_sq = std::numeric_limits<float>::max();
    for (int i = 0; i < segment_count; ++i)
    {
        florrbt::Vector2f a = WallPoint(wall.vertices[i]);
        florrbt::Vector2f b = WallPoint(wall.vertices[(i + 1) % wall.vertices.size()]);
        float dist_sq = SegmentDistanceSq(start, end, a, b);
        if (dist_sq <= radius_sq && dist_sq < best_dist_sq)
        {
            best_dist_sq = dist_sq;
            best_segment = i;
        }
    }
    return best_segment;
}

int FindClosestWallSegment(florrbt::Vector2f point, const FlorrBtMap::Wall& wall)
{
    int segment_count = WallSegmentCount(wall);
    int best_segment = -1;
    float best_dist_sq = std::numeric_limits<float>::max();
    for (int i = 0; i < segment_count; ++i)
    {
        florrbt::Vector2f a = WallPoint(wall.vertices[i]);
        florrbt::Vector2f b = WallPoint(wall.vertices[(i + 1) % wall.vertices.size()]);
        float dist_sq = DistanceSq(point, ClosestPointOnSegment(point, a, b));
        if (dist_sq < best_dist_sq)
        {
            best_dist_sq = dist_sq;
            best_segment = i;
        }
    }
    return best_segment;
}

florrbt::Vector2f WallSegmentTangent(const FlorrBtMap::Wall& wall, int segment_index)
{
    if (segment_index < 0 || wall.vertices.empty()) return { 0.f, 0.f };
    florrbt::Vector2f a = WallPoint(wall.vertices[segment_index]);
    florrbt::Vector2f b = WallPoint(wall.vertices[(segment_index + 1) % wall.vertices.size()]);
    return NormalizeOrZero(b - a);
}

florrbt::Vector2f ProjectEntityVelocityAlongWall(CEntity& entity, const FlorrBtMap::Wall& wall, int segment_index)
{
    florrbt::Vector2f tangent = WallSegmentTangent(wall, segment_index);
    if (LengthSq(tangent) <= game_config::entity_collision_epsilon) return { 0.f, 0.f };

    florrbt::Vector2f velocity = GetEntityVelocity(entity);
    florrbt::Vector2f projected = tangent * Dot(velocity, tangent);
    SetEntityVelocity(entity, projected);
    return projected;
}

florrbt::Vector2f ChooseWallNormal(const FlorrBtMap::Wall& wall, int segment_index, florrbt::Vector2f point,
                              florrbt::Vector2f motion)
{
    florrbt::Vector2f a = WallPoint(wall.vertices[segment_index]);
    florrbt::Vector2f b = WallPoint(wall.vertices[(segment_index + 1) % wall.vertices.size()]);
    florrbt::Vector2f edge = b - a;
    florrbt::Vector2f n1 = NormalizeOrZero({ -edge.y, edge.x });
    if (LengthSq(n1) <= game_config::entity_collision_epsilon) return { 1.f, 0.f };
    florrbt::Vector2f n2 = -n1;

    if (wall.closed)
    {
        bool n1_outside = !PointInWallPolygon(point + n1 * game_config::gameworld_wall_normal_probe_distance, wall);
        bool n2_outside = !PointInWallPolygon(point + n2 * game_config::gameworld_wall_normal_probe_distance, wall);
        if (n1_outside != n2_outside) return n1_outside ? n1 : n2;
    }

    if (LengthSq(motion) > game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
    {
        float n1_dot = Dot(motion, n1);
        float n2_dot = Dot(motion, n2);
        if (std::abs(n1_dot - n2_dot) > game_config::entity_collision_epsilon) return n1_dot < n2_dot ? n1 : n2;
    }

    float side = Cross(edge, point - a);
    if (std::abs(side) <= game_config::entity_collision_epsilon) return n1;
    return side > 0.f ? n1 : n2;
}

bool HandleFiredMissileWallHit(CEntity& entity, const FlorrBtMap::Wall& wall, int segment_index, florrbt::Vector2f start,
                               florrbt::Vector2f end)
{
    if (auto* raw_missile = dynamic_cast<CMissile*>(&entity))
    {
        if (raw_missile->IsAttachedToOwner()) return true;
        raw_missile->MarkForDestroy();
        return true;
    }

    if (auto* missile = dynamic_cast<CMissilePetal*>(&entity); missile && missile->m_fired)
    {
        if (missile->GetPetalType() != EPetalType::Carrot)
        {
            missile->MarkForDestroy();
            return true;
        }

        if (segment_index < 0)
            segment_index = FindBlockingWallSegment(start, end, std::max(0.f, entity.WallCollisionRadius()), wall);
        if (segment_index < 0) segment_index = FindClosestWallSegment(start, wall);

        florrbt::Vector2f motion = end - start;
        if (LengthSq(motion) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
            motion = missile->m_vel;
        florrbt::Vector2f normal =
            segment_index >= 0 ? ChooseWallNormal(wall, segment_index, start, motion) : NormalizeOrZero(start - end);
        if (LengthSq(normal) <= game_config::entity_collision_epsilon) normal = NormalizeOrZero(-missile->m_vel);
        if (LengthSq(normal) <= game_config::entity_collision_epsilon) normal = { 1.f, 0.f };

        if (Dot(missile->m_vel, normal) > 0.f) normal = -normal;

        florrbt::Vector2f old_vel = missile->m_vel;
        float speed = Length(old_vel);
        float into_wall = Dot(old_vel, normal);
        missile->Pos() = start + normal * game_config::gameworld_wall_contact_skin;
        missile->m_vel = old_vel - normal * (2.f * into_wall);
        if (LengthSq(missile->m_vel) <= game_config::entity_collision_epsilon &&
            speed > game_config::entity_collision_epsilon)
            missile->m_vel = normal * speed;
        if (LengthSq(missile->m_vel) > game_config::entity_collision_epsilon)
        {
            missile->FacingAngle() = std::atan2(missile->m_vel.y, missile->m_vel.x);
            missile->HasFacing() = true;
        }
        return true;
    }

    if (auto* thrown = dynamic_cast<CThrownPetal*>(&entity); thrown && thrown->m_thrown)
    {
        thrown->StopThrow(thrown->m_destroy_when_stopped);
        return true;
    }

    return false;
}

bool HandleBumbleBeeWallHit(CEntity& entity, const FlorrBtMap::Wall& wall, int segment_index, florrbt::Vector2f start,
                            florrbt::Vector2f end)
{
    auto* mob = dynamic_cast<CMobBase*>(&entity);
    if (!mob || mob->GetMobType() != EMobType::BumbleBee) return false;

    const float wall_radius = std::max(0.f, entity.WallCollisionRadius());
    if (segment_index < 0) segment_index = FindBlockingWallSegment(start, end, wall_radius, wall);

    florrbt::Vector2f motion = end - start;
    if (LengthSq(motion) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        motion = mob->m_vel;
    florrbt::Vector2f normal =
        segment_index >= 0 ? ChooseWallNormal(wall, segment_index, start, motion) : NormalizeOrZero(start - end);
    if (LengthSq(normal) <= game_config::entity_collision_epsilon) normal = NormalizeOrZero(-mob->m_vel);
    if (LengthSq(normal) <= game_config::entity_collision_epsilon) normal = { 1.f, 0.f };

    if (Dot(mob->m_vel, normal) > 0.f) normal = -normal;

    florrbt::Vector2f old_vel = mob->m_vel;
    float speed = Length(old_vel);
    if (speed <= game_config::entity_collision_epsilon)
    {
        const SMobStats* stats = mob->GetFinalStats();
        speed = stats ? stats->max_velocity : game_config::default_max_velocity;
        old_vel = -normal * speed;
    }

    float into_wall = Dot(old_vel, normal);
    mob->Pos() = start + normal * (wall_radius * game_config::gameworld_wall_contact_radius_multiplier +
                                   game_config::gameworld_wall_contact_skin);
    mob->m_vel = old_vel - normal * (2.f * into_wall);
    if (LengthSq(mob->m_vel) <= game_config::entity_collision_epsilon) mob->m_vel = normal * speed;

    mob->FacingAngle() = std::atan2(mob->m_vel.y, mob->m_vel.x);
    mob->HasFacing() = true;
    return true;
}

bool PushEntityOutOfWall(CEntity& entity, const FlorrBtMap::Wall& wall)
{
    const float wall_radius = std::max(0.f, entity.WallCollisionRadius());
    if (!ExpandedWallBoundsMayTouch(wall, entity.Pos(), entity.Pos(), wall_radius)) return false;

    float best_dist_sq = std::numeric_limits<float>::max();
    florrbt::Vector2f best_point = entity.Pos();
    int best_segment = -1;
    int segment_count = WallSegmentCount(wall);
    for (int i = 0; i < segment_count; ++i)
    {
        florrbt::Vector2f a = WallPoint(wall.vertices[i]);
        florrbt::Vector2f b = WallPoint(wall.vertices[(i + 1) % wall.vertices.size()]);
        florrbt::Vector2f closest = ClosestPointOnSegment(entity.Pos(), a, b);
        float dist_sq = DistanceSq(entity.Pos(), closest);
        if (dist_sq < best_dist_sq)
        {
            best_dist_sq = dist_sq;
            best_point = closest;
            best_segment = i;
        }
    }
    if (best_segment < 0) return false;

    bool inside = PointInWallPolygon(entity.Pos(), wall);
    float dist = std::sqrt(std::max(0.f, best_dist_sq));
    if (!inside && dist >= wall_radius) return false;

    florrbt::Vector2f motion = entity.Pos() - entity.PrevPos();
    if (LengthSq(motion) <= game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
        motion = GetEntityVelocity(entity);
    florrbt::Vector2f normal =
        inside ? ChooseWallNormal(wall, best_segment, best_point, motion) : NormalizeOrZero(entity.Pos() - best_point);
    if (LengthSq(normal) <= game_config::entity_collision_epsilon)
        normal = ChooseWallNormal(wall, best_segment, entity.Pos(), motion);

    float penetration = inside ? wall_radius + dist : wall_radius - dist;
    entity.Pos() += normal * (penetration + game_config::gameworld_wall_contact_skin);

    florrbt::Vector2f velocity = GetEntityVelocity(entity);
    if (!IsFiredCarrotPetal(&entity) &&
        LengthSq(velocity) > game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
    {
        float into_wall = Dot(velocity, normal);
        if (into_wall < 0.f)
        {
            velocity -= normal * into_wall;
            SetEntityVelocity(entity, velocity);
        }
    }
    if (auto* mob = dynamic_cast<CMobBase*>(&entity))
    {
        if (LengthSq(mob->m_vel) <= game_config::entity_collision_epsilon && penetration > 0.f)
            mob->m_vel = normal * game_config::gameworld_wall_stuck_velocity;
    }
    return true;
}

} // namespace gameworld_detail

FlorrBtMap::Wall* CGameWorld::GetWall(int id) const
{
    if (!m_map || id < 0 || id >= static_cast<int>(m_map->walls.size())) return nullptr;
    return const_cast<FlorrBtMap::Wall*>(&m_map->walls[id]);
}

void CGameWorld::BuildWallGrid()
{
    m_wall_grid.Clear();
    if (!m_map) return;

    for (FlorrBtMap::Wall& wall : m_map->walls)
    {
        m_wall_grid.Insert(&wall, std::max(1.f, wall.query_radius));
    }
}

int CGameWorld::RemoveWallsInRect(florrbt::Vector2f min_pos, florrbt::Vector2f max_pos)
{
    if (!m_map || !std::isfinite(min_pos.x) || !std::isfinite(min_pos.y) ||
        !std::isfinite(max_pos.x) || !std::isfinite(max_pos.y)) return 0;
    const float min_x = std::min(min_pos.x, max_pos.x);
    const float min_y = std::min(min_pos.y, max_pos.y);
    const float max_x = std::max(min_pos.x, max_pos.x);
    const float max_y = std::max(min_pos.y, max_pos.y);

    size_t removed = 0;
    auto& walls = m_map->walls;
    const bool any = std::any_of(walls.begin(), walls.end(), [&](const auto& wall) {
        return wall.max_x >= min_x && wall.min_x <= max_x && wall.max_y >= min_y && wall.min_y <= max_y;
    });
    if (!any) return 0;
    m_terrain.RecordGeometryRemoval({min_x, min_y}, {max_x, max_y});
    for (size_t i = 0; i < walls.size();)
    {
        const FlorrBtMap::Wall& wall = walls[i];
        const bool intersects = wall.max_x >= min_x && wall.min_x <= max_x && wall.max_y >= min_y &&
                                wall.min_y <= max_y;
        if (!intersects)
        {
            ++i;
            continue;
        }
        walls[i] = walls.back();
        walls.pop_back();
        ++removed;
    }

    if (removed > 0)
    {
        for (size_t i = 0; i < walls.size(); ++i)
            walls[i].id = static_cast<int>(i);
        BuildWallGrid();
    }
    return static_cast<int>(removed);
}

bool CGameWorld::SweptCircleBlockedByWall(florrbt::Vector2f start, florrbt::Vector2f end, float radius, EWallQuery mask) const
{
    if (!m_map || m_map->walls.empty()) return false;

    radius = std::max(0.f, radius);
    florrbt::Vector2f center = (start + end) * 0.5f;
    float travel = Distance(start, end);
    float query_radius =
        travel * 0.5f + radius + std::max(0.f, game_config::gameworld_wall_swept_query_padding);
    bool blocked = false;
    m_wall_grid.ForEachInRangeBroadphase(center, query_radius, [&](FlorrBtMap::Wall* wall) {
        if (blocked || !wall || !IncludesWall(mask, wall->category)) return;
        if (SweptCircleHitsWall(start, end, radius, *wall)) blocked = true;
    });
    return blocked;
}

bool CGameWorld::SegmentBlockedByWall(florrbt::Vector2f start, florrbt::Vector2f end) const
{
    return SweptCircleBlockedByWall(start, end, 0.f);
}

bool CGameWorld::CircleBlockedByWall(florrbt::Vector2f center, float radius, EWallQuery mask) const
{
    return SweptCircleBlockedByWall(center, center, radius, mask);
}

std::optional<florrbt::Vector2f> CGameWorld::NearestUnblockedPosition(florrbt::Vector2f from, float radius) const
{
    if (!CircleBlockedByWall(from, radius)) return from;
    if (!m_map) return std::nullopt;
    std::optional<florrbt::Vector2f> best;
    float best_distance = std::numeric_limits<float>::max();
    const float padding = std::max(0.f, radius) + 1.f;
    // 仅控制权丢失时扫描安全位置；候选在边缘外侧，并按整个区域联合验证。
    for (const auto& wall : m_map->walls)
        for (int i = 0; i < WallSegmentCount(wall); ++i)
        {
            const auto a = WallPoint(wall.vertices[i]);
            const auto b = WallPoint(wall.vertices[(i + 1) % wall.vertices.size()]);
            const auto edge = b - a;
            const float length_sq = LengthSq(edge);
            if (length_sq <= 0.f) continue;
            const auto delta = from - a;
            const float t = std::clamp((delta.x * edge.x + delta.y * edge.y) / length_sq, 0.f, 1.f);
            const auto point = a + edge * t;
            const auto normal = florrbt::Vector2f{-edge.y, edge.x} / std::sqrt(length_sq);
            for (float sign : {-1.f, 1.f})
            {
                const auto candidate = point + normal * (padding * sign);
                const float distance = DistanceSq(from, candidate);
                if (distance >= best_distance || candidate.x < radius || candidate.y < radius ||
                    candidate.x > m_map->width * m_map->tile_width - radius ||
                    candidate.y > m_map->height * m_map->tile_height - radius ||
                    CircleBlockedByWall(candidate, radius)) continue;
                best = candidate; best_distance = distance;
            }
        }
    return best;
}

void CGameWorld::ConstrainControlledMotion(CMobBase& mob, florrbt::Vector2f start)
{
    const auto previous = mob.PrevPos();
    mob.PrevPos() = start;
    CEntity* entity = &mob;
    ResolveWallCollisions(std::span<CEntity* const>(&entity, 1));
    mob.PrevPos() = previous;
}

void CGameWorld::ResolveWallCollisions(std::span<CEntity* const> entities, bool sweep_motion)
{
    if (!m_map || m_map->walls.empty()) return;

    const int max_wall_push_passes = std::max(1, game_config::entity_wall_push_passes);
    const float wall_query_slop = std::max(0.f, game_config::entity_wall_query_slop);

    auto find_swept_wall_hit = [this, wall_query_slop](florrbt::Vector2f start, florrbt::Vector2f end, float radius, EWallQuery mask,
                                                       const FlorrBtMap::Wall*& out_wall, int& out_segment) {
        out_wall = nullptr;
        out_segment = -1;

        florrbt::Vector2f center = (start + end) * 0.5f;
        float travel = Distance(start, end);
        float query_radius = travel * 0.5f + std::max(0.f, radius) + wall_query_slop;
        florrbt::Vector2f min_pos{ std::min(start.x, end.x), std::min(start.y, end.y) };
        florrbt::Vector2f max_pos{ std::max(start.x, end.x), std::max(start.y, end.y) };

        bool swept_hit = false;
        m_wall_grid.ForEachInRangeBroadphase(center, query_radius, m_wall_query_visited, [&](FlorrBtMap::Wall* wall) {
            if (swept_hit || !wall || !IncludesWall(mask, wall->category)) return;
            if (!ExpandedWallBoundsMayTouch(*wall, min_pos, max_pos, radius + wall_query_slop)) return;
            if (!SweptCircleHitsWall(start, end, radius, *wall)) return;

            swept_hit = true;
            out_wall = wall;
            out_segment = FindBlockingWallSegment(start, end, radius, *wall);
        });
        return swept_hit;
    };

    auto push_out_of_current_walls = [this, max_wall_push_passes, wall_query_slop](CEntity& entity) {
        bool destroyed_by_wall = false;
        const float wall_radius = std::max(0.f, entity.WallCollisionRadius());
        for (int pass = 0; pass < max_wall_push_passes; ++pass)
        {
            bool pushed_any = false;
            florrbt::Vector2f center = entity.Pos();
            float query_radius = std::max(1.f, wall_radius + wall_query_slop);

            m_wall_grid.ForEachInRangeBroadphase(
                center, query_radius, m_wall_query_visited, [&](FlorrBtMap::Wall* wall) {
                    if (destroyed_by_wall || !wall || !IncludesWall(entity.WallCollisionMask(), wall->category)) return;
                    if (!ExpandedWallBoundsMayTouch(*wall, entity.Pos(), entity.Pos(),
                                                    wall_radius + wall_query_slop))
                        return;

                    bool pushed = PushEntityOutOfWall(entity, *wall);
                    if (!pushed) return;

                    pushed_any = true;
                    int contact_segment = FindBlockingWallSegment(entity.Pos(), entity.Pos(), wall_radius, *wall);
                    if (HandleFiredMissileWallHit(entity, *wall, contact_segment, entity.Pos(), entity.Pos()) &&
                        entity.IsMarkedForDes())
                    {
                        destroyed_by_wall = true;
                        return;
                    }
                    HandleBumbleBeeWallHit(entity, *wall, contact_segment, entity.Pos(), entity.Pos());
                });

            if (destroyed_by_wall || !pushed_any) break;
        }
        return destroyed_by_wall;
    };

    for (CEntity* entity : entities)
    {
        if (!entity || entity->GameWorld() != this || !entity->CanCollide() || !CanSimulateThisTick(*entity)) continue;
        if (entity->Plane() != EWorldPlane::Material || !entity->CollidesWithWalls()) continue;
        if (auto* raw_missile = dynamic_cast<CMissile*>(entity); raw_missile && raw_missile->IsAttachedToOwner())
            continue;

        florrbt::Vector2f start = entity->PrevPos();
        florrbt::Vector2f end = entity->Pos();
        const float wall_radius = std::max(0.f, entity->WallCollisionRadius());
        float travel = Distance(start, end);

        bool swept_hit = false;
        const FlorrBtMap::Wall* blocking_wall = nullptr;
        int blocking_segment = -1;
        if (sweep_motion && travel > game_config::entity_collision_epsilon)
            swept_hit = find_swept_wall_hit(start, end, wall_radius, entity->WallCollisionMask(), blocking_wall, blocking_segment);

        if (swept_hit)
        {
            if (blocking_wall && HandleBumbleBeeWallHit(*entity, *blocking_wall, blocking_segment, start, end))
            {
                continue;
            } else if (blocking_wall &&
                       HandleFiredMissileWallHit(*entity, *blocking_wall, blocking_segment, start, end))
            {
                if (entity->IsMarkedForDes() || !entity->CanCollide()) continue;
            } else
            {
                florrbt::Vector2f motion = end - start;
                florrbt::Vector2f wall_normal = { 0.f, 0.f };
                if (blocking_wall && blocking_segment >= 0)
                    wall_normal = ChooseWallNormal(*blocking_wall, blocking_segment, start, motion);
                if (LengthSq(wall_normal) <=
                    game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
                    wall_normal = NormalizeOrZero(start - end);
                if (LengthSq(wall_normal) <=
                    game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
                    wall_normal = NormalizeOrZero(-GetEntityVelocity(*entity));
                if (LengthSq(wall_normal) <=
                    game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
                    wall_normal = { 1.f, 0.f };

                florrbt::Vector2f slide_start =
                    start + wall_normal * (wall_radius + game_config::gameworld_wall_contact_skin);
                entity->Pos() = slide_start;
                if (blocking_wall)
                {
                    florrbt::Vector2f slide_vel = ProjectEntityVelocityAlongWall(*entity, *blocking_wall, blocking_segment);
                    if (LengthSq(slide_vel) >
                        game_config::entity_collision_epsilon * game_config::entity_collision_epsilon)
                    {
                        florrbt::Vector2f slide_end = slide_start + slide_vel * game_config::server_fixed_dt;
                        const FlorrBtMap::Wall* slide_wall = nullptr;
                        int slide_segment = -1;
                        // 滑动起点已贴墙，后续检查圆心路径即可；再次使用完整半径会误挡切向运动。
                        if (!find_swept_wall_hit(slide_start, slide_end, 0.f, entity->WallCollisionMask(), slide_wall, slide_segment))
                        {
                            entity->Pos() = slide_end;
                        } else
                        {
                            SetEntityVelocity(*entity, { 0.f, 0.f });
                        }
                    } else
                    {
                        SetEntityVelocity(*entity, { 0.f, 0.f });
                    }
                }
            }
        }

        if (!entity->CanCollide()) continue;
        push_out_of_current_walls(*entity);
    }
}
