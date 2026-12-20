#pragma once
#include "../Shared/terrain_rules.h"
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

struct FlorrBtMap
{
    int width;
    int height;
    int tile_width = 512;
    int tile_height = 512;
    std::string source_path;
    std::string spawn_rules_path;

    FlorrBtMap(int w, int h, int tw = 512, int th = 512) : width(w), height(h), tile_width(tw), tile_height(th) {}

    struct Point
    {
        float x, y;
    };

    struct PreciseSpawn
    {
        float x = 0.f;
        float y = 0.f;
        std::string type;
        std::string rarity;
    };
    std::vector<PreciseSpawn> precise_spawns;

    struct Layer
    {
        int width;
        int height;
        std::vector<int> tiles;
        std::string name;
        EMapLayerRole role = EMapLayerRole::Terrain;

        int* operator[](int row) { return tiles.data() + row * width; }

        const int* operator[](int row) const { return tiles.data() + row * width; }
    };
    std::vector<Layer> tile_layers;
    // 与碰撞定义同时解析，玩法无需再次读取地图或图块集文件。
    std::map<std::uint32_t, std::string> tile_images;

    struct Checkpoint
    {
        uint32_t id = 0;
        float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
        float rotation = 0.f;
        int level = 0;
        std::string name;
        bool is_save = false;
        bool is_respawn_area = false;
    };
    std::vector<Checkpoint> checkpoints;

    struct Warp
    {
        float x, y;
        float radius = 0.f;
        std::string name;
        std::string point;
        std::string goal;
    };
    std::vector<Warp> warps;

    struct Zone
    {
        float density;
        float difficulty;
        std::vector<Point> vertices;
        std::string mobs;
        std::string spawn_profile;
    };
    std::vector<Zone> zones;

    struct Wall
    {
        int id = -1;
        EWallQuery category = EWallQuery::Solid;
        std::vector<Point> vertices;
        bool closed = true;
        Point center = { 0.f, 0.f };
        float query_radius = 0.f;
        float min_x = 0.f;
        float min_y = 0.f;
        float max_x = 0.f;
        float max_y = 0.f;
    };
    std::vector<Wall> walls;

    enum class Surface { Land, Sand, Shallow, Water, Deep, Bridge };
    struct Sample
    {
        Surface type = Surface::Land;
        float speed = 1.f, acceleration = 1.f, depth = 0.f;
        Point current{};
    };
    struct Patch
    {
        Sample sample;
        std::vector<Point> outline; // Empty means the whole cell.
        bool Contains(float x, float y) const
        {
            if (outline.empty()) return true;
            bool inside = false;
            Point a = outline.back();
            for (Point b : outline)
            {
                if ((a.y > y) != (b.y > y) && x < a.x + (y-a.y)*(b.x-a.x)/(b.y-a.y))
                    inside = !inside;
                a = b;
            }
            return inside;
        }
    };
    std::unordered_map<size_t, std::vector<Patch>> surfaces;
    Sample SurfaceAt(float x, float y) const
    {
        if (surfaces.empty() || !(x >= 0 && y >= 0 && x < float(width)*tile_width && y < float(height)*tile_height))
            return {};
        const auto it = surfaces.find(size_t(y / tile_height) * width + size_t(x / tile_width));
        Sample result;
        if (it != surfaces.end())
            for (const auto& patch : it->second)
                if (patch.sample.type >= result.type && patch.Contains(x, y)) result = patch.sample;
        return result;
    }
};
