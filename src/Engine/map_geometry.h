#pragma once
#include "map_types.h"
#include <algorithm>
#include <cmath>

inline FlorrBtMap::Point CheckpointLocalToWorldPoint(const FlorrBtMap::Checkpoint& checkpoint, float local_x,
                                                     float local_y)
{
    float x = checkpoint.x + local_x;
    float y = checkpoint.y + local_y;
    if (std::abs(checkpoint.rotation) <= 0.0001f) return { x, y };

    float angle = checkpoint.rotation * 3.14159265359f / 180.f;
    float s = std::sin(angle);
    float c = std::cos(angle);
    return { checkpoint.x + local_x * c - local_y * s, checkpoint.y + local_x * s + local_y * c };
}

inline FlorrBtMap::Point CheckpointWorldToLocalPoint(const FlorrBtMap::Checkpoint& checkpoint, float x, float y)
{
    float local_x = x - checkpoint.x;
    float local_y = y - checkpoint.y;
    if (std::abs(checkpoint.rotation) <= 0.0001f) return { local_x, local_y };

    float angle = -checkpoint.rotation * 3.14159265359f / 180.f;
    float s = std::sin(angle);
    float c = std::cos(angle);
    return { local_x * c - local_y * s, local_x * s + local_y * c };
}

inline FlorrBtMap::Point CheckpointCenterPoint(const FlorrBtMap::Checkpoint& checkpoint)
{
    return CheckpointLocalToWorldPoint(checkpoint, checkpoint.w * 0.5f, checkpoint.h * 0.5f);
}

inline bool CheckpointContainsPoint(const FlorrBtMap::Checkpoint& checkpoint, float x, float y)
{
    FlorrBtMap::Point local = CheckpointWorldToLocalPoint(checkpoint, x, y);
    return checkpoint.w > 0.f && checkpoint.h > 0.f && local.x >= 0.f && local.x <= checkpoint.w && local.y >= 0.f &&
           local.y <= checkpoint.h;
}

inline void FinalizeWallBounds(FlorrBtMap::Wall& wall)
{
    if (wall.vertices.empty()) return;

    wall.min_x = wall.max_x = wall.vertices.front().x;
    wall.min_y = wall.max_y = wall.vertices.front().y;
    for (const auto& point : wall.vertices)
    {
        wall.min_x = std::min(wall.min_x, point.x);
        wall.min_y = std::min(wall.min_y, point.y);
        wall.max_x = std::max(wall.max_x, point.x);
        wall.max_y = std::max(wall.max_y, point.y);
    }
    wall.center = { (wall.min_x + wall.max_x) * 0.5f, (wall.min_y + wall.max_y) * 0.5f };
    float max_dist_sq = 0.f;
    for (const auto& point : wall.vertices)
    {
        float dx = point.x - wall.center.x;
        float dy = point.y - wall.center.y;
        max_dist_sq = std::max(max_dist_sq, dx * dx + dy * dy);
    }
    wall.query_radius = std::sqrt(max_dist_sq);
}
