#include "SDWall.h"
#include "SDJournal.h"
#include "SDAssets.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "PhysicsEngine/BodySetup.h"
#include "SDDestructibleComponent.h"
#include "SDDestructibleBuilding.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/StaticMesh.h"
#include "SupportGraph.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"

ASDWall::ASDWall()
{
    bReplicates = true;
    SetReplicateMovement(true);
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PrePhysics;
    GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
}

ASDDestructibleBuilding::ASDDestructibleBuilding()
{
    PartId = NAME_None;
    SetCanBeDamaged(true);
    Destruction = CreateDefaultSubobject<USDDestructibleComponent>(TEXT("Destruction"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    GetStaticMeshComponent()->SetStaticMesh(Cube.Object);
}

bool ASDWall::BindDefinition()
{
    if (!StructureDefinition) return true;
    const auto* Part = StructureDefinition->Parts.FindByPredicate(
        [this](const FSDPartDefinition& Entry){ return Entry.PartId == PartId; });
    if (!Part || !Part->Guid.IsValid()) return false;
    auto* Intact = Part->IntactProxy.LoadSynchronous();
    auto* Ruin = Part->RuinProxy.LoadSynchronous();
    if (!Intact || !Ruin) return false;
    if (!bFallen) GetStaticMeshComponent()->SetStaticMesh(Intact);
    RubbleMesh = Ruin;
    LocalProbes = Part->LocalProbes;
    bFoundation = Part->bFoundation;
    RequiredWeight = Part->RequiredWeight;
    if (HasAuthority())
    {
        Links.Reset();
        for (const auto& Support : Part->Supports)
        {
            auto& Link = Links.AddDefaulted_GetRef();
            Link.From = Support.Key;
            Link.Weight = Support.Value;
        }
        Links.Sort([](const FSDLink& A,const FSDLink& B){ return A.From.LexicalLess(B.From); });
    }
    if (GetNetMode()!=NM_DedicatedServer && !Part->Collection.IsNull())
    {
        FractureCollection = Cast<UGeometryCollection>(Part->Collection.LoadSynchronous());
        ClusterIndex = Part->ClusterIndex;
    }
    Topology = FCrc::StrCrc32(*Part->Guid.ToString());
    return true;
}

void ASDWall::StartFractureVisual()
{
    if (!FractureCollection || FractureVisual || ClusterIndex<0 ||
        ClusterIndex>=FractureCollection->NumElements(TEXT("Transform")) || FractureStrain <= 0) return;
    FractureVisual = NewObject<UGeometryCollectionComponent>(this);
    FractureVisual->SetRestCollection(FractureCollection);
    FractureVisual->SetWorldTransform(GetActorTransform());
    FractureVisual->SetCanEverAffectNavigation(false);
    FractureVisual->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
    FractureVisual->SetCollisionResponseToAllChannels(ECR_Ignore);
    FractureVisual->SetCollisionResponseToChannel(ECC_WorldStatic,ECR_Block);
    FractureVisual->SetEnableDamageFromCollision(true);
    FractureVisual->RegisterComponent();
    FractureVisual->SetSimulatePhysics(true);
    FractureVisual->ApplyExternalStrain(ClusterIndex,GetActorLocation(),0.f,0,1.f,FractureStrain);
    GetStaticMeshComponent()->SetVisibility(false);
}

void ASDWall::BeginPlay()
{
    if (PartId.IsNone()) PartId = GetFName();
    if (!BindDefinition())
    {
        UE_LOG(LogTemp,Error,TEXT("SD invalid structure part %s"),*PartId.ToString());
        Super::BeginPlay();
        SetActorTickEnabled(false);
        return;
    }
    Topology = FCrc::StrCrc32(*GetPathNameSafe(GetStaticMeshComponent()->GetStaticMesh()),Topology);
    Topology = FCrc::MemCrc32(&RequiredWeight,sizeof(RequiredWeight),Topology);
    Topology = FCrc::MemCrc32(&RequiredContacts,sizeof(RequiredContacts),Topology);
    Topology = FCrc::MemCrc32(&MaxGapCm,sizeof(MaxGapCm),Topology);
    for (const auto& Probe : LocalProbes) Topology = FCrc::StrCrc32(*Probe.ToString(),Topology);
    Topology = FCrc::StrCrc32(*GetPathNameSafe(RubbleMesh.Get()),Topology);
    Topology = FCrc::StrCrc32(*GetActorTransform().ToString(),Topology);
    for (const FSDLink& Edge : Links)
    {
        Topology = FCrc::StrCrc32(*Edge.From.ToString(),Topology);
        Topology = FCrc::MemCrc32(&Edge.Weight,sizeof(Edge.Weight),Topology);
        Topology = FCrc::MemCrc32(&Edge.Strength,sizeof(Edge.Strength),Topology);
    }
    Super::BeginPlay();
    if (HasAuthority())
    {
        bSaveEnabled = Restore();
        if (!bSaveEnabled)
        {
            UE_LOG(LogTemp,Error,TEXT("SD rejected incompatible structure %s"),*PartId.ToString());
            SetActorTickEnabled(false);
            return;
        }
        if (!StructureRevision) StructureRevision = 1;
    }
    if (HasAuthority() && !bFallen)
    {
        SetReplicateMovement(true);
        if (auto* State = GetWorld()->GetSubsystem<USDWorldSubsystem>())
            State->OnCommitted.AddDynamic(this, &ASDWall::OnGround);
    }
    else SetActorTickEnabled(bAwaitingGround || (HasAuthority() && !bSettled));
}

void ASDWall::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ASDWall,bFallen);
    DOREPLIFETIME(ASDWall,Links);
    DOREPLIFETIME(ASDWall,bSettled);
    DOREPLIFETIME(ASDWall,RestPose);
    DOREPLIFETIME(ASDWall,StructureRevision);
    DOREPLIFETIME(ASDWall,bPendingCollapse);
    DOREPLIFETIME(ASDWall,RequiredGround);
}

void ASDWall::OnGround(FSDTicket Ticket, FSDStampRequest R, int64)
{
    if (bFallen) return;
    bDirty=true;
    if (R.ImpulseNs<=0 || R.Tool!=ESDBrush::Crater) return;
    // Only directly exposed parts can receive a share. Unsupported neighbours fall by gravity.
    const auto Exposure=[&](ASDWall* Part)
    {
        const auto& B=Part->GetStaticMeshComponent()->Bounds;
        const FVector Near=B.GetBox().GetClosestPointTo(R.Position);
        const double Falloff=1.0-FVector::Distance(Near,R.Position)/R.RadiusCm;
        if (Falloff<=0 || Part->bFallen) return 0.0;
        FHitResult Hit;
        const FVector Origin=R.Position+FVector(0,0,5);
        if (GetWorld()->LineTraceSingleByChannel(Hit,Origin,B.Origin,ECC_Visibility) && Hit.GetActor()!=Part) return 0.0;
        return Falloff*FMath::Max(1.0,B.BoxExtent.Z*FMath::Max(B.BoxExtent.X,B.BoxExtent.Y));
    };
    const double Own=Exposure(this);
    if (Own<=0) return;
    double Total=0;
    for (TActorIterator<ASDWall> It(GetWorld()); It; ++It) Total+=Exposure(*It);
    if (Total<=0) return;
    const FBox Bounds=GetStaticMeshComponent()->Bounds.GetBox();
    const FVector Direction=(Bounds.GetCenter()-R.Position).GetSafeNormal();
    const double Budget=FMath::Min(R.ImpulseNs*Own/Total,4.0*FMath::Max(1.f,MassKg));
    PendingPush=Direction*Budget;
    PushPoint=Bounds.GetClosestPointTo(R.Position);
    PushWindow=FGuid(R.Source.A,R.Source.B,R.Source.C^uint32(Ticket.Id),R.Source.D^uint32(R.Sequence));
}

bool ASDWall::DamageLink(FName From, int32 Amount, FGuid DamageWindow)
{
    if (!HasAuthority() || bFallen || Amount <= 0 || !DamageWindow.IsValid() || Consumed.Num() >= 16384 || Consumed.Contains(DamageWindow))
        return false;
    for (auto& Link : Links)
        if (Link.From == From && Link.Strength > 0)
        {
            Link.Strength = FMath::Max(0,Link.Strength-Amount);
            Consumed.Add(DamageWindow);
            bDirty = true;
            ++StructureRevision;
            ForceNetUpdate();
            Checkpoint();
            return true;
        }
    return false;
}

bool ASDWall::Evaluate()
{
    auto* State = GetWorld()->GetSubsystem<USDWorldSubsystem>();
    if (!State) return false;
    TArray<ASDWall*> Walls;
    for (TActorIterator<ASDWall> It(GetWorld()); It; ++It)
        if (!It->bFallen) Walls.Add(*It);
    Walls.Sort([](const ASDWall& A, const ASDWall& B){ return A.PartId.LexicalLess(B.PartId); });
    TMap<FName,int32> Index;
    TArray<SD::FSupportPart> Parts;
    for (auto* Wall : Walls)
    {
        if (Wall->PartId.IsNone() && !Wall->HasActorBegunPlay()) return false;
        if (Wall->PartId.IsNone() || Index.Contains(Wall->PartId)) return false;
        Index.Add(Wall->PartId,Parts.AddDefaulted());
    }
    for (int32 I=0; I<Walls.Num(); ++I)
    {
        const ASDWall* Wall = Walls[I];
        auto& Part = Parts[I];
        Part.Required = Wall->RequiredWeight;
        if (Wall->bFoundation)
        {
            int32 Contacts = 0;
            const UStaticMesh* Mesh = Wall->GetStaticMeshComponent()->GetStaticMesh();
            if (!Mesh) return false;
            const auto Bounds = Mesh->GetBounds();
            const int32 Count = Wall->LocalProbes.IsEmpty() ? 4 : Wall->LocalProbes.Num();
            for (int32 J=0; J<Count; ++J)
            {
                const FVector Probe = Wall->LocalProbes.IsEmpty()
                    ? Bounds.Origin + Bounds.BoxExtent*FVector((J&1) ? .65 : -.65,(J&2) ? .65 : -.65,-1)
                    : Wall->LocalProbes[J];
                const FVector P = Wall->GetActorTransform().TransformPosition(Probe);
                auto Hit = State->QueryCommittedGround(P);
                if (Hit.State != ESDGroundState::Ready) return false;
                if (P.Z-Hit.HeightCm <= Wall->MaxGapCm) ++Contacts;
            }
            Part.Anchored = Contacts >= FMath::Clamp(Wall->RequiredContacts,1,Count);
        }
        for (const auto& Link : Wall->Links)
            if (const int32* From = Index.Find(Link.From))
                if (*From != I) Part.Inputs.Add({*From,Link.Weight,Link.Strength});
    }
    const auto Live = SD::ResolveSupports(Parts);
    const double Now = GetWorld()->GetTimeSeconds();
    for (int32 I=0; I<Walls.Num(); ++I)
    {
        auto* Wall = Walls[I];
        Wall->bDirty = false;
        if (Live[I])
        {
            Wall->Due=-1;
            Wall->PushWindow.Invalidate();
        }
        else if (Wall->Due < 0) Wall->Due = Now+FMath::Max(0.f,Wall->DelaySeconds);
    }
    return true;
}

void ASDWall::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!HasAuthority())
    {
        if (bAwaitingGround && GroundReady())
        {
            bAwaitingGround = false;
            SetActorTickEnabled(false);
            OnRep_Fallen();
            if (bDeferredMotion && !bSettled) Super::OnRep_ReplicatedMovement();
            bDeferredMotion = false;
        }
        return;
    }
    const double Now = GetWorld()->GetTimeSeconds();
#if !UE_BUILD_SHIPPING
    // Dedicated integration fixture. Real games never receive synthetic damage.
    if (!bFallen && GetNetMode()==NM_DedicatedServer && GetWorld()->GetNumPlayerControllers()>=2 &&
        PartId==TEXT("Wall") && FParse::Param(FCommandLine::Get(),TEXT("SDNetStructureTest")))
    {
        if (Collapse()) ApplyDetachedImpulse(FVector(200,0,0),GetActorLocation(),FGuid::NewGuid());
        return;
    }
#endif
    if (bFallen)
    {
        if (bSettled) return;
        auto* Mesh = GetStaticMeshComponent();
        if (!Mesh->IsSimulatingPhysics()) return;
        if (Mesh->GetPhysicsLinearVelocity().SizeSquared() > 1 ||
            Mesh->GetPhysicsAngularVelocityInRadians().SizeSquared() > 0.0004) StillSince = -1;
        else if (StillSince < 0) StillSince = Now;
        else if (Now-StillSince >= FMath::Max(0.1f,RestSeconds))
        {
            RestPose = GetActorTransform();
            bSettled = true;
            ++StructureRevision;
            OnRep_Fallen();
            SetReplicateMovement(false);
            ForceNetUpdate();
            SetActorTickEnabled(false);
            Checkpoint();
        }
        if (Now-LastSave >= 0.5) Checkpoint();
        return;
    }
    if ((bDirty || (Due >= 0 && Now >= Due)) && !Evaluate()) return;
    if (bWasPending != (Due >= 0))
    {
        bWasPending = Due >= 0;
        bPendingCollapse = bWasPending;
        ++StructureRevision;
        Checkpoint();
        ForceNetUpdate();
        if (bWasPending) OnSupportLost(float(FMath::Max(0.0,Due-Now)));
        else OnSupportRestored();
    }
    if (IsValid(this) && Due >= 0 && Now >= Due) Collapse();
}

bool ASDWall::Collapse()
{
    auto* Mesh = GetStaticMeshComponent();
    if (!HasAuthority() || bFallen || !Mesh || !Mesh->GetStaticMesh() ||
        Mesh->Mobility != EComponentMobility::Movable || !Mesh->IsRegistered()) return false;
    CaptureGround();
    bFallen = true;
    bPendingCollapse = false;
    ++StructureRevision;
    Due = -1;
    for (TActorIterator<ASDWall> It(GetWorld()); It; ++It)
        if (!It->bFallen) It->bDirty = true;
    OnRep_Fallen();
    if (PushWindow.IsValid())
    {
        const FGuid Window=PushWindow;
        PushWindow.Invalidate();
        ApplyDetachedImpulse(PendingPush,PushPoint,Window);
    }
    ForceNetUpdate();
    UE_LOG(LogTemp,Display,TEXT("SD collapsed %s"),*PartId.ToString());
    Checkpoint();
    return true;
}

void ASDWall::CaptureGround()
{
    auto* State = GetWorld()->GetSubsystem<USDWorldSubsystem>();
    if (!State) return;
    RequiredGround.Reset();
    TMap<FName,ASDWall*> ById;
    for (TActorIterator<ASDWall> It(GetWorld()); It; ++It) ById.Add(It->PartId,*It);
    TArray<ASDWall*> Work = {this};
    TSet<ASDWall*> Seen;
    while (!Work.IsEmpty())
    {
        auto* Part = Work.Pop();
        if (Seen.Contains(Part)) continue;
        Seen.Add(Part);
        for (const auto& Edge : Part->Links)
            if (auto** Other = ById.Find(Edge.From)) Work.Add(*Other);
        if (Part!=this && !Part->bFoundation) continue;
        if (Part->bFallen)
        {
            for (const auto& Ref : Part->RequiredGround)
                if (!RequiredGround.ContainsByPredicate([&](const FSDGroundVersion& V){return V.Zone==Ref.Zone;}))
                    RequiredGround.Add(Ref);
            continue;
        }
        const UStaticMesh* Asset = Part->GetStaticMeshComponent()->GetStaticMesh();
        if (!Asset) continue;
        const auto Bounds = Asset->GetBounds();
        const int32 Count = Part->LocalProbes.IsEmpty() ? 4 : Part->LocalProbes.Num();
        for (int32 J=0; J<Count; ++J)
        {
            const FVector Probe = Part->LocalProbes.IsEmpty()
                ? Bounds.Origin + Bounds.BoxExtent*FVector((J&1) ? .65 : -.65,(J&2) ? .65 : -.65,-1)
                : Part->LocalProbes[J];
            const FVector P = Part->GetActorTransform().TransformPosition(Probe);
            const auto Hit = State->QueryCommittedGround(P);
            if (Hit.State!=ESDGroundState::Ready) continue;
            if (auto* Prior = RequiredGround.FindByPredicate([&](const FSDGroundVersion& V){return V.Zone==Hit.Zone;}))
                Prior->Revision = FMath::Max(Prior->Revision,Hit.Revision);
            else
            {
                auto& Ref = RequiredGround.AddDefaulted_GetRef();
                Ref.Zone = Hit.Zone;
                Ref.Revision = Hit.Revision;
                Ref.Probe = P;
            }
        }
    }
}

bool ASDWall::GroundReady() const
{
    if (HasAuthority() || RequiredGround.IsEmpty()) return true;
    auto* State = GetWorld()->GetSubsystem<USDWorldSubsystem>();
    if (!State) return false;
    for (const auto& Ref : RequiredGround)
    {
        const auto Hit = State->QueryCommittedGround(Ref.Probe);
        if (Hit.State!=ESDGroundState::Ready || Hit.Zone!=Ref.Zone || Hit.Revision<Ref.Revision) return false;
    }
    return true;
}

void ASDWall::OnRep_ReplicatedMovement()
{
    if (bSettled) return;
    if (bFallen && !GroundReady())
    {
        bDeferredMotion = bAwaitingGround = true;
        SetActorTickEnabled(true);
        return;
    }
    Super::OnRep_ReplicatedMovement();
}

void ASDWall::OnRep_Fallen()
{
    if (bFallen && !GroundReady())
    {
        bAwaitingGround = true;
        SetActorTickEnabled(true);
        return;
    }
    auto* Mesh = GetStaticMeshComponent();
    if (bSettled)
    {
        if (FractureVisual)
        {
            FractureVisual->DestroyComponent();
            FractureVisual = nullptr;
        }
        Mesh->SetVisibility(true);
        Mesh->SetSimulatePhysics(false);
        SetActorTransform(RestPose,false,nullptr,ETeleportType::TeleportPhysics);
        if (RubbleMesh && RubbleMesh->GetBodySetup() && RubbleMesh->GetBodySetup()->AggGeom.GetElementCount() > 0)
            Mesh->SetStaticMesh(RubbleMesh);
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));
        Mesh->SetCanEverAffectNavigation(true);
        const FVector P = RestPose.GetLocation();
        const FRotator R = RestPose.Rotator();
        const int32 Pose[] = {FMath::RoundToInt32(P.X),FMath::RoundToInt32(P.Y),FMath::RoundToInt32(P.Z),
            FMath::RoundToInt32(R.Pitch),FMath::RoundToInt32(R.Yaw),FMath::RoundToInt32(R.Roll)};
        UE_LOG(LogTemp,Display,TEXT("SD rubble %s hash=%08x"),*PartId.ToString(),FCrc::MemCrc32(Pose,sizeof(Pose)));
        return;
    }
    if (!bFallen || bSimStarted) return;
    bSimStarted = true;
    Mesh->SetCollisionProfileName(TEXT("PhysicsActor"));
    Mesh->SetMassOverrideInKg(NAME_None,FMath::Max(1.f,MassKg),true);
    Mesh->SetSimulatePhysics(bFallen);
    if (bFallen)
    {
        Mesh->WakeAllRigidBodies();
        if (HasActorBegunPlay() && !GetWorld()->IsPlayingReplay() && (!HasAuthority() || bSaveEnabled))
        {
            StartFractureVisual();
            OnCollapseStarted();
        }
    }
}

bool ASDWall::ApplyDetachedImpulse(FVector ImpulseNs, FVector PointCm, FGuid DamageWindow)
{
    auto* Mesh = GetStaticMeshComponent();
    if (!HasAuthority() || !bFallen || bSettled || !Mesh->IsSimulatingPhysics() ||
        !DamageWindow.IsValid() || Impulses.Contains(DamageWindow) || Impulses.Num() >= 16384 ||
        ImpulseNs.ContainsNaN() || PointCm.ContainsNaN() || ImpulseNs.IsNearlyZero() ||
        ImpulseNs.SizeSquared()>1.e16 || !Mesh->Bounds.GetBox().ExpandBy(10).IsInsideOrOn(PointCm)) return false;
    Impulses.Add(DamageWindow);
    Mesh->AddImpulseAtLocation(ImpulseNs*100.0,PointCm);
    StillSince = -1;
    ++StructureRevision;
    ForceNetUpdate();
    return true;
}

void ASDWall::Checkpoint()
{
    if (!HasAuthority() || !bSaveEnabled) return;
    auto* Journal = GetWorld()->GetSubsystem<USDJournal>();
    if (!Journal) return;
    LastSave = GetWorld()->GetTimeSeconds();
    TArray<uint8> Bytes;
    FMemoryWriter Out(Bytes);
    uint32 Schema = 0x01574453;
    int32 Count = Links.Num();
    double Remaining = Due < 0 ? -1 : FMath::Max(0.,Due-LastSave);
    FTransform Pose = GetActorTransform();
    FVector Linear = FVector::ZeroVector, Angular = FVector::ZeroVector;
    if (bFallen && !bSettled)
    {
        Linear = GetStaticMeshComponent()->GetPhysicsLinearVelocity();
        Angular = GetStaticMeshComponent()->GetPhysicsAngularVelocityInRadians();
    }
    const auto* Component = FindComponentByClass<USDDestructibleComponent>();
    float HP = Component ? Component->Health : -1.f;
    Out << Schema << Topology << StructureRevision << HP << Remaining << bFallen << bSettled << Pose << Linear << Angular << Count;
    for (auto& Edge : Links) Out << Edge.Strength;
    for (auto* Windows : {&Consumed,&Impulses})
    {
        Count = Windows->Num();
        Out << Count;
        for (FGuid Id : *Windows) Out << Id;
    }
    Out << PendingPush << PushPoint << PushWindow;
    Journal->Commit(TEXT("Part_")+PartId.ToString(),Bytes);
}

bool ASDWall::Restore()
{
    auto* Journal = GetWorld()->GetSubsystem<USDJournal>();
    if (!Journal) return true;
    TArray<uint8> Bytes;
    if (!Journal->Read(TEXT("Part_")+PartId.ToString(),Bytes)) return false;
    if (Bytes.IsEmpty()) return true;
    FMemoryReader In(Bytes);
    uint32 Schema = 0, Expected = 0;
    int32 Count = 0;
    int64 Rev = 0;
    double Remaining = 0;
    bool Fallen = false, Settled = false;
    FTransform Pose = FTransform::Identity;
    FVector Linear = FVector::ZeroVector, Angular = FVector::ZeroVector;
    float HP = 0;
    In << Schema << Expected << Rev << HP << Remaining << Fallen << Settled << Pose << Linear << Angular << Count;
    if (In.IsError() || Schema != 0x01574453 || Expected != Topology || Rev < 1 || Count != Links.Num() ||
        !FMath::IsFinite(HP) || !FMath::IsFinite(Remaining) || !Pose.IsValid() || Linear.ContainsNaN() ||
        Angular.ContainsNaN() || (Settled && !Fallen)) return false;
    auto Loaded = Links;
    for (auto& Edge : Loaded)
    {
        In << Edge.Strength;
        if (Edge.Strength < 0 || Edge.Strength > 1000) return false;
    }
    TSet<FGuid> DamageIds, ImpulseIds;
    for (auto* Windows : {&DamageIds,&ImpulseIds})
    {
        In << Count;
        if (In.IsError() || Count < 0 || Count > 16384) return false;
        for (int32 I=0; I<Count; ++I)
        {
            FGuid Id;
            In << Id;
            if (In.IsError() || !Id.IsValid() || Windows->Contains(Id)) return false;
            Windows->Add(Id);
        }
    }
    // Older checkpoints have no pending impact.
    if (!In.IsError() && !In.AtEnd()) In << PendingPush << PushPoint << PushWindow;
    if (In.IsError() || !In.AtEnd() || PendingPush.ContainsNaN() || PushPoint.ContainsNaN()) return false;
    if (auto* Component = FindComponentByClass<USDDestructibleComponent>())
    {
        if (HP < 0 || HP > FMath::Max(1.f,Component->MaxHealth)) return false;
        Component->Health = HP;
    }
    Links = MoveTemp(Loaded);
    Consumed = MoveTemp(DamageIds);
    Impulses = MoveTemp(ImpulseIds);
    StructureRevision = Rev;
    bFallen = Fallen;
    bSettled = Settled;
    bPendingCollapse = bWasPending = !Fallen && Remaining >= 0;
    Due = bPendingCollapse ? GetWorld()->GetTimeSeconds()+Remaining : -1;
    if (Fallen)
    {
        RestPose = Pose;
        SetActorTransform(Pose,false,nullptr,ETeleportType::TeleportPhysics);
        OnRep_Fallen();
        SetReplicateMovement(!Settled);
        if (!Settled)
        {
            GetStaticMeshComponent()->SetPhysicsLinearVelocity(Linear);
            GetStaticMeshComponent()->SetPhysicsAngularVelocityInRadians(Angular);
        }
    }
    UE_LOG(LogTemp,Display,TEXT("SD restored part %s revision=%lld fallen=%d settled=%d"),*PartId.ToString(),Rev,Fallen?1:0,Settled?1:0);
    return true;
}

void ASDWall::EndPlay(const EEndPlayReason::Type Reason)
{
    if (auto* State = GetWorld()->GetSubsystem<USDWorldSubsystem>())
        State->OnCommitted.RemoveDynamic(this,&ASDWall::OnGround);
    Checkpoint();
    bSaveEnabled = false;
    Super::EndPlay(Reason);
}
