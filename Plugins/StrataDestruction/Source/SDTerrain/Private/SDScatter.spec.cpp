#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "SDSurfaceScatter.h"
#include "SDRegionHost.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDScatterTest,"Strata.Terrain.Scatter",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)
bool FSDScatterTest::RunTest(const FString&)
{
    UWorld* World=nullptr;
    for (const auto& C:GEngine->GetWorldContexts())
        if (C.WorldType==EWorldType::Game && C.World() && C.World()->GetMapName().EndsWith(TEXT("SD_AuthoringGround")))
            World=C.World();
    if (!World) { AddError(TEXT("Run on SD_AuthoringGround -game"));return false; }
    int32 Layers=0;
    for (TActorIterator<ASDSurfaceScatter> It(World);It;++It)
    {
        ASDSurfaceScatter* A=*It;
        A->RefreshDetails();
        auto* H=A->Region.Get();
        if (!TestTrue(TEXT("terrain ready"),H && H->GetTerrainRevision()>=2)) continue;
        ++Layers;
        A->Rebuild(0);
        const int32 N=H->Side*SD::Cells;
        const int32 Center=N/2*N+N/2;
        TestEqual(TEXT("plant removal or pebble retention"),A->IsRemoved(Center),A->bRemoveOnImpact);
        if (!A->bRemoveOnImpact)
        {
            FTransform T;
            if (TestTrue(TEXT("retained instance"),A->Instances->GetInstanceTransform(A->FindInstance(Center),T,true)))
                TestTrue(TEXT("pebble follows committed ground"),FMath::Abs(T.GetLocation().Z-A->LiftCm-H->SampleGround(H->GetTerrainCenter()).HeightCm)<.1);
        }
        const auto Saved=A->Removed;
        const int32 Full=A->Index.Num();
        TestTrue(TEXT("near detail exists"),Full>0 && Full==A->Instances->GetInstanceCount());
        A->Rebuild(1);
        TestTrue(TEXT("far detail reduced"),A->Index.Num()>0 && A->Index.Num()<Full);
        A->Rebuild(2);
        TestEqual(TEXT("culled"),A->Instances->GetInstanceCount(),0);
        A->bLoaded=false;
        A->Rebuild(0);
        TestTrue(TEXT("journal reload and stable IDs"),A->Removed==Saved && A->Index.Num()==Full);
    }
    TestEqual(TEXT("vegetation and gravel"),Layers,2);
    return true;
}
#endif