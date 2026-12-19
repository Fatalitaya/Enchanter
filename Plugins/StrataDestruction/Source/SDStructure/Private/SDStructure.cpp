#include "Modules/ModuleManager.h"
#if !UE_BUILD_SHIPPING
#include "SDDestructibleBuilding.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#endif

class FSDStructureModule : public FDefaultModuleImpl
{
#if !UE_BUILD_SHIPPING
    FDelegateHandle Handle;
    TWeakObjectPtr<ASDWall> Light, Heavy;
    int32 Steps = 0;
    double Elapsed = 0;
    double InitialZ = 0;
    double Ratio = 0;
    bool Done = false;

    void Probe(UWorld* World, ELevelTick, float Dt)
    {
        if (Done || !World || World->WorldType != EWorldType::Game || !World->HasBegunPlay() ||
            World->GetNetMode()!=NM_Standalone || Dt<=0) return;
        auto Finish = [this](bool Ok)
        {
            Done = true;
            UE_LOG(LogTemp,Display,TEXT("SD P01 pass=%d ratio=%.4f fall=%.5f steps=%d"),Ok?1:0,Ratio,Elapsed,Steps);
            FPlatformMisc::RequestExitWithStatus(false,Ok?0:1);
        };
        if (!Steps)
        {
            auto Spawn = [World](double Y,float Kg) -> ASDWall*
            {
                FActorSpawnParameters Params;
                Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
                auto* Body = World->SpawnActor<ASDDestructibleBuilding>(FVector(0,Y,10000),FRotator::ZeroRotator,Params);
                if (!Body) return nullptr;
                Body->MassKg = Kg;
                Body->GetStaticMeshComponent()->SetLinearDamping(0);
                if (!Body->Collapse()) return nullptr;
                const FGuid Window = FGuid::NewGuid();
                if (!Body->ApplyDetachedImpulse(FVector(200,0,0),Body->GetActorLocation(),Window) ||
                    Body->ApplyDetachedImpulse(FVector(200,0,0),Body->GetActorLocation(),Window)) return nullptr;
                return Body;
            };
            Light = Spawn(-500,100);
            Heavy = Spawn(500,1000);
            if (!Light.IsValid() || !Heavy.IsValid()) return Finish(false);
            InitialZ = Light->GetActorLocation().Z;
            ++Steps;
            return;
        }
        if (!Light.IsValid() || !Heavy.IsValid()) return Finish(false);
        ++Steps;
        Elapsed += Dt;
        const double V1 = Light->GetStaticMeshComponent()->GetPhysicsLinearVelocity().X;
        const double V2 = Heavy->GetStaticMeshComponent()->GetPhysicsLinearVelocity().X;
        if (V2>0) Ratio = V1/V2;
        if (InitialZ-Light->GetActorLocation().Z>=500 || Elapsed>=2)
        {
            const double Expected = FMath::Sqrt(1000./980.);
            Finish(FMath::Abs(Elapsed-Expected)<=2*Dt && FMath::Abs(Ratio-10)<=.5 &&
                FMath::Abs(V1-200)<=10 && FMath::Abs(V2-20)<=1);
        }
    }

public:
    virtual void StartupModule() override
    {
        if (FParse::Param(FCommandLine::Get(),TEXT("SDPhysicsTest")))
            Handle = FWorldDelegates::OnWorldPostActorTick.AddRaw(this,&FSDStructureModule::Probe);
    }
    virtual void ShutdownModule() override
    {
        FWorldDelegates::OnWorldPostActorTick.Remove(Handle);
    }
#endif
};

IMPLEMENT_MODULE(FSDStructureModule, SDStructure)
