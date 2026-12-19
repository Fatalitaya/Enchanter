#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "SDDestructibleBuilding.h"
#include "SDDestructibleComponent.h"
#include "SDDestructibleTerrain.h"
#include "SDImpactComponent.h"
#include "Components/StaticMeshComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnchanterStrataBlueprintTest, "Enchanter.Strata.BlueprintActors",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FEnchanterStrataBlueprintTest::RunTest(const FString&)
{
    UWorld* World = nullptr;
    for (const auto& Context : GEngine->GetWorldContexts())
        if (Context.WorldType == EWorldType::Game && Context.World() &&
            Context.World()->GetMapName().EndsWith(TEXT("SD_BlueprintGround")))
            World = Context.World();
    if (!World)
    {
        AddError(TEXT("Run with /Game/Maps/SD_BlueprintGround -game"));
        return false;
    }

    TActorIterator<ASDDestructibleTerrain> Terrain(World);
    TActorIterator<ASDDestructibleBuilding> Building(World);
    if (!Terrain || !Building) return false;
    TestTrue(TEXT("Terrain blueprint"),Terrain->GetClass()->HasAnyClassFlags(CLASS_CompiledFromBlueprint));
    TestTrue(TEXT("Building blueprint"),Building->GetClass()->HasAnyClassFlags(CLASS_CompiledFromBlueprint));
    const FVector Center = Terrain->GetTerrainCenter();
    TestEqual(TEXT("Initial crater"),Terrain->SampleGround(Center).HeightCm,-90.);
    TestTrue(TEXT("Outside"),Terrain->CreateCrater(Center+FVector(5000,0,0)).Result == ESDResult::Outside);
    TestTrue(TEXT("Enqueued"),Terrain->CreateCrater(Center).Result == ESDResult::Queued);
    auto* Impact = NewObject<USDImpactComponent>(*Building);
    Impact->RegisterComponent();
    TestTrue(TEXT("Projectile"),Impact->ImpactAt(Center).Result == ESDResult::Queued);
    Impact->DestroyComponent();

    UGameplayStatics::ApplyDamage(*Building,40.f,nullptr,nullptr,nullptr);
    TestEqual(TEXT("Engine damage"),Building->Destruction->Health,60.f);
    TestFalse(TEXT("Still supported"),Building->bFallen);
    UGameplayStatics::ApplyDamage(*Building,60.f,nullptr,nullptr,nullptr);
    TestTrue(TEXT("Collapsed"),Building->bFallen);
    TestTrue(TEXT("Physics"),Building->GetStaticMeshComponent()->IsSimulatingPhysics());
    TestFalse(TEXT("No second collapse"),Building->Collapse());
    return true;
}
#endif