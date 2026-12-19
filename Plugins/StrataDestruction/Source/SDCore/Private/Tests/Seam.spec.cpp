#include "Stamp.h"
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDSeamTest,"StrataDestruction.Core.G02",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSDSeamTest::RunTest(const FString&)
{
    using namespace SD;
    TestTrue(TEXT("negative floor"),FTileStore::Owner({-1,-65}) == FIntPoint(-1,-2));
    FTileStore Data;
    for (int32 Y=-1; Y<=0; ++Y)
        for (int32 X=-1; X<=0; ++X) Data.Tiles.Add({X,Y});
    Data.Tiles.FindChecked({0,0}).Z[0] = -100;
    TestEqual(TEXT("SW NE diagonal"),Data.Sample(-12.5,-12.5).HeightCm,-5.0);
    TestEqual(TEXT("shared vertex"),Data.Sample(0,0).HeightCm,-10.0);
    Data.Tiles.FindChecked({0,0}).Z[0] = 0;
    FStamp Stamp;
    Stamp.CenterCm = {-1,-1};
    Stamp.RuleAt = [](FIntPoint P)
    {
        FRule R;
        if (P.X > 0) R.Mode = EProtection::NoDig;
        if (P.X < 0) R.Mode = EProtection::UpOnly;
        R.Down = 200;
        return R;
    };
    ApplyStamp(Data,Stamp);
    TestTrue(TEXT("limited"),Data.Read({0,0}) >= -200 && Data.Read({0,0}) < 0);
    TestEqual(TEXT("protected"),int32(Data.Read({14,0})),0);
    TestTrue(TEXT("positive rim"),Data.Read({-14,0}) > 0);
    TestEqual(TEXT("no excavation"),int32(Data.Read({-1,-1})),0);
    return true;
}
#endif