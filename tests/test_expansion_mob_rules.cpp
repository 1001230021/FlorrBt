#include "test_framework.h"
#include "Server/Game/controllers/expansion_rules.h"
#include <limits>

TEST(NazarGuardConsumesOneChargePerWindowAndReloadsOnlyAfterThird)
{
    int charges = 3; float guard = 0.f, reload = 0.f;
    for (int hit = 0; hit < 3; ++hit)
    {
        CHECK(expansion_rules::StartNazarGuard(ERarity::Super, charges, guard, reload));
        CHECK(charges == 2 - hit); CHECK_NEAR(guard, .5f, .00001f);
        for (int simultaneous = 0; simultaneous < 100; ++simultaneous)
            CHECK(!expansion_rules::StartNazarGuard(ERarity::Super, charges, guard, reload));
        CHECK(charges == 2 - hit);
        if (hit < 2) CHECK(reload == 0.f);
        expansion_rules::TickNazarDefense(.5f, charges, guard, reload);
    }
    CHECK(charges == 0); CHECK(reload > 0.f);
    CHECK(!expansion_rules::StartNazarGuard(ERarity::Super, charges, guard, reload));
    expansion_rules::TickNazarDefense(reload, charges, guard, reload);
    CHECK(charges == 3); CHECK(reload == 0.f);
    CHECK(expansion_rules::StartNazarGuard(ERarity::Super, charges, guard, reload));
}

TEST(NazarForbiddenRaritiesNeverConsumeChargesOrStartGuard)
{
    for (auto rarity : {ERarity::Common, ERarity::Ultra, ERarity::Expensive})
    {
        int charges = 3; float guard = 0.f, reload = 0.f;
        for (int hit = 0; hit < 20; ++hit) CHECK(!expansion_rules::StartNazarGuard(rarity, charges, guard, reload));
        CHECK(charges == 3); CHECK(guard == 0.f); CHECK(reload == 0.f);
    }
    CHECK(GetLevel(ERarity::Expensive) == 1);
    CHECK(SupportsMobSkillAtLeast(ERarity::Expensive, ERarity::Primordial));
}

TEST(NazarLargeTickAndInvalidTickPreserveFiniteTimers)
{
    int charges = 0; float guard = 3.f, reload = 2.f;
    expansion_rules::TickNazarDefense(std::numeric_limits<float>::infinity(), charges, guard, reload);
    expansion_rules::TickNazarDefense(-1.f, charges, guard, reload);
    CHECK(charges == 0); CHECK(guard == 3.f); CHECK(reload == 2.f);
    expansion_rules::TickNazarDefense(2.5f, charges, guard, reload);
    CHECK(charges == 3); CHECK_NEAR(guard, .5f, .00001f);
    CHECK(!expansion_rules::StartNazarGuard(ERarity::Primordial, charges, guard, reload));
    expansion_rules::TickNazarDefense(.5f, charges, guard, reload);
    CHECK(expansion_rules::StartNazarGuard(ERarity::Primordial, charges, guard, reload));
    CHECK(guard == 3.f);
}

TEST(RoachSpeedDecreasesWithHealthAndRetainsExpensiveBaseScale)
{
    CHECK_NEAR(expansion_rules::RoachSpeedFactor(100.f, 100.f), 1.f, .00001f);
    CHECK_NEAR(expansion_rules::RoachSpeedFactor(50.f, 100.f), .575f, .00001f);
    CHECK_NEAR(expansion_rules::RoachSpeedFactor(0.f, 100.f), .15f, .00001f);
    CHECK(expansion_rules::RoachSpeedFactor(200.f, 100.f) == 1.f);
    CHECK_NEAR(expansion_rules::RoachSpeedFactor(0.f, 0.f), .15f, .00001f);
}
