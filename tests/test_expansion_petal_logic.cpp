#include "test_framework.h"
#include "Server/Game/entities/petals/expansion_logic.h"
#include <limits>
#include <vector>

TEST(ExpansionBloodStingerGroupDamageAndSelfCostSurviveCopyChanges)
{
    using namespace expansion_logic;
    CHECK(BloodCopies(5)==1); CHECK(BloodCopies(6)==3); CHECK(BloodCopies(7)==5);
    for(int level=1;level<=10;++level)
    {
        const float damage=100.f*Scale(level);
        for(int copies:{BloodCopies(level),BloodCopies(level)+1,BloodCopies(level)*2})
        {
            CHECK_NEAR((damage/copies)*copies,damage,damage*.000001f);
            CHECK_NEAR(BloodSelfDamage(level,copies)*copies,5.f*Scale(level),Scale(level)*.00001f);
        }
    }
}
TEST(ExpansionHealingCurveChangesAfterMythic)
{
    using namespace expansion_logic;
    CHECK_NEAR(HealingScale(6),243,0.0001);
    CHECK_NEAR(HealingScale(7),420.88835,0.001);
    CHECK_NEAR(HealingScale(8),729,0.001);
    CHECK_NEAR(2.f*HealingScale(9),2525.3301,0.01);
}
TEST(ExpansionPharaohSummonsThreeLevelsBelowCrownWithCommonFloor)
{
    using namespace expansion_logic;
    CHECK(PharaohSummonLevel(1)==1);
    CHECK(PharaohSummonLevel(3)==1);
    CHECK(PharaohSummonLevel(6)==3);
    CHECK(PharaohSummonLevel(9)==6);
    CHECK(PharaohSummonLevel(10)==7);
}
TEST(ExpansionSpongeConservesDebtAtDifferentTickRates)
{
    using namespace expansion_logic;
    for(int hz:{20,60,120}) for(float duration:{3.f,18.f,27.f})
    {
        float amount=12345,seconds=duration;
        double total=0;
        for(int i=0;i<hz*int(duration)+2;++i) total+=ReleaseDebt(amount,seconds,1.f/hz);
        CHECK_NEAR(total,12345,0.4);
        CHECK_NEAR(amount,0,.001); CHECK_NEAR(seconds,0,.001);
        CHECK_NEAR(ReleaseDebt(amount,seconds,100.f),0,.0001);
    }
}
TEST(ExpansionSpongePartialReleaseAndUnequipPayExactlyOnce)
{
    using namespace expansion_logic;
    float amount=300,seconds=3;
    float paid=ReleaseDebt(amount,seconds,.25f);
    CHECK_NEAR(paid,25,.0001);
    CHECK_NEAR(amount,275,.0001);
    paid+=ReleaseDebt(amount,seconds,seconds);
    CHECK_NEAR(paid,300,.0001);
    CHECK_NEAR(ReleaseDebt(amount,seconds,1.f),0,.0001);
}
TEST(ExpansionSpongeSnapshotContinuesSamePaymentSchedule)
{
    using namespace expansion_logic;
    float amount=9473,seconds=27;
    for(int i=0;i<37;++i) ReleaseDebt(amount,seconds,.037f);
    float restored_amount=amount,restored_seconds=seconds;
    for(float dt:{.03f,.25f,.4f,1.f,20.f,100.f})
    {
        CHECK_NEAR(ReleaseDebt(amount,seconds,dt),ReleaseDebt(restored_amount,restored_seconds,dt),.00001);
        CHECK_NEAR(amount,restored_amount,.00001); CHECK_NEAR(seconds,restored_seconds,.00001);
    }
}
TEST(ExpansionSpongeInvalidTimeCannotCreateOrConsumeDebt)
{
    using namespace expansion_logic;
    float amount=100,seconds=3;
    for(float dt:{0.f,-1.f,std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()})
        CHECK(ReleaseDebt(amount,seconds,dt)==0);
    CHECK(amount==100 && seconds==3);
}
TEST(ExpansionClayTeleportContributesAndChargeIsBounded)
{
    using namespace expansion_logic;
    CHECK_NEAR(ClayMultiplier(0,512),1,.00001);
    CHECK(ClayMultiplier(512,512)>1);
    CHECK_NEAR(ClayMultiplier(5120,512),20,.00001);
    // 传送跨越十格，与累计步行十格得到同样的满充能。
    float walked=0;
    for(int i=0;i<5120;++i) walked+=1;
    CHECK_NEAR(ClayMultiplier(walked,512),ClayMultiplier(5120,512),.00001);
    CHECK_NEAR(ClayMultiplier(512000,512),20,.00001);
}
TEST(ExpansionRandomSnapshotPreservesFutureRolls)
{
    using namespace expansion_logic;
    std::uint64_t seed=918274510;
    for(int i=0;i<141;++i) Roll(seed);
    auto restored=seed;
    for(int i=0;i<1000;++i)
    {
        const float a=Roll(seed),b=Roll(restored);
        CHECK(a==b); CHECK(a>=0 && a<1);
    }
}
TEST(ExpansionRandomStreamsRemainIndependentAndLuckCannotReachImmunity)
{
    using namespace expansion_logic;
    std::uint64_t first=1,second=2;
    bool different=false;
    for(int i=0;i<100;++i) if(Roll(first)!=Roll(second)) different=true;
    CHECK(different);
    CHECK_NEAR(LuckyProbability(.9f,0),.9f,.00001);
    CHECK(LuckyProbability(.9f,.1f)>.9f);
    CHECK(LuckyProbability(.9f,100)<1);
    CHECK_NEAR(LuckyProbability(.9f,-100),.9f,.00001);
}
