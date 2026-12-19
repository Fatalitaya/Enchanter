#include "SDMobilityCourse.h"
#include "SDRegionHost.h"
#include "AIController.h"
#include "Navigation/PathFollowingComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "UObject/ConstructorHelpers.h"

ASDMobilityCourse::ASDMobilityCourse()
{
    PrimaryActorTick.bCanEverTick=true;
    PrimaryActorTick.TickGroup=TG_PrePhysics;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Course")));
    auto* View=CreateDefaultSubobject<UCameraComponent>(TEXT("Overlook"));
    View->SetupAttachment(RootComponent);
    View->SetRelativeLocation(FVector(0,-1750,2150));
    View->SetRelativeRotation(FRotator(-51,90,0));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Tyre(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    auto Block=[&](FName Label,FVector Location,FVector Scale,bool Nav)
    {
        auto* Component=CreateDefaultSubobject<UStaticMeshComponent>(Label);
        Component->SetupAttachment(RootComponent);
        Component->SetStaticMesh(Cube.Object);
        Component->SetRelativeLocation(Location);
        Component->SetRelativeScale3D(Scale);
        Component->SetCollisionProfileName(TEXT("BlockAll"));
        Component->SetCanEverAffectNavigation(Nav);
        return Component;
    };
    Chassis=Block(TEXT("Rover"),FVector(-1150,-600,78),FVector(2.55,1.45,0.45),false);
    Chassis->SetCollisionProfileName(TEXT("PhysicsActor"));
    Chassis->SetAngularDamping(3.f);
    Chassis->SetLinearDamping(0.05f);
    for (int32 I=0; I<4; ++I)
    {
        auto* Wheel=CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Wheel%d"),I));
        Wheel->SetupAttachment(RootComponent);
        Wheel->SetStaticMesh(Tyre.Object);
        Wheel->SetRelativeLocation(FVector(-1150+(I&1?94:-94),-600+(I&2?78:-78),34));
        Wheel->SetRelativeScale3D(FVector(0.68,0.68,0.22));
        Wheel->SetRelativeRotation(FRotator(0,0,90));
        Wheel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Wheel->SetCanEverAffectNavigation(false);
        Wheels.Add(Wheel);
    }
    Block(TEXT("NorthWall"),FVector(0,1325,135),FVector(1.2,5.5,2.7),true);
    Block(TEXT("SouthWall"),FVector(0,185,135),FVector(1.2,5.7,2.7),true);
    Gate=Block(TEXT("Gap"),FVector(0,760,135),FVector(1.2,5.8,2.7),true);
    Debris=Block(TEXT("Rubble"),FVector(0,575,65),FVector(2.5,2.1,1.3),true);
    Debris->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Debris->SetVisibility(false);
}

void ASDMobilityCourse::BeginPlay()
{
    Super::BeginPlay();
    bTesting=FParse::Param(FCommandLine::Get(),TEXT("SDMobilityTest"));
    BeginTime=GetWorld()->GetTimeSeconds();
    for (TActorIterator<ASDRegionHost> It(GetWorld()); It; ++It)
        if (It->GetTerrainCenter().Equals(GetActorLocation(),2))
        {
            Terrain=*It;
            AddTickPrerequisiteActor(Terrain);
            break;
        }
}

void ASDMobilityCourse::EndPlay(const EEndPlayReason::Type Reason)
{
    if (IsValid(Walker)) Walker->Destroy();
    Super::EndPlay(Reason);
}

void ASDMobilityCourse::ToggleView()
{
    if (auto* PC=GetWorld()->GetFirstPlayerController())
    {
        if (PC->GetViewTarget()==this)
            PC->SetViewTargetWithBlend(IsValid(PreviousView)?PreviousView.Get():PC->GetPawn(),0.35f);
        else
        {
            PreviousView=PC->GetViewTarget();
            PC->SetViewTargetWithBlend(this,0.35f);
        }
    }
}

bool ASDMobilityCourse::StartCrossing()
{
    if (!HasAuthority() || !IsValid(Terrain) || !Terrain->GetTerrainRevision()) return false;
    const FVector O=GetActorLocation();
    if (!bHasCrater)
    {
        auto Request=Terrain->CreateCrater(O+FVector(0,-600,0),475,900,70);
        if (Request.Result!=ESDResult::Queued) return false;
        bHasCrater=true;
    }
    if (IsValid(Walker)) Walker->Destroy();
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Walker=GetWorld()->SpawnActor<ACharacter>(ACharacter::StaticClass(),O+FVector(-1100,575,100),FRotator::ZeroRotator,Spawn);
    if (!Walker) return false;
    Walker->GetCharacterMovement()->MaxWalkSpeed=285;
    Walker->SpawnDefaultController();
    if (!Cast<AAIController>(Walker->GetController()))
    {
        auto* Controller=GetWorld()->SpawnActor<AAIController>();
        if (!Controller) return false;
        Controller->Possess(Walker);
    }
    auto* Marker=NewObject<UStaticMeshComponent>(Walker);
    Marker->SetupAttachment(Walker->GetRootComponent());
    Marker->SetStaticMesh(Wheels[0]->GetStaticMesh());
    Marker->SetRelativeScale3D(FVector(.7,.7,1.7));
    Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Marker->SetCanEverAffectNavigation(false);
    Marker->RegisterComponent();
    Gate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Gate->SetVisibility(false);
    Debris->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Debris->SetVisibility(true);
    Chassis->SetSimulatePhysics(true);
    Chassis->SetWorldLocationAndRotation(O+FVector(-1150,-600,78),FRotator::ZeroRotator,false,nullptr,ETeleportType::TeleportPhysics);
    Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);
    Chassis->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
    Chassis->SetMassOverrideInKg(NAME_None,950,true);
    bRunning=true;
    bPathStarted=bVehiclePassed=bAgentPassed=bCrossedGap=bManual=false;
    DownhillContacts=0;
    MaxWheelErrorCm=0;
    Launched=LastPath=GetWorld()->GetTimeSeconds();
    UE_LOG(LogTemp,Display,TEXT("SD mobility launched"));
    return true;
}

void ASDMobilityCourse::Drive()
{
    auto* PC=GetWorld()->GetFirstPlayerController();
    const bool Input=PC && PC->GetViewTarget()==this && !bTesting;
    const int32 Throttle=Input ? int32(PC->IsInputKeyDown(EKeys::W))-int32(PC->IsInputKeyDown(EKeys::S)) : 0;
    const int32 Steering=Input ? int32(PC->IsInputKeyDown(EKeys::D))-int32(PC->IsInputKeyDown(EKeys::A)) : 0;
    if (Throttle || Steering) bManual=true;
    const FVector C=Chassis->GetComponentLocation();
    const FVector P=C-GetActorLocation();
    const FVector F=Chassis->GetForwardVector();
    const FVector R=Chassis->GetRightVector();
    int32 Contacts=0;
    const float Mass=Chassis->GetMass();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SDMobility),false,this);
    for (int32 I=0; I<4; ++I)
    {
        const FVector Hub=C+F*(I&1?94:-94)+R*(I&2?78:-78);
        FHitResult Hit;
        const bool Touch=GetWorld()->LineTraceSingleByChannel(Hit,Hub+FVector(0,0,35),Hub-FVector(0,0,115),ECC_Visibility,Query);
        const double Travel=Touch ? Hub.Z-Hit.ImpactPoint.Z : 115;
        Wheels[I]->SetWorldLocationAndRotation(Hub-FVector(0,0,Travel-34),FRotator(0,Chassis->GetComponentRotation().Yaw,90));
        if (!Touch || Hit.GetActor()!=Terrain) continue;
        const auto Ground=Terrain->SampleGround(Hit.ImpactPoint);
        MaxWheelErrorCm=FMath::Max(MaxWheelErrorCm,float(FMath::Abs(Ground.HeightCm-Hit.ImpactPoint.Z)));
        if (Ground.HeightCm<GetActorLocation().Z-35) ++DownhillContacts;
        ++Contacts;
        // Each strut carries 1/4 sprung mass with 12 cm sag at 1 g.
        const double Velocity=Chassis->GetPhysicsLinearVelocityAtPoint(Hub).Z;
        const double Accel=FMath::Clamp((90-Travel)*81.67-13*Velocity,0.,3300.);
        Chassis->AddForceAtLocation(FVector(0,0,Mass*Accel/4),Hub);
    }
    if (Contacts>=2)
    {
        const FVector Speed=Chassis->GetPhysicsLinearVelocity();
        const double Target=CruiseSpeed*(bManual ? Throttle : (P.X<1120 ? 1 : 0));
        const FVector DriveForce=FMath::Clamp((Target-Speed.Dot(F))*4.,-600.,600.)*F.GetSafeNormal2D()
            -Speed.Dot(R)*6.*R.GetSafeNormal2D();
        Chassis->AddForce(DriveForce*Mass);
        const double Yaw=bManual?Steering*75.:-Chassis->GetComponentRotation().Yaw*3.;
        Chassis->AddTorqueInDegrees(FVector(0,0,(Yaw-Chassis->GetPhysicsAngularVelocityInDegrees().Z)*5),NAME_None,true);
    }
    if (!bVehiclePassed && P.X>1000 && DownhillContacts>0 && MaxWheelErrorCm<=1 && P.Z>25 && Contacts==4)
    {
        bVehiclePassed=true;
        UE_LOG(LogTemp,Display,TEXT("SD mobility vehicle ok contacts=%d maxError=%.3f"),DownhillContacts,MaxWheelErrorCm);
    }
}

void ASDMobilityCourse::Navigate()
{
    if (!IsValid(Walker) || bAgentPassed) return;
    const FVector O=GetActorLocation(), P=Walker->GetActorLocation()-O;
    if (FMath::Abs(P.X)<55 && P.Y>710 && P.Y<1020) bCrossedGap=true;
    const FVector Goal=O+FVector(1100,575,0);
    if (bCrossedGap && FVector::Dist2D(Walker->GetActorLocation(),Goal)<100 && Walker->GetCharacterMovement()->IsMovingOnGround())
    {
        bAgentPassed=true;
        UE_LOG(LogTemp,Display,TEXT("SD mobility AI gap ok"));
        return;
    }
    auto* AI=Cast<AAIController>(Walker->GetController());
    if (!AI || UNavigationSystemV1::IsNavigationBeingBuiltOrLocked(this)) return;
    const double Now=GetWorld()->GetTimeSeconds();
    if (Now-LastPath<0.5 || (bPathStarted && AI->GetMoveStatus()!=EPathFollowingStatus::Idle)) return;
    LastPath=Now;
    auto* Path=UNavigationSystemV1::FindPathToLocationSynchronously(this,Walker->GetActorLocation(),Goal,Walker);
    if (!Path || !Path->IsValid() || Path->IsPartial()) return;
    bPathStarted=AI->MoveToLocation(Goal,35,true,true,true,false,nullptr,false)!=EPathFollowingRequestResult::Failed;
    UE_LOG(LogTemp,Display,TEXT("SD mobility AI path points=%d"),Path->PathPoints.Num());
}

void ASDMobilityCourse::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const double Now=GetWorld()->GetTimeSeconds();
    if (auto* PC=GetWorld()->GetFirstPlayerController())
    {
        if (PC->WasInputKeyJustPressed(EKeys::I)) ToggleView();
        if (PC->WasInputKeyJustPressed(EKeys::J) && StartCrossing() && PC->GetViewTarget()!=this) ToggleView();
    }
    if (bTesting && !bRunning && Now>BeginTime+1) StartCrossing();
    if (bRunning && IsValid(Terrain))
    {
        Drive();
        Navigate();
    }
    if (bTesting && ((bVehiclePassed && bAgentPassed) || Now-BeginTime>35))
    {
        bTesting=false;
        UE_LOG(LogTemp,Display,TEXT("SD mobility result vehicle=%d ai=%d gap=%d contacts=%d error=%.3f position=%s agent=%s"),
            bVehiclePassed,bAgentPassed,bCrossedGap,DownhillContacts,MaxWheelErrorCm,
            *Chassis->GetComponentLocation().ToString(),IsValid(Walker)?*Walker->GetActorLocation().ToString():TEXT("none"));
        FPlatformMisc::RequestExitWithStatus(false,bVehiclePassed && bAgentPassed?0:1);
    }
}

