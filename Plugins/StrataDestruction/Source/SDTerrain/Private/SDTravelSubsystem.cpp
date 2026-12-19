#include "SDTravelSubsystem.h"
#include "SDWorldSubsystem.h"
#include "Components/CapsuleComponent.h"
#include "Components/WorldPartitionStreamingSourceComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"

namespace SDTravel
{
void Configure(UWorldPartitionStreamingSourceComponent& Source)
{
    Source.TargetState=EStreamingSourceTargetState::Activated;
    Source.Priority=EStreamingSourcePriority::High;
    auto& Shape=Source.Shapes.AddDefaulted_GetRef();
    Shape.bUseGridLoadingRange=false;
    // A 16 m tile plus the complete one-tile neighbourhood from any point in it.
    Shape.Radius=4600;
    Source.EnableStreamingSource();
}
}

ASDTravelAnchor::ASDTravelAnchor()
{
    bReplicates=true;
    bOnlyRelevantToOwner=true;
    PrimaryActorTick.bCanEverTick=true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Destination")));
    Source=CreateDefaultSubobject<UWorldPartitionStreamingSourceComponent>(TEXT("Prefetch"));
    SDTravel::Configure(*Source);
}

void ASDTravelAnchor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ASDTravelAnchor,Traveller);
    DOREPLIFETIME(ASDTravelAnchor,MinRevision);
    DOREPLIFETIME(ASDTravelAnchor,RequiredZone);
    DOREPLIFETIME(ASDTravelAnchor,bVerifyArrival);
}

bool ASDTravelAnchor::CanLand(FVector& Landing,uint32& Signature) const
{
    if (!IsValid(Traveller) || !Source->IsStreamingCompleted()) return false;
    const auto* State=GetWorld()->GetSubsystem<USDWorldSubsystem>();
    const auto* Capsule=Traveller->GetCapsuleComponent();
    if (!State || !Capsule) return false;
    const auto* Movement=Traveller->GetCharacterMovement();
    const double Radius=Capsule->GetScaledCapsuleRadius();
    const double Half=Capsule->GetScaledCapsuleHalfHeight();
    const FVector Target=GetActorLocation();
    const auto Center=State->QueryCommittedGround(Target);
    if (Center.State!=ESDGroundState::Ready || Center.Revision<MinRevision ||
        (!RequiredZone.IsNone() && Center.Zone!=RequiredZone)) return false;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SDTravel),false,Traveller);
    uint32 Hash=0;
    // The centre, capsule and one extra grid sample must all belong to active proxies.
    for (int32 Y=-1; Y<=1; ++Y)
    for (int32 X=-1; X<=1; ++X)
    {
        FVector P=Target+FVector(X,Y,0)*(Radius+25);
        const auto G=State->QueryCommittedGround(P);
        if (G.State!=ESDGroundState::Ready || G.Revision<1) return false;
        P.Z=G.HeightCm;
        FHitResult Hit;
        if (!GetWorld()->LineTraceSingleByChannel(Hit,P+FVector(0,0,50),P-FVector(0,0,50),ECC_Visibility,Params) ||
            !Cast<ASDRegionBase>(Hit.GetActor()) || FMath::Abs(Hit.ImpactPoint.Z-G.HeightCm)>1 ||
            (!X && !Y && !Movement->IsWalkable(Hit))) return false;
        Hash=FCrc::StrCrc32(*G.Zone.ToString(),Hash);
        Hash=FCrc::MemCrc32(&G.Revision,sizeof(G.Revision),Hash);
        const int32 Height=FMath::RoundToInt(G.HeightCm*10);
        Hash=FCrc::MemCrc32(&Height,sizeof(Height),Hash);
    }
    const FVector Foot(Target.X,Target.Y,Center.HeightCm);
    const FCollisionShape Shape=FCollisionShape::MakeCapsule(Radius,Half);
    const auto Channel=Capsule->GetCollisionObjectType();
    FHitResult Floor;
    if (!GetWorld()->SweepSingleByChannel(Floor,Foot+FVector(0,0,Half+55),Foot+FVector(0,0,Half-8),
        FQuat::Identity,Channel,Shape,Params) || Floor.bStartPenetrating || !Movement->IsWalkable(Floor) ||
        !Cast<ASDRegionBase>(Floor.GetActor())) return false;
    Landing=Floor.Location+FVector(0,0,2);
    if (GetWorld()->OverlapBlockingTestByChannel(Landing,FQuat::Identity,Channel,Shape,Params)) return false;
    Signature=Hash?Hash:1;
    return true;
}

void ASDTravelAnchor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (HasAuthority() || !HasLocalNetOwner()) return;
    FVector Landing;
    uint32 Signature=0;
    if (!CanLand(Landing,Signature)) return;
    if (Signature!=LastSent)
    {
        LastSent=Signature;
        ConfirmGround(Signature);
    }
    if (bVerifyArrival && !bArrived && Traveller->IsLocallyControlled() &&
        Traveller->GetActorLocation().Equals(Landing,5.0))
    {
        bArrived=true;
        UE_LOG(LogTemp,Display,TEXT("SD travel client landed signature=%08x"),Signature);
        ConfirmArrival();
    }
}

void ASDTravelAnchor::ConfirmArrival_Implementation()
{
    if (bVerifyArrival) bArrived=true;
}

void ASDTravelAnchor::ConfirmGround_Implementation(uint32 Signature)
{
    Confirmed=Signature;
}

bool USDTravelSubsystem::DoesSupportWorldType(EWorldType::Type Type) const
{
    return Type==EWorldType::Game || Type==EWorldType::PIE;
}

void USDTravelSubsystem::OnWorldBeginPlay(UWorld& World)
{
    Super::OnWorldBeginPlay(World);
    bTesting=World.GetNetMode()!=NM_Client && FParse::Param(FCommandLine::Get(),TEXT("SDTravelTest"));
    TestStarted=World.GetTimeSeconds();
}

TStatId USDTravelSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(USDTravelSubsystem,STATGROUP_Tickables);
}

bool USDTravelSubsystem::PrefetchFor(AActor* Subject,bool bEnable)
{
    if (!IsValid(Subject) || Subject->GetWorld()!=GetWorld()) return false;
    static const FName Tag(TEXT("SDTravelSource"));
    TInlineComponentArray<UWorldPartitionStreamingSourceComponent*> Sources(Subject);
    for (auto* Source : Sources)
    {
        if (!Source->ComponentHasTag(Tag)) continue;
        if (bEnable) Source->EnableStreamingSource();
        else Source->DisableStreamingSource();
        return true;
    }
    if (!bEnable) return true;
    auto* Source=NewObject<UWorldPartitionStreamingSourceComponent>(Subject);
    Source->ComponentTags.Add(Tag);
    SDTravel::Configure(*Source);
    Source->RegisterComponent();
    return Source->IsRegistered();
}

bool USDTravelSubsystem::IsPreparing(ACharacter* Traveller) const
{
    for (ASDTravelAnchor* Anchor : Pending)
        if (IsValid(Anchor) && Anchor->Traveller==Traveller) return true;
    return false;
}

bool USDTravelSubsystem::RequestTravel(ACharacter* Traveller,FVector Destination,FName RequiredZone,int64 MinRevision,float TimeoutSeconds)
{
    if (!IsValid(Traveller) || !Traveller->HasAuthority() || Traveller->GetWorld()!=GetWorld() ||
        GetWorld()->GetNetMode()==NM_Client || IsPreparing(Traveller) || Destination.ContainsNaN() ||
        !FMath::IsFinite(TimeoutSeconds) || TimeoutSeconds<=0 || MinRevision<1) return false;
    auto* Controller=Cast<APlayerController>(Traveller->GetController());
    FActorSpawnParameters Args;
    Args.Owner=Controller;
    Args.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Anchor=GetWorld()->SpawnActor<ASDTravelAnchor>(ASDTravelAnchor::StaticClass(),Destination,FRotator::ZeroRotator,Args);
    if (!Anchor) return false;
    Anchor->Traveller=Traveller;
    Anchor->MinRevision=MinRevision;
    Anchor->RequiredZone=RequiredZone;
    Anchor->Deadline=GetWorld()->GetTimeSeconds()+TimeoutSeconds;
    Anchor->bRemote=Controller && !Controller->IsLocalController();
    Pending.Add(Anchor);
    return true;
}

void USDTravelSubsystem::Finish(ASDTravelAnchor* Anchor,ESDTravelResult Result)
{
    if (!Pending.RemoveSingleSwap(Anchor) || !IsValid(Anchor)) return;
    if (bTesting && Anchor->Traveller==TestCharacter) LastResult=Result;
    if (Result==ESDTravelResult::Arrived && bTesting && Anchor->bRemote)
    {
        TestArrival=Anchor;
        Anchor->bVerifyArrival=true;
        Anchor->ForceNetUpdate();
        Anchor->SetLifeSpan(15);
    }
    else if (Result==ESDTravelResult::Arrived) Anchor->SetLifeSpan(1);
    else Anchor->Source->DisableStreamingSource();
    OnTravelFinished.Broadcast(Anchor->Traveller,Result,Anchor->GetActorLocation());
    if (Result!=ESDTravelResult::Arrived && IsValid(Anchor)) Anchor->Destroy();
}

void USDTravelSubsystem::CancelTravel(ACharacter* Traveller)
{
    for (ASDTravelAnchor* Anchor : Pending)
        if (IsValid(Anchor) && Anchor->Traveller==Traveller)
        {
            Finish(Anchor,ESDTravelResult::Cancelled);
            return;
        }
}

void USDTravelSubsystem::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!Pending.IsEmpty())
    {
        const auto Snapshot=Pending;
        for (ASDTravelAnchor* Anchor : Snapshot)
        {
            if (!IsValid(Anchor)) { Pending.RemoveSingleSwap(Anchor); continue; }
            if (!Pending.Contains(Anchor)) continue;
            auto* Character=Anchor->Traveller.Get();
            if (!IsValid(Character) || (Anchor->bRemote && Character->GetController()!=Anchor->GetOwner()))
            {
                Finish(Anchor,ESDTravelResult::Cancelled);
                continue;
            }
            if (GetWorld()->GetTimeSeconds()>=Anchor->Deadline)
            {
                Finish(Anchor,ESDTravelResult::TimedOut);
                continue;
            }
            FVector Landing;
            uint32 Signature=0;
            if (!Anchor->CanLand(Landing,Signature) || (Anchor->bRemote && Signature!=Anchor->Confirmed)) continue;
            if (!Character->TeleportTo(Landing,Character->GetActorRotation(),false,true))
            {
                Finish(Anchor,ESDTravelResult::Blocked);
                continue;
            }
            Character->GetCharacterMovement()->StopMovementImmediately();
            Character->GetCharacterMovement()->bForceNextFloorCheck=true;
            Character->ForceNetUpdate();
            Finish(Anchor,ESDTravelResult::Arrived);
        }
    }
    if (bTesting) TestRoute();
}

void USDTravelSubsystem::TestRoute()
{
    auto End=[this](bool OK)
    {
        bTesting=false;
        UE_LOG(LogTemp,Display,TEXT("SD travel wp=%d completed=%d passed=%d"),
            GetWorld()->IsPartitionedWorld(),TestStep,OK);
        FPlatformMisc::RequestExitWithStatus(false,OK?0:1);
    };
    const bool Network=GetWorld()->GetNetMode()!=NM_Standalone;
    if (GetWorld()->GetTimeSeconds()-TestStarted>(Network?120:30)) return End(false);
    auto* Terrain=GetWorld()->GetSubsystem<USDWorldSubsystem>();
    const FVector Home(420,360,0),Pit(3200,3200,0);
    if (!TestStep)
    {
        auto* PC=GetWorld()->GetFirstPlayerController();
        if (Network && (!PC || PC->IsLocalController() || !PC->GetPawn())) return;
        const auto Ground=Terrain->QueryCommittedGround(Home);
        if (Ground.State!=ESDGroundState::Ready) return;
        TestCharacter=GetWorld()->SpawnActor<ACharacter>(ACharacter::StaticClass(),Home+FVector(0,0,Ground.HeightCm+90),FRotator::ZeroRotator);
        if (!TestCharacter || !PrefetchFor(TestCharacter)) return End(false);
        if (Network)
        {
            TestCharacter->SetReplicates(true);
            PC->Possess(TestCharacter);
            if (PC->GetPawn()!=TestCharacter) return End(false);
        }
        if (!RequestTravel(TestCharacter,Pit,NAME_None,999999,0.25f) ||
            RequestTravel(TestCharacter,Pit,NAME_None)) return End(false);
        ++TestStep;
        return;
    }
    if (!IsValid(TestCharacter)) return End(false);
    if (TestStep<=2 && FVector::Dist2D(Home,TestCharacter->GetActorLocation())>1) return End(false);
    if (IsPreparing(TestCharacter)) return;
    if (Network && TestStep>=3)
    {
        if (!IsValid(TestArrival)) return End(false);
        if (!TestArrival->bArrived) return;
        UE_LOG(LogTemp,Display,TEXT("SD travel remote ack stop=%d signature=%08x"),TestStep-3,TestArrival->Confirmed);
        TestArrival->SetLifeSpan(0.5f);
        TestArrival=nullptr;
    }
    if (TestStep==1)
    {
        // The capsule footprint crosses the unloaded edge of Field_1_1.
        if (LastResult!=ESDTravelResult::TimedOut ||
            !RequestTravel(TestCharacter,FVector(4790,3200,0),NAME_None,1,0.25f)) return End(false);
    }
    else if (TestStep==2)
    {
        if (LastResult!=ESDTravelResult::TimedOut || !RequestTravel(TestCharacter,Pit,NAME_None)) return End(false);
        CancelTravel(TestCharacter);
        if (LastResult!=ESDTravelResult::Cancelled) return End(false);
        const auto Before=Terrain->QueryCommittedGround(Pit);
        FSDStampRequest Cut;
        Cut.Source=FGuid::NewGuid();
        Cut.Position=Pit;
        if (Before.State!=ESDGroundState::Ready || Terrain->SubmitStamp(Cut).Result!=ESDResult::Queued ||
            !RequestTravel(TestCharacter,Pit,Before.Zone,Before.Revision+1)) return End(false);
    }
    else
    {
        const FVector Stops[]={Pit,FVector(1605,1605,0),Home,FVector(0,3200,0),FVector(3200,0,0),Pit};
        const int32 Index=TestStep-3;
        const FVector Actual=TestCharacter->GetActorLocation();
        const auto Ground=Terrain->QueryCommittedGround(Stops[Index]);
        const double Gap=Actual.Z-TestCharacter->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()-Ground.HeightCm;
        UE_LOG(LogTemp,Display,TEXT("SD travel stop=%d zone=%s rev=%lld height=%.1f gap=%.2f"),Index,*Ground.Zone.ToString(),Ground.Revision,Ground.HeightCm,Gap);
        if (LastResult!=ESDTravelResult::Arrived || Ground.State!=ESDGroundState::Ready ||
            FVector::Dist2D(Actual,Stops[Index])>1 || Gap<0 || Gap>8 ||
            (Index==0 && Ground.HeightCm>-85)) return End(false);
        if (Index+1==UE_ARRAY_COUNT(Stops))
        {
            PrefetchFor(TestCharacter,false);
            return End(true);
        }
        if (!RequestTravel(TestCharacter,Stops[Index+1],NAME_None)) return End(false);
    }
    ++TestStep;
}
