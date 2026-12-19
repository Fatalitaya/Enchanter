#include "SDAuthoringVolume.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "SDRegionHost.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDAuthoringTest, "Strata.Editor.Authoring",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDAuthoringTest::RunTest(const FString&)
{
    UWorld* Sandbox = UWorld::CreateWorld(EWorldType::EditorPreview,false);
    if (!TestNotNull(TEXT("Preview world"),Sandbox)) return false;
    auto* V=Sandbox->SpawnActor<ASDAuthoringVolume>();
    auto* Host=Sandbox->SpawnActor<ASDRegionHost>();
    if (!V || !Host)
    {
        Sandbox->DestroyWorld(false);
        AddError(TEXT("Failed to spawn authoring actors"));
        return false;
    }
    Host->Side=V->Side;
    TestTrue(TEXT("Missing assets rejected"),V->ValidateZone().StartsWith(TEXT("ERROR")));
    V->Grounds.Add(NewObject<USDGroundProfile>());
    V->Impact=NewObject<USDImpactProfile>();
    V->Output=NewObject<USDMapManifest>();
    V->Brushes.AddDefaulted();
    TestTrue(TEXT("Bake valid"),V->BakeZone().StartsWith(TEXT("OK")));
    TestTrue(TEXT("Host bound"),Host->MapManifest==V->Output);
    TestEqual(TEXT("Inclusive border"),V->Output->Samples.Num(),129*129);
    TestEqual(TEXT("Four hashes"),V->Output->TileHashes.Num(),4);
    if (!V->Output->Samples.IsEmpty())
        TestTrue(TEXT("Protected area"),V->Output->Samples[0].Protection==ESDProtection::NoDig);
    const int64 Baseline=V->Output->BaseHash;
    TestTrue(TEXT("No changes"),V->BakeZone().Contains(TEXT("变更块无")));
    TestEqual(TEXT("Repeatable"),V->Output->BaseHash,Baseline);
    V->Grounds.Add(NewObject<USDGroundProfile>());
    TestTrue(TEXT("Duplicate material rejected"),V->BakeZone().StartsWith(TEXT("ERROR")));
    TestEqual(TEXT("Preserve last valid bake"),V->Output->BaseHash,Baseline);
    V->Grounds.Pop();
    V->Brushes[0].Protection=ESDProtection::UpOnly;
    TestTrue(TEXT("Rebake"),V->BakeZone().StartsWith(TEXT("OK")));
    TestTrue(TEXT("Changed version"),V->Output->BaseHash!=Baseline);
    V->Impact->RadiusCm=3201;
    TestTrue(TEXT("Radius blocked"),V->ValidateZone().StartsWith(TEXT("ERROR")));
    V->Impact->RadiusCm=400;
    V->Sequences.Add(NewObject<USDSequenceAsset>());
    TestTrue(TEXT("Missing final proxy"),V->ValidateZone().StartsWith(TEXT("ERROR")));
    V->Sequences.Reset();
    V->Structures.Add(NewObject<USDStructureAsset>());
    TestTrue(TEXT("Empty structure"),V->ValidateZone().StartsWith(TEXT("ERROR")));
    Sandbox->DestroyWorld(false);
    return true;
}
#endif
