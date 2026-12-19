#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "SDRegionHost.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
class FSDContactSequence final : public IAutomationLatentCommand
{
public:
    FSDContactSequence(UWorld* InWorld, FAutomationTestBase* InTest)
        : World(InWorld), Test(InTest), Started(InWorld->GetTimeSeconds()) {}

    bool Update() override
    {
        UWorld* W=World.Get();
        if (!W) return Fail(TEXT("Lost SD_ProofGround"));
        const double Now=W->GetTimeSeconds();
        if (Now-Started>20) return Fail(TEXT("Timed out during contact sequence"));
        if (!Phase)
        {
            for (TActorIterator<ASDRegionHost> It(W);It;++It)
                if (It->ZoneId==TEXT("Mobility")) Host=*It;
            for (TActorIterator<AActor> It(W);It;++It)
                if (It->ActorHasTag(TEXT("SDManaged_Sleeper")))
                    Body=It->FindComponentByClass<UStaticMeshComponent>();
            if (!Host.IsValid() || !Body.IsValid()) return Fail(TEXT("Missing Mobility or SDManaged_Sleeper fixture"));
            if (!Host->CanWrite()) return false;
            if (!Body->IsSimulatingPhysics()) return Fail(TEXT("Sleeper must simulate physics"));
            if (Body->GetCollisionObjectType()!=ECC_PhysicsBody)
                return Fail(TEXT("SD_Sleeper requires the PhysicsActor collision profile"));
            Walker=W->SpawnActor<ACharacter>(ACharacter::StaticClass(),Stand+FVector(0,0,95),FRotator::ZeroRotator);
            if (!Walker.IsValid()) return Fail(TEXT("Character spawn failed"));
            Walker->GetCharacterMovement()->bRunPhysicsWithNoController=true;
            Walker->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
            Phase=1;
            Time=Now;
            return false;
        }
        if (!Walker.IsValid() || !Host.IsValid() || !Body.IsValid()) return Fail(TEXT("Fixture unloaded"));
        if (Phase==1)
        {
            if (Now-Time<1.0 || !Walker->GetCharacterMovement()->IsMovingOnGround()) return false;
            Original=Body->GetComponentLocation();
            if (FMath::Abs(Original.Z-50)>5 || FVector::Dist2D(Original,FVector(4140,850,0))>5)
                return Fail(TEXT("Sleeper not supported by initial surface"));
            InitialZ=Walker->GetActorLocation().Z;
            Body->PutAllRigidBodiesToSleep();
            Time=Now;
            Phase=2;
            return false;
        }
        if (Phase==2)
        {
            if (Now-Time<0.2) return false;
            if (Body->IsAnyRigidBodyAwake()) return Fail(TEXT("Rigid body did not remain asleep"));
            BaseRevision=Host->GetTerrainRevision();
            if (Host->CreateCrater(Original,475,900,0).Result!=ESDResult::Queued)
                return Fail(TEXT("Excavation not queued"));
            Phase=3;
            return false;
        }

        const FVector Beside=Stand+FVector(125,0,0);
        if (!GroundMatches(Original) || !GroundMatches(Stand) || !GroundMatches(Beside))
            return Fail(TEXT("Committed height disagrees with active world collision"));
        if (!SafeStanding()) return Fail(TEXT("Character displaced or penetrating during terrain update"));
        const int64 Revision=Host->GetTerrainRevision();
        if (Phase==3)
        {
            if (Revision==BaseRevision) return false;
            if (Revision!=BaseRevision+1 || Host->SampleGround(Original).HeightCm>-85)
                return Fail(TEXT("Excavation did not reach the expected depth"));
            if (Body->IsAnyRigidBodyAwake()) bAwoke=true;
            if (Body->GetPhysicsLinearVelocity().Z < -20) bFalling=true;
            if (Original.Z-Body->GetComponentLocation().Z < 50) return false;
            if (!bAwoke || !bFalling) return Fail(TEXT("Missing wake event or downward motion"));
            Time=Now;
            Phase=4;
            return false;
        }
        if (Phase==4)
        {
            if (Now-Time<1.5) return false;
            const FVector Rest=Body->GetComponentLocation();
            if (Rest.Z<-48 || Rest.Z>0 || FMath::Abs(Body->GetPhysicsLinearVelocity().Z)>20)
                return Fail(TEXT("Box did not settle within crater"));
            Drop=Original.Z-Rest.Z;
            if (Host->PaintPath(ESDBrush::Fill,{Stand},800,0,300).Result!=ESDResult::Queued)
                return Fail(TEXT("Fill not queued"));
            Phase=5;
            return false;
        }
        if (Phase==5)
        {
            if (Revision==BaseRevision+1) return false;
            if (Revision!=BaseRevision+2 || Host->SampleGround(Beside).HeightCm<15 ||
                FMath::Abs(Host->SampleGround(Stand).HeightCm)>1)
                return Fail(TEXT("Fill failed to respect standing capsule footprint"));
            Time=Now;
            Phase=6;
        }
        if (Now-Time<1.0) return false;
        if (!Host->CanWrite() || !Walker->GetCharacterMovement()->IsMovingOnGround())
            return Fail(TEXT("Final terrain or movement base unavailable"));
        auto* Floor=Walker->GetCharacterMovement()->CurrentFloor.HitResult.GetComponent();
        if (!Floor || Floor->GetOwner()!=Host.Get() || !Floor->IsCollisionEnabled())
            return Fail(TEXT("Character still based on retired proxy"));
        UE_LOG(LogTemp,Display,TEXT("SD C02 asleep=1 awake=1 fall=%.2fcm raised=%.2fcm protected=%.2fcm ready=1"),
            Drop,Host->SampleGround(Beside).HeightCm,Host->SampleGround(Stand).HeightCm);
        Walker->Destroy();
        return true;
    }
private:
    bool GroundMatches(FVector P) const
    {
        const auto Ground=World->GetSubsystem<USDWorldSubsystem>()->QueryCommittedGround(P);
        if (Ground.State!=ESDGroundState::Ready || Ground.Zone!=Host->ZoneId ||
            Ground.Revision!=Host->GetTerrainRevision()) return false;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(SDContact),false,Walker.Get());
        Params.AddIgnoredActor(Body->GetOwner());
        FHitResult Hit;
        return World->LineTraceSingleByChannel(Hit,P+FVector(0,0,250),P-FVector(0,0,250),ECC_Visibility,Params)
            && Hit.GetActor()==Host.Get() && FMath::Abs(Hit.ImpactPoint.Z-Ground.HeightCm)<=1;
    }

    bool SafeStanding() const
    {
        const FVector C=Walker->GetActorLocation();
        const auto* Capsule=Walker->GetCapsuleComponent();
        if (FVector::Dist2D(Stand,C)>3 || FMath::Abs(InitialZ-C.Z)>4) return false;
        const auto Shape=FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(),Capsule->GetScaledCapsuleHalfHeight());
        return !World->OverlapBlockingTestByChannel(C,FQuat::Identity,ECC_Pawn,Shape,
            FCollisionQueryParams(SCENE_QUERY_STAT(SDContactCapsule),false,Walker.Get()));
    }

    bool Fail(const TCHAR* Message)
    {
        Test->AddError(FString::Printf(TEXT("C02 phase %d: %s"),Phase,Message));
        if (Walker.IsValid()) Walker->Destroy();
        return true;
    }

    TWeakObjectPtr<UWorld> World;
    FAutomationTestBase* Test;
    double Started;
    TWeakObjectPtr<ASDRegionHost> Host;
    TWeakObjectPtr<UStaticMeshComponent> Body;
    TWeakObjectPtr<ACharacter> Walker;
    const FVector Stand=FVector(5600,800,0);
    FVector Original=FVector::ZeroVector;
    int64 BaseRevision=0;
    int32 Phase=0;
    double Time=0,InitialZ=0,Drop=0;
    bool bAwoke=false,bFalling=false;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDGroundContactTest,"Strata.Terrain.C02",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FSDGroundContactTest::RunTest(const FString&)
{
    for (const auto& Context : GEngine->GetWorldContexts())
        if (Context.WorldType==EWorldType::Game && Context.World() &&
            Context.World()->GetMapName().EndsWith(TEXT("SD_ProofGround")))
        {
            ADD_LATENT_AUTOMATION_COMMAND(FSDContactSequence(Context.World(),this));
            return true;
        }
    AddError(TEXT("Run with /Game/Maps/SD_ProofGround -game"));
    return false;
}
#endif
