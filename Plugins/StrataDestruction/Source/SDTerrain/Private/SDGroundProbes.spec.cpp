#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "SDAssets.h"
#include "SDRegionHost.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/PrimitiveComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDGroundProbes, "Strata.Terrain.GroundProbes",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FSDGroundProbes::RunTest(const FString&)
{
    UWorld* World=nullptr;
    for (const auto& Context : GEngine->GetWorldContexts())
        if (Context.WorldType == EWorldType::Game && Context.World() &&
            (Context.World()->GetMapName().EndsWith(TEXT("SD_Landscape_SDWork")) ||
             Context.World()->GetMapName().EndsWith(TEXT("SD_AuthoringGround"))))
            World=Context.World();
    if (!World)
    {
        AddError(TEXT("Run with /Game/Maps/SD_Landscape_SDWork or SD_AuthoringGround -game"));
        return false;
    }
    const bool Hillside=World->GetMapName().EndsWith(TEXT("SD_Landscape_SDWork"));
    TActorIterator<ASDRegionHost> It(World);
    if (!It || !It->MapManifest)
    {
        AddError(TEXT("Missing terrain or baked manifest"));
        return false;
    }
    ASDRegionHost* Host=*It;
    TestEqual(TEXT("Zone"),Host->ZoneId,Hillside ? FName(TEXT("Hillside")) : FName(TEXT("Training")));
    const FVector Center=Host->GetTerrainCenter();
    const FVector Vertical(0,0,500);
    FCollisionQueryParams Params(SCENE_QUERY_STAT(StrataGroundProbes),true);
    Params.bReturnPhysicalMaterial=true;
    Params.bReturnFaceIndex=true;
    FCollisionQueryParams WithoutHost=Params;
    WithoutHost.AddIgnoredActor(Host);
    int32 Rays=0,Capsules=0;
    auto Probe=[&](int32 X,int32 Y,bool bInside)
    {
        const FVector P=Center+FVector(X,Y,0);
        const FString Label=FString::Printf(TEXT("(%d,%d)"),X,Y);
        const FSDGroundHit Expected=Host->SampleGround(P);
        FHitResult Hit;
        if (!TestTrue(Label+TEXT(" ray"),World->LineTraceSingleByChannel(Hit,P+Vertical,P-Vertical,ECC_Visibility,Params))) return;
        ++Rays;
        if (bInside)
        {
            TestTrue(Label+TEXT(" committed"),Expected.State==ESDGroundState::Ready);
            TestTrue(Label+TEXT(" hit terrain"),Hit.GetActor()==Host);
            TestTrue(Label+TEXT(" height within 1 cm"),FMath::Abs(Hit.ImpactPoint.Z-Expected.HeightCm)<=1.0);
            TestTrue(Label+TEXT(" physical material"),Hit.PhysMaterial.IsValid());
            const auto* Material=Host->MapManifest->Grounds.FindByPredicate(
                [&](const USDGroundProfile* G){ return G && G->MaterialId==Expected.MaterialId; });
            if (TestTrue(Label+TEXT(" material ID in manifest"),Material!=nullptr) && !(*Material)->PhysicalMaterial.IsNull())
            {
                const auto* Physical=(*Material)->PhysicalMaterial.LoadSynchronous();
                TestTrue(Label+TEXT(" physical material mapping"),Physical && Physical==Hit.PhysMaterial.Get());
            }
            FHitResult Old;
            TestFalse(Label+TEXT(" original ground removed"),
                World->LineTraceSingleByChannel(Old,P+Vertical,P-Vertical,ECC_Visibility,WithoutHost));
        }
        else
        {
            TestTrue(Label+TEXT(" outside"),Expected.State==ESDGroundState::Outside);
            TestTrue(Label+TEXT(" original landscape remains"),Hit.GetActor()!=Host && Hit.Component.IsValid() &&
                Hit.Component->GetClass()->GetName().Contains(TEXT("LandscapeHeightfieldCollision")));
        }
        if (FMath::Max(FMath::Abs(X),FMath::Abs(Y))==1575 || FMath::Max(FMath::Abs(X),FMath::Abs(Y))==1625)
            return; // Capsule radius spans both contact owners at the seam.
        FHitResult Sweep;
        FCollisionQueryParams MovementParams(SCENE_QUERY_STAT(StrataCapsule),false);
        if (TestTrue(Label+TEXT(" walking capsule"),World->SweepSingleByChannel(Sweep,P+Vertical,P-Vertical,
            FQuat::Identity,ECC_Pawn,FCollisionShape::MakeCapsule(34,88),MovementParams)))
        {
            ++Capsules;
            TestTrue(Label+TEXT(" capsule owner"),Sweep.GetActor()==Hit.GetActor());
            TestTrue(Label+TEXT(" capsule settles"),!Sweep.bStartPenetrating && Sweep.ImpactNormal.Z>0.7);
            if (Hillside || X*X+Y*Y>500*500)
                TestTrue(Label+TEXT(" capsule foot within 1 cm"),FMath::Abs(Sweep.Location.Z-88-Hit.ImpactPoint.Z)<=1.0);
        }
    };
    for (int32 Sign : {-1,1})
    {
        for (int32 I : {1575,1625,2200})
        {
            if (!Hillside && I>1600) continue;
            Probe(Sign*I,125,I<1600);
            Probe(125,Sign*I,I<1600);
        }
        Probe(Sign*725,675,true);
        Probe(Sign*725,-675,true);
    }
    Probe(25,25,true);
    if (!Hillside) TestTrue(TEXT("Training crater"),Host->SampleGround(Center).HeightCm<-80);
    AddInfo(FString::Printf(TEXT("%s rays=%d capsules=%d"),*World->GetMapName(),Rays,Capsules));
    return true;
}
#endif
