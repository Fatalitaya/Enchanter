#include "SDSceneFeedback.h"
#include "SDImpactFeedback.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "NiagaraDataChannelAsset.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"

ASDSceneFeedback::ASDSceneFeedback()
{
    PrimaryActorTick.bCanEverTick=true;
    RootComponent=CreateDefaultSubobject<USceneComponent>(TEXT("Origin"));
    Listener=CreateDefaultSubobject<USDImpactFeedback>(TEXT("Listener"));
    Dust=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Dust"));
    Chips=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Chips"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    for (auto* Mesh:{Dust.Get(),Chips.Get()})
    {
        Mesh->SetupAttachment(RootComponent);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetStaticMesh(Sphere.Object);
        Mesh->SetCastShadow(false);
    }
}

void ASDSceneFeedback::BeginPlay()
{
    Super::BeginPlay();
    if (GetNetMode()==NM_DedicatedServer) return;
    Listener->ImpactSound=Sound;
    Listener->Channel=EventChannel;
    Listener->Dust=NiagaraDust;
    if (DustMaterial) Dust->SetMaterial(0,DustMaterial);
    if (StoneMaterial) Chips->SetMaterial(0,StoneMaterial);
    GetWorld()->GetSubsystem<USDWorldSubsystem>()->OnPresentation.AddDynamic(this,&ASDSceneFeedback::AddBurst);
}
void ASDSceneFeedback::EndPlay(const EEndPlayReason::Type Reason)
{
    if (auto* State=GetWorld()->GetSubsystem<USDWorldSubsystem>())
        State->OnPresentation.RemoveDynamic(this,&ASDSceneFeedback::AddBurst);
    Super::EndPlay(Reason);
}
void ASDSceneFeedback::AddBurst(FSDPresentationEvent Event)
{
    auto* Camera=UGameplayStatics::GetPlayerCameraManager(this,0);
    if (!Camera || FVector::DistSquared(Camera->GetCameraLocation(),Event.WorldPosition)>64000000) return;
    if (Bursts.Num()>=16) Bursts.RemoveAt(0);
    Bursts.Add({Event.WorldPosition,0,Event.Intensity,Event.Seed});
}
void ASDSceneFeedback::Tick(float Delta)
{
    Super::Tick(Delta);
    if (Bursts.IsEmpty()) return;
    TArray<FTransform> Puffs,Fragments;
    for (int32 I=Bursts.Num()-1;I>=0;--I)
    {
        FBurst& B=Bursts[I];
        B.Age+=Delta;
        const float T=B.Age;
        if (T>=1.65f) { Bursts.RemoveAtSwap(I); continue; }
        FRandomStream Random(B.Seed);
        for (int32 K=0; K<16; ++K)
        {
            const float Angle=K*2.39996f;
            const FVector D(FMath::Cos(Angle),FMath::Sin(Angle),0);
            const float Speed=Random.FRandRange(95,470);
            const float Vz=Random.FRandRange(250,700);
            const FVector P=B.Position+D*Speed*T+FVector(0,0,T*(Vz-490*T));
            if (P.Z>B.Position.Z)
                Fragments.Emplace(D.Rotation(),P,FVector(.115,.065,.047)*B.Strength);
            // A data channel publishes events even when no Niagara renderer subscribes.
            if (DustMaterial && !NiagaraDust)
            {
                const FVector Q=B.Position+D*Speed*.67*(1-FMath::Exp(-T*3))+FVector(0,0,45+T*(80+K*6));
                const double Size=(.5+.08*K)*FMath::Sin(T*PI/1.65)*B.Strength;
                Puffs.Emplace(FQuat::Identity,Q,FVector(Size));
            }
        }
    }
    auto Update=[](UInstancedStaticMeshComponent* Mesh,const TArray<FTransform>& Instances)
    {
        if (Mesh->GetInstanceCount()!=Instances.Num())
        {
            Mesh->ClearInstances();
            if (!Instances.IsEmpty()) Mesh->AddInstances(Instances,false,true,false);
        }
        else if (!Instances.IsEmpty()) Mesh->BatchUpdateInstancesTransforms(0,Instances,true,true,true);
    };
    Update(Dust,Puffs);
    Update(Chips,Fragments);
}
