#include "YardGrenade.h"

#include "Components/InputComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "SDImpactComponent.h"
#include "SDWall.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr float ShellRadius = 9.f;

void ConfigureVisual(UStaticMeshComponent* Part, USceneComponent* Parent, UStaticMesh* Mesh)
{
    Part->SetupAttachment(Parent);
    Part->SetStaticMesh(Mesh);
    Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Part->SetGenerateOverlapEvents(false);
    Part->SetCanEverAffectNavigation(false);
    Part->SetCastShadow(false);
}

void UpdateDots(UInstancedStaticMeshComponent* Mesh, const TArray<FTransform>& Dots)
{
    if (Mesh->GetInstanceCount() != Dots.Num())
    {
        Mesh->ClearInstances();
        if (Dots.Num()) Mesh->AddInstances(Dots,false,false,false);
    }
    else if (Dots.Num()) Mesh->BatchUpdateInstancesTransforms(0,Dots,false,true,true);
}
}

AYardGrenade::AYardGrenade()
{
    PrimaryActorTick.bCanEverTick = true;
    bReplicates = true;
    SetReplicateMovement(true);
    Shell = CreateDefaultSubobject<USphereComponent>(TEXT("Shell"));
    SetRootComponent(Shell);
    Shell->InitSphereRadius(ShellRadius);
    Shell->SetCollisionProfileName(TEXT("BlockAllDynamic"));
    Shell->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);
    Shell->SetGenerateOverlapEvents(false);
    Shell->SetCanEverAffectNavigation(false);

    Flight = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Flight"));
    Flight->SetUpdatedComponent(Shell);
    Flight->Velocity = FVector::ZeroVector;
    Flight->bInitialVelocityInLocalSpace = false;
    Flight->bShouldBounce = true;
    Flight->Bounciness = 0.24f;
    Flight->Friction = 0.67f;
    Flight->BounceVelocityStopSimulatingThreshold = 95.f;
    Flight->bForceSubStepping = true;
    GroundBrush = CreateDefaultSubobject<USDImpactComponent>(TEXT("GroundBrush"));
    GroundBrush->RadiusCm = 340;
    GroundBrush->DepthMm = 840;
    GroundBrush->RimMm = 120;

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Orange(TEXT("/Game/Enchanter/TestYard/M_Oxide.M_Oxide"));
    Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
    ConfigureVisual(Body,Shell,Sphere.Object);
    Body->SetRelativeScale3D(FVector(.18));
    Body->SetMaterial(0,Orange.Object);
    Band = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SignalBand"));
    ConfigureVisual(Band,Shell,Sphere.Object);
    Band->SetRelativeScale3D(FVector(.187,.187,.125));
    Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("SignalLight"));
    Light->SetupAttachment(Shell);
    Light->SetCastShadows(false);
    Light->SetLightColor(FLinearColor(1,.22f,.018f));
    Light->SetAttenuationRadius(110);
    Sparks = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Sparks"));
    Dust = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Dust"));
    ConfigureVisual(Sparks,Shell,Sphere.Object);
    ConfigureVisual(Dust,Shell,Sphere.Object);
}

void AYardGrenade::BeginPlay()
{
    Super::BeginPlay();
    if (GetInstigator()) Shell->IgnoreActorWhenMoving(GetInstigator(),true);
    if (GlowMaterial)
    {
        Band->SetMaterial(0,GlowMaterial);
        Sparks->SetMaterial(0,GlowMaterial);
    }
    if (DustMaterial) Dust->SetMaterial(0,DustMaterial);
    if (HasAuthority())
        GetWorldTimerManager().SetTimer(Fuse,this,&AYardGrenade::Detonate,FMath::Max(.2f,FuseSeconds));
    else
    {
        Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Flight->Deactivate();
    }
}

void AYardGrenade::Detonate()
{
    if (!HasAuthority() || bSpent) return;
    GetWorldTimerManager().ClearTimer(Fuse);
    const FVector Center = GetActorLocation();
    Flight->StopMovementImmediately();
    Flight->Deactivate();
    Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    ShowExplosion(Center);
    SetLifeSpan(1.25f);

    // Only a near-ground blast can carve a crater. A roof hit must not dig through the building.
    FSDTicket Ticket;
    auto* State = GetWorld()->GetSubsystem<USDWorldSubsystem>();
    if (State)
    {
        const auto Hit = State->QueryCommittedGround(Center);
        const double Gap = Center.Z-Hit.HeightCm;
        if (Hit.State == ESDGroundState::Ready && Gap >= -ShellRadius && Gap < 200.)
        {
            const int32 Strength = FMath::RoundToInt32(100.*FMath::Clamp((200.-Gap)/170.,0.,1.));
            if (Strength > 0) Ticket = GroundBrush->ImpactAt(Center,Strength);
        }
    }

    // Snapshot candidates before damage callbacks can change the set of actors.
    TArray<TWeakObjectPtr<ASDWall>> Targets;
    const float Radius = FMath::Clamp(DamageRadiusCm,1.f,1000.f);
    for (TActorIterator<ASDWall> It(GetWorld()); It; ++It)
        if (It->GetStaticMeshComponent()->Bounds.GetBox().ComputeSquaredDistanceToPoint(Center) <= FMath::Square(Radius))
            Targets.Add(*It);

    int32 Damaged = 0;
    for (const auto& Weak : Targets)
    {
        ASDWall* Part = Weak.Get();
        if (!Part) continue;
        UStaticMeshComponent* Mesh = Part->GetStaticMeshComponent();
        FVector Closest;
        const float Distance = Mesh->GetClosestPointOnCollision(Center,Closest);
        if (Distance < 0 || Distance >= Radius) continue;
        const float Alpha = 1.f-Distance/Radius;
        if (!Part->bFallen)
        {
            UGameplayStatics::ApplyDamage(Part,PeakDamage*Alpha,GetInstigatorController(),this,nullptr);
            ++Damaged;
        }
        if (IsValid(Mesh) && Mesh->IsSimulatingPhysics())
        {
            const FVector Dir = (Mesh->Bounds.Origin-Center+FVector(0,0,65)).GetSafeNormal();
            Mesh->AddImpulse(Dir*FMath::Min(160000.f,Mesh->GetMass()*480.f)*Alpha);
        }
    }
    UE_LOG(LogTemp,Display,TEXT("Yard blast %s damaged=%d craterQueued=%d"),
        *Center.ToCompactString(),Damaged,Ticket.Result == ESDResult::Queued);
}

void AYardGrenade::ShowExplosion_Implementation(FVector Location)
{
    bSpent = true;
    Age = 0;
    if (GetNetMode() == NM_DedicatedServer) return;
    SetActorLocation(Location);
    Body->SetVisibility(false);
    Band->SetVisibility(false);
    Light->SetRelativeLocation(FVector(0,0,48));
    Light->SetAttenuationRadius(1050);
    Light->SetIntensity(35000);
    if (BlastSound) UGameplayStatics::PlaySoundAtLocation(this,BlastSound,Location);
    OnExplosion(Location);
}

void AYardGrenade::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (GetNetMode() == NM_DedicatedServer) return;
    Age += DeltaSeconds;
    if (!bSpent)
    {
        Light->SetIntensity(80.f+65.f*FMath::Sin(Age*21.f));
        return;
    }
    Light->SetIntensity(35000.f*FMath::Exp(-Age*17.f));
    TArray<FTransform> Dots;
    FRandomStream Random(1701);
    if (Age < .48f)
    {
        const float Fade = 1-Age/.48f;
        for (int32 I=0; I<32; ++I)
        {
            FVector Dir = Random.VRand();
            Dir.Z = FMath::Abs(Dir.Z);
            const FVector Offset = Dir*Random.FRandRange(290,1080)*Age-FVector(0,0,490*Age*Age);
            Dots.Emplace(Dir.Rotation(),Offset,FVector(.38f,.052f,.052f)*Fade);
        }
        if (Age < .16f) Dots.Emplace(FQuat::Identity,FVector(0,0,28),FVector(1.65f*FMath::Sin(PI*Age/.16f)));
    }
    UpdateDots(Sparks,Dots);
    Dots.Reset();
    if (DustMaterial && Age < 1.14f)
    {
        for (int32 I=0; I<12; ++I)
        {
            const float Angle = I*2.4f;
            FVector Offset = FVector(FMath::Cos(Angle),FMath::Sin(Angle),0)*(35+I*11)*(1-FMath::Exp(-Age*5));
            Offset.Z = Age*(90+I*8);
            const float Size = FMath::Max(0.f,FMath::Sin(PI*Age/1.14f))*(1.15f+I*.06f);
            Dots.Emplace(FQuat::Identity,Offset,FVector(Size));
        }
    }
    UpdateDots(Dust,Dots);
}

AYardThrower::AYardThrower()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Origin")));
    GrenadeClass = AYardGrenade::StaticClass();
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    Arc = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("AimPreview"));
    ConfigureVisual(Arc,RootComponent,Sphere.Object);
}

void AYardThrower::BeginPlay()
{
    Super::BeginPlay();
    if (GrenadeClass)
        if (auto* Glow = GrenadeClass.GetDefaultObject()->GlowMaterial.Get()) Arc->SetMaterial(0,Glow);
    if (GetNetMode() == NM_DedicatedServer || GetNetMode() == NM_Client) SetActorTickEnabled(false);
}

bool AYardThrower::ComputeLaunch(FVector& Start, FVector& Velocity) const
{
    auto* PC = LocalPlayer.Get();
    if (!PC || !PC->GetPawn() || !GrenadeClass) return false;
    FVector Eye;
    FRotator View;
    PC->GetPlayerViewPoint(Eye,View);
    const FVector Direction = (View.Vector()+FVector(0,0,.17)).GetSafeNormal();
    const FVector HandOffset = FRotationMatrix(View).GetUnitAxis(EAxis::Y)*23 - FVector(0,0,12);
    Start = Eye + Direction*52 + HandOffset;
    Velocity = (Direction*960 - HandOffset).GetSafeNormal()*SpeedCmPerSec;
    FCollisionQueryParams Params;
    Params.AddIgnoredActor(PC->GetPawn());
    return !GetWorld()->SweepTestByChannel(Eye,Start,FQuat::Identity,ECC_Visibility,
        FCollisionShape::MakeSphere(ShellRadius),Params);
}

void AYardThrower::BeginAim()
{
    if (!HasAuthority() || !LocalPlayer.IsValid() || GetWorld()->GetTimeSeconds() < ReadyAt) return;
    bAiming = true;
}

void AYardThrower::ReleaseThrow()
{
    if (!bAiming || !HasAuthority()) return;
    bAiming = false;
    Arc->ClearInstances();
    FVector Start, Velocity;
    if (!ComputeLaunch(Start,Velocity)) return;
    auto* PC = LocalPlayer.Get();
    FActorSpawnParameters Params;
    Params.Owner = PC;
    Params.Instigator = PC->GetPawn();
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
    if (auto* Grenade = GetWorld()->SpawnActor<AYardGrenade>(GrenadeClass,Start,FRotator::ZeroRotator,Params))
    {
        Grenade->Flight->Velocity = Velocity;
        Grenade->Flight->UpdateComponentVelocity();
        ReadyAt = GetWorld()->GetTimeSeconds()+Cooldown;
        UE_LOG(LogTemp,Display,TEXT("Yard throw %s speed=%.0f"),*Start.ToCompactString(),Velocity.Size());
    }
}

void AYardThrower::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!LocalPlayer.IsValid())
    {
        APlayerController* PC = GetWorld()->GetFirstPlayerController();
        if (!PC || !PC->IsLocalController() || !PC->GetPawn()) return;
        LocalPlayer = PC;
        EnableInput(PC);
        InputComponent->BindKey(EKeys::G,IE_Pressed,this,&AYardThrower::BeginAim);
        InputComponent->BindKey(EKeys::G,IE_Released,this,&AYardThrower::ReleaseThrow);
    }
    if (!bAiming) return;
    FVector Start,Velocity;
    if (!ComputeLaunch(Start,Velocity))
    {
        Arc->ClearInstances();
        return;
    }
    const auto* Defaults = GrenadeClass.GetDefaultObject();
    FPredictProjectilePathParams Params(ShellRadius,Start,Velocity,Defaults->FuseSeconds,ECC_Visibility,LocalPlayer->GetPawn());
    Params.OverrideGravityZ = GetWorld()->GetGravityZ()*Defaults->Flight->ProjectileGravityScale;
    Params.SimFrequency = 26.f;
    FPredictProjectilePathResult Prediction;
    UGameplayStatics::PredictProjectilePath(this,Params,Prediction);
    TArray<FTransform> Points;
    const auto ToLocal = GetActorTransform().Inverse();
    for (int32 I=1; I<Prediction.PathData.Num(); ++I)
    {
        const bool Last = I == Prediction.PathData.Num()-1;
        Points.Emplace(FQuat::Identity,ToLocal.TransformPosition(Prediction.PathData[I].Location),
            FVector(Last ? .145 : FMath::Min(.053,.016+I*.002)));
    }
    UpdateDots(Arc,Points);
}