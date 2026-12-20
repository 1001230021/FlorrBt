#include "Engine/map_geometry.h"
#include "Engine/number_parse.h"
#include "test_framework.h"

TEST(RotatedCheckpointUsesLocalBounds)
{
    FlorrBtMap::Checkpoint checkpoint;
    checkpoint.x = 10.f;
    checkpoint.y = 20.f;
    checkpoint.w = 8.f;
    checkpoint.h = 4.f;
    checkpoint.rotation = 90.f;
    const auto center = CheckpointCenterPoint(checkpoint);
    CHECK_NEAR(center.x, 8.f, 0.0001f);
    CHECK_NEAR(center.y, 24.f, 0.0001f);
    CHECK(CheckpointContainsPoint(checkpoint, center.x, center.y));
    CHECK(!CheckpointContainsPoint(checkpoint, 14.f, 22.f));
    checkpoint.w = 0.f;
    CHECK(!CheckpointContainsPoint(checkpoint, checkpoint.x, checkpoint.y));
}

TEST(WallBoundsEncloseEveryVertex)
{
    FlorrBtMap::Wall wall;
    FinalizeWallBounds(wall);
    CHECK(wall.query_radius == 0.f);
    wall.vertices = { { -5.f, -2.f }, { 1.f, 6.f }, { 0.f, 0.f } };
    FinalizeWallBounds(wall);
    CHECK(wall.min_x == -5.f && wall.max_x == 1.f);
    CHECK(wall.min_y == -2.f && wall.max_y == 6.f);
    CHECK(wall.center.x == -2.f && wall.center.y == 2.f);
    CHECK_NEAR(wall.query_radius, 5.f, 0.0001f);
}

TEST(MapNumbersRejectPartialAndNonFiniteValues)
{
    float weight = 0.f;
    CHECK(ParseFiniteFloatText("1.25", weight));
    CHECK(!ParseFiniteFloatText("nan", weight));
    CHECK(!ParseFiniteFloatText("inf", weight));
    CHECK(!ParseFiniteFloatText("2.5px", weight));
    CHECK(weight == 1.25f);
    int count = 0;
    CHECK(ParseStrictIntText("-4", count));
    CHECK(!ParseStrictIntText("", count));
    CHECK(!ParseStrictIntText("42.1", count));
    CHECK(!ParseStrictIntText("9999999999999999999999", count));
    CHECK(count == -4);
}
