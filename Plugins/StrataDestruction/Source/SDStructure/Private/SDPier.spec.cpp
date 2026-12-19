#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "SDAssets.h"
#include "SDWall.h"

DEFINE_LATENT_AUTOMATION_COMMAND_THREE_PARAMETER(FSDCheckPierFracture, FAutomationTestBase*, Test,
    TWeakObjectPtr<UGeometryCollectionComponent>, Visual, double, Start);

bool FSDCheckPierFracture::Update()
{
    if (Visual.IsValid() && Visual->IsRootBroken())
    {
        Test->AddInfo(TEXT("Pier root fractured during simulation"));
        return true;
    }
    if (Visual.IsValid() && FPlatformTime::Seconds()-Start<2.0) return false;
    Test->AddError(TEXT("Geometry Collection root did not break before settling"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDPierTest,"Strata.Structure.Pier",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FSDPierTest::RunTest(const FString&)
{
    UWorld* World=nullptr;
    for (const auto& Context : GEngine->GetWorldContexts())
        if (Context.WorldType==EWorldType::Game && Context.World() &&
            Context.World()->GetMapName().EndsWith(TEXT("SD_AuthoringGround")))
            World=Context.World();
    if (!World)
    {
        AddError(TEXT("Load /Game/Maps/SD_AuthoringGround -game"));
        return false;
    }
    int32 Piers=0;
    for (TActorIterator<ASDWall> It(World); It; ++It)
    {
        if (It->PartId!=TEXT("LeftPier") && It->PartId!=TEXT("RightPier")) continue;
        ++Piers;
        if (!TestNotNull(TEXT("Frame definition"),It->StructureDefinition.Get())) return false;
        const auto* Part=It->StructureDefinition->Parts.FindByPredicate([&](const auto& P){ return P.PartId==It->PartId; });
        if (!TestNotNull(TEXT("Mapped part"),Part)) return false;
        auto* Rest=Cast<UGeometryCollection>(Part->Collection.LoadSynchronous());
        if (!TestNotNull(TEXT("Loaded pier collection"),Rest)) return false;
        TestEqual(TEXT("Root binding"),Part->ClusterIndex,Rest->GetRootIndex());
        TestEqual(TEXT("Three-level assembly"),Rest->NumElements(TEXT("Transform")),11);
        if (It->PartId!=TEXT("LeftPier")) continue;
        if (!TestTrue(TEXT("Trigger collapse"),It->Collapse())) return false;
        auto* Visual=It->FindComponentByClass<UGeometryCollectionComponent>();
        if (!TestNotNull(TEXT("Fracture visual"),Visual)) return false;
        TestTrue(TEXT("Correct rest collection"),Visual->GetRestCollection()==Rest);
        TestTrue(TEXT("Gameplay collision retained"),It->GetStaticMeshComponent()->IsCollisionEnabled());
        TestFalse(TEXT("Intact visual hidden"),It->GetStaticMeshComponent()->IsVisible());
        TestFalse(TEXT("No cosmetic scene queries"),Visual->IsQueryCollisionEnabled());
        ADD_LATENT_AUTOMATION_COMMAND(FSDCheckPierFracture(this,Visual,FPlatformTime::Seconds()));
    }
    TestEqual(TEXT("Both pier actors"),Piers,2);
    return true;
}
#endif
