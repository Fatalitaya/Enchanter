#include "Stamp.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDEngineeringTest,"StrataDestruction.Core.Engineering",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSDEngineeringTest::RunTest(const FString&)
{
    using namespace SD;
    FTileStore A;
    A.Tiles.Add({0,0});
    A.Tiles.Add({1,0});
    auto B=A;
    FStamp S;
    S.Tool=EBrush::Trench;
    S.CenterCm=FIntPoint(800,800);
    S.PathCm={{1600,800},{2400,800}};
    const auto Scale=ApplyStamp(A,S);
    S.PathCm={{2400,800}};
    TestEqual(TEXT("shared scale"),ApplyStamp(B,S),Scale);
    TestEqual(TEXT("single application at join"),A.Read({64,32}),int16(-900));
    for (auto& Pair:A.Tiles)
        TestTrue(TEXT("subdivision invariant"),FMemory::Memcmp(Pair.Value.Z,B.Tiles.FindChecked(Pair.Key).Z,sizeof(Pair.Value.Z))==0);
    S.Tool=EBrush::Fill;
    S.TargetMm=0;
    ApplyStamp(A,S);
    TestTrue(TEXT("fill towards grade"),A.Read({64,32})>-900);
    S.Tool=EBrush::Grade;
    S.TargetMm=-1000;
    S.Protection=EProtection::UpOnly;
    const int16 Old=A.Read({64,32});
    ApplyStamp(A,S);
    TestEqual(TEXT("protected grading"),A.Read({64,32}),Old);
    auto H=MakeShared<TArray<int32>,ESPMode::ThreadSafe>();
    H->Init(1000,129*129);
    A.Base=H;
    A.Stride=129;
    TestTrue(TEXT("base and delta"),FMath::IsNearlyEqual(A.Sample(1600,800).HeightCm,(1000+Old)*0.1));
    return true;
}
#endif