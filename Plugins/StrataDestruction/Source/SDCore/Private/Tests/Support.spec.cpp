#include "SupportGraph.h"
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDSupportTest, "StrataDestruction.Core.S01",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSDSupportTest::RunTest(const FString&)
{
    TArray<SD::FSupportPart> Parts;
    Parts.SetNum(5);
    Parts[0].Anchored = Parts[1].Anchored = true;
    Parts[2].Inputs = {{0,600,1000},{1,600,1}};
    Parts[3].Inputs = {{2,600,1000},{4,600,1000}};
    Parts[4].Inputs = {{3,600,1000}};
    Parts[0].Anchored = false;
    TestTrue(TEXT("one anchor"), SD::ResolveSupports(Parts)[4]);
    Parts[2].Required = 700;
    TestFalse(TEXT("threshold removal disconnects cycle"), SD::ResolveSupports(Parts)[4]);
    Parts[2].Required = 500;
    Parts[2].Inputs[1].Strength = 0;
    TestFalse(TEXT("last seam"), SD::ResolveSupports(Parts)[2]);
    return true;
}
#endif