#include "SDRegionHost.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SDCookMesh.h"
#include "Async/Async.h"
#include "SDJournal.h"
#include "Engine/DemoNetDriver.h"
#include "SDDestructibleTerrain.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"
#include "CommitCoordinator.h"
#include "HAL/PlatformTime.h"
#include "ProfilingDebugging/ScopedTimers.h"
#include "Components/DynamicMeshComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Engine/World.h"
#include "SDWorldSubsystem.h"
#include "Stamp.h"
#include "SDAssets.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "NavigationSystem.h"
#include "Net/UnrealNetwork.h"
#include "Engine/OverlapResult.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

struct FSDPreparedMeshes
{
    TMap<int32,UE::Geometry::FDynamicMesh3> Tiles;
};

namespace
{
// Include the one-sample halo used to derive normals at shared edges.
bool TileChanged(const SD::FTileStore& Candidate,const SD::FTileStore& Prior,FIntPoint Base)
{
    for (int32 Y=-1; Y<=SD::Cells+1; ++Y)
        for (int32 X=-1; X<=SD::Cells+1; ++X)
        {
            const auto P=Base+FIntPoint(X,Y);
            if (Candidate.Read(P)!=Prior.Read(P)) return true;
        }
    return false;
}

void BuildTileGeometry(UE::Geometry::FDynamicMesh3& Mesh,const SD::FTileStore& Data,FIntPoint Offset)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(SD_BuildTileGeometry);
    Mesh.EnableAttributes();
    auto* UV=Mesh.Attributes()->PrimaryUV();
    auto* Normals=Mesh.Attributes()->PrimaryNormals();
    Mesh.EnableVertexNormals(FVector3f::UnitZ());
    constexpr int32 Row = SD::Cells + 1;
    for (int32 Y = 0; Y < Row; ++Y)
        for (int32 X = 0; X < Row; ++X)
        {
            const FIntPoint P = Offset + FIntPoint(X,Y);
            const int32 Id = Mesh.AppendVertex(FVector3d(X*SD::SpacingCm,Y*SD::SpacingCm,Data.Height(P)*0.1));
            const float DX = Data.Height(P-FIntPoint(1,0))-Data.Height(P+FIntPoint(1,0));
            const float DY = Data.Height(P-FIntPoint(0,1))-Data.Height(P+FIntPoint(0,1));
            const FVector3f Normal=FVector3f(DX,DY,500).GetSafeNormal();
            Mesh.SetVertexNormal(Id,Normal);
            Normals->AppendElement(Normal);
            UV->AppendElement(FVector2f((X+1.f)/66.f,(Y+1.f)/66.f));
        }

    for (int32 Y = 0; Y < SD::Cells; ++Y)
        for (int32 X = 0; X < SD::Cells; ++X)
        {
            const int32 I = Y*Row + X;
            const int32 A=Mesh.AppendTriangle(I, I+Row, I+Row+1);
            const int32 B=Mesh.AppendTriangle(I, I+Row+1, I+1);
            const UE::Geometry::FIndex3i TA(I,I+Row,I+Row+1),TB(I,I+Row+1,I+1);
            UV->SetTriangle(A,TA);
            UV->SetTriangle(B,TB);
            Normals->SetTriangle(A,TA);
            Normals->SetTriangle(B,TB);
        }
}

void SetActiveMesh(UDynamicMeshComponent* Mesh, bool bActive)
{
    Mesh->SetCanEverAffectNavigation(bActive);
    Mesh->SetVisibility(bActive);
    Mesh->SetCollisionEnabled(bActive ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
}

struct FDynamicMeshBackend final : SD::ISDGeometryBackend
{
    UDynamicMeshComponent* Old;
    UDynamicMeshComponent* Next;
    const SD::FTileStore& Data;
    FIntPoint Offset = FIntPoint::ZeroValue;
    UE::Geometry::FDynamicMesh3* Prepared=nullptr;
    bool bLaunchAsync = false;
    bool bPreCooked = false;
    double CookMs = 0;
    double SwapMs = 0;
    double CenterZ = 0;

    FDynamicMeshBackend(UDynamicMeshComponent* InOld, UDynamicMeshComponent* InNext, const SD::FTileStore& InData)
        : Old(InOld), Next(InNext), Data(InData) {}

    bool Prepare() override
    {
        if (!Next->IsRegistered())
            return false;
        auto* Spare=CastChecked<USDCookMesh>(Next);
        if (Spare->Waiting) return false;
        if (bPreCooked)
        {
            CookMs=Spare->ElapsedMs;
            return Spare->Ready;
        }
        UE::Geometry::FDynamicMesh3 Mesh;
        auto* Host = CastChecked<ASDRegionHost>(Next->GetOwner());
        const bool Materials = Host->MapManifest && !Host->MapManifest->Grounds.IsEmpty();
        if (Prepared) Mesh=MoveTemp(*Prepared);
        else BuildTileGeometry(Mesh,Data,Offset);
        if (Materials)
        {
            Mesh.Attributes()->EnableMaterialID();
            for (int32 Y=0;Y<SD::Cells;++Y)
                for (int32 X=0;X<SD::Cells;++X)
                {
                    const int32 A=2*(Y*SD::Cells+X), B=A+1;
                    const int32 Mat=Host->MaterialAt(Data,Offset+FIntPoint(X,Y));
                    const int32 Slot=Host->MapManifest->Grounds.IndexOfByPredicate(
                        [Mat](const USDGroundProfile* G){return G && G->MaterialId==Mat;});
                    Mesh.Attributes()->GetMaterialID()->SetValue(A,FMath::Max(0,Slot));
                    Mesh.Attributes()->GetMaterialID()->SetValue(B,FMath::Max(0,Slot));
                }
        }

        Next->bUseAsyncCooking = bLaunchAsync;
        Next->SetDeferredCollisionUpdatesEnabled(true, false);
        Next->SetComplexAsSimpleCollisionEnabled(true, false);
        Next->SetMesh(MoveTemp(Mesh));
        const double Start = FPlatformTime::Seconds();
        Spare->Started=Start;
        Spare->Ready=false;
        Spare->Waiting=bLaunchAsync;
        Next->UpdateCollision(false);
        CookMs = 1000*(FPlatformTime::Seconds()-Start);
        return true;
    }

    bool ActivateAndProbe() override
    {
        const double Start = FPlatformTime::Seconds();
        if (Old)
            SetActiveMesh(Old, false);
        SetActiveMesh(Next, true);
        SwapMs = 1000*(FPlatformTime::Seconds()-Start);
        if (!Next->IsPhysicsStateCreated() || !Next->IsCollisionEnabled())
            return false;

        const FIntPoint Probes[] = {{32,32}, {46,32}, {8,8}, {1,1}, {63,63}, {1,63}, {63,1}};
        for (FIntPoint P : Probes)
        {
            const FVector XY = Next->GetComponentLocation() + FVector(P.X*SD::SpacingCm, P.Y*SD::SpacingCm, 0);
            const FVector Ray(0,0,500+FMath::Abs(Data.Height(Offset+P)*0.1));
            FHitResult Hit;
            if (!Next->LineTraceComponent(Hit, XY+Ray, XY-Ray, FCollisionQueryParams::DefaultQueryParam) ||
                Hit.GetComponent() != Next || Hit.ImpactNormal.Z <= 0 ||
                FMath::Abs(Hit.ImpactPoint.Z-XY.Z-Data.Height(Offset+P)*0.1) > 1.0)
                return false;
            if (P == Probes[0])
                CenterZ = Hit.ImpactPoint.Z-XY.Z;
        }
        return true;
    }

    void Rollback() override
    {
        SetActiveMesh(Next, false);
        if (Old)
            SetActiveMesh(Old, true);
    }

    void Retire() override {} // Keep the disabled component as the next spare.
};

struct FGroup final : SD::ISDGeometryBackend
{
    TArray<FDynamicMeshBackend> Tiles;
    bool Prepare() override
    {
        for (auto& Tile : Tiles) if (!Tile.Prepare()) return false;
        return true;
    }
    bool ActivateAndProbe() override
    {
        for (auto& Tile : Tiles) if (!Tile.ActivateAndProbe()) return false;
        return true;
    }
    void Rollback() override { for (auto& Tile : Tiles) Tile.Rollback(); }
    void Retire() override { for (auto& Tile : Tiles) Tile.Retire(); }
};
}


ASDRegionHost::ASDRegionHost()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PrePhysics;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Origin")));
#if WITH_EDITORONLY_DATA
    Preview = CreateEditorOnlyDefaultSubobject<UStaticMeshComponent>(TEXT("TerrainPreview"));
    if (Preview)
    {
        static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
        Preview->SetupAttachment(RootComponent);
        Preview->SetStaticMesh(Plane.Object);
        Preview->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Preview->SetCanEverAffectNavigation(false);
        Preview->SetHiddenInGame(true);
        Preview->SetCastShadow(false);
        Preview->SetRelativeLocation(FVector(800,800,0));
        Preview->SetRelativeScale3D(FVector(16,16,1));
    }
#endif
}

ASDDestructibleTerrain::ASDDestructibleTerrain()
{
    ZoneId = NAME_None;
}

void ASDRegionHost::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
#if WITH_EDITORONLY_DATA
    if (Preview)
    {
        const double Size = FMath::Clamp(Side,1,2)*SD::TileCm;
        Preview->SetRelativeLocation(FVector(Size/2,Size/2,0));
        Preview->SetRelativeScale3D(FVector(Size/100,Size/100,1));
        Preview->SetMaterial(0,SurfaceMaterial);
    }
#endif
}

FVector ASDRegionHost::GetTerrainCenter() const
{
    const double Half = Side*SD::TileCm*0.5;
    return GetActorLocation()+FVector(Half,Half,0);
}

FSDTicket ASDRegionHost::CreateCrater(FVector WorldPosition, int32 RadiusCm, int32 DepthMm,
    int32 RimMm, ESDProtection Protection, int32 Strength)
{
    FSDTicket Failure;
    if (!HasAuthority()) { Failure.Result = ESDResult::Unauthorized; return Failure; }
    if (!bRegistered) { Failure.Result = ESDResult::Unloaded; return Failure; }
    if (WorldPosition.ContainsNaN()) return Failure;
    if (SampleGround(WorldPosition).State == ESDGroundState::Outside)
    {
        Failure.Result = ESDResult::Outside;
        return Failure;
    }
    FSDStampRequest Request;
    Request.Source = BrushSource;
    Request.Sequence = ++BrushSequence;
    Request.Position = WorldPosition;
    Request.RadiusCm = RadiusCm;
    Request.DepthMm = DepthMm;
    Request.RimMm = RimMm;
    Request.Protection = Protection;
    Request.Strength = Strength;
    return GetWorld()->GetSubsystem<USDWorldSubsystem>()->SubmitStamp(Request);
}

FBox2D ASDRegionHost::BoundsXY() const
{
    const FVector2D P(GetActorLocation());
    return FBox2D(P, P+FVector2D(1,1)*(Side*SD::TileCm));
}

FSDGroundHit ASDRegionHost::SampleGround(FVector Point) const
{
    FSDGroundHit Hit;
    const FVector P = Point-GetActorLocation();
    if (P.ContainsNaN() || P.X < 0 || P.Y < 0 || P.X >= Side*SD::TileCm || P.Y >= Side*SD::TileCm) return Hit;
    Hit.Zone = ZoneId;
    Hit.Revision = Revision;
    Hit.State = Revision ? ESDGroundState::Ready : ESDGroundState::Pending;
    if (!Revision) return Hit;
    Hit.TileKey=FIntPoint(int32(P.X/SD::TileCm),int32(P.Y/SD::TileCm));
    const int32 TileIndex=Hit.TileKey.Y*Side+Hit.TileKey.X;
    Hit.TileRevision=TileRevisions[TileIndex];
    Hit.ProxyRevision=ProxyRevisions[TileIndex];
    const auto Surface = Committed.Sample(P.X, P.Y);
    Hit.HeightCm = GetActorLocation().Z+Surface.HeightCm;
    Hit.Normal = Surface.Normal;
    Hit.MaterialId = MaterialAt(Committed,{FMath::FloorToInt32(P.X/SD::SpacingCm),FMath::FloorToInt32(P.Y/SD::SpacingCm)});
    return Hit;
}

void ASDRegionHost::BeginPlay()
{
    if (ZoneId.IsNone()) ZoneId = GetFName();
    BrushSource = FGuid::NewGuid();
    auto* State = GetWorld()->GetSubsystem<USDWorldSubsystem>();
    bool Valid = State && (Side == 1 || Side == 2) && GetActorQuat().IsIdentity() &&
        GetActorScale3D().Equals(FVector::OneVector);
    Manifest = FCrc::StrCrc32(*ZoneId.ToString(), Side);
    for (const auto& Zone : Zones)
    {
        Valid &= Zone.MinCm.X < Zone.MaxCm.X && Zone.MinCm.Y < Zone.MaxCm.Y &&
            Zone.Weight >= 0 && Zone.Weight <= 10000 && Zone.DownMm >= 0 && Zone.DownMm <= 1500 &&
            Zone.UpMm >= 0 && Zone.UpMm <= 350 && Zone.MaterialId >= 0 && Zone.MaterialId <= 255;
        Manifest = FCrc::MemCrc32(&Zone.MinCm, sizeof(FVector2D), Manifest);
        Manifest = FCrc::MemCrc32(&Zone.MaxCm, sizeof(FVector2D), Manifest);
        const int32 Fields[] = {int32(Zone.Protection), Zone.Weight, Zone.DownMm, Zone.UpMm, Zone.MaterialId};
        Manifest = FCrc::MemCrc32(Fields, sizeof(Fields), Manifest);
    }
    if (MapManifest && Valid)
    {
        const int32 N=Side*SD::Cells+1;
        Valid = MapManifest->ZoneId==ZoneId && MapManifest->Side==Side &&
            MapManifest->SpacingCm==SD::SpacingCm && MapManifest->Samples.Num()==N*N;
        auto Heights=MakeShared<TArray<int32>,ESPMode::ThreadSafe>();
        for (const auto& Sample:MapManifest->Samples)
        {
            Valid &= FMath::Abs(int64(Sample.HeightMm))<=10000000;
            Heights->Add(Sample.HeightMm);
        }
        BaseHeights=Heights;
        Manifest=FCrc::MemCrc32(&MapManifest->BaseHash,sizeof(int64),Manifest);
    }
    if (!Valid || !State->RegisterRegion(this))
    {
        UE_LOG(LogTemp, Error, TEXT("SD invalid or overlapping region %s"), *GetName());
        SetActorTickEnabled(false);
        Super::BeginPlay();
        return;
    }
    bRegistered = true;
#if !UE_SERVER
    if (!FeedbackClass.IsNull() && GetNetMode()!=NM_DedicatedServer && FApp::CanEverRender() &&
        !FParse::Param(FCommandLine::Get(),TEXT("SDNoDust")))
    {
        if (auto* Feedback=FeedbackClass.LoadSynchronous(); Feedback && !Feedback->IsChildOf<ASDRegionHost>())
        {
            TActorIterator<AActor> Existing(GetWorld(),Feedback);
            if (!Existing) GetWorld()->SpawnActor<AActor>(Feedback,FTransform::Identity);
        }
    }
#endif
    if (FParse::Param(FCommandLine::Get(), TEXT("SDAsyncCook"))) bAsyncCooking=true;
    bM0 = GetWorld()->GetMapName().EndsWith(TEXT("SD_M0"));
    DemoSource = FGuid::NewGuid();
    if (bInteractiveDemo)
        if (auto* PC = GetWorld()->GetFirstPlayerController())
        {
            PC->SetShowMouseCursor(true);
            PC->SetInputMode(FInputModeGameAndUI());
        }
    for (int32 I = 0; I < Side*Side; ++I)
        for (auto* Pool : {&Active, &Staging})
        {
            // CharacterMovement replicates the component used as its movement base.
            // Allocate both slots with deterministic names, independent of actor load order.
            const FName SlotName(*FString::Printf(TEXT("SDGround_%d_%d"),I,Pool==&Active ? 0 : 1));
            auto* Mesh = NewObject<USDCookMesh>(this,SlotName);
            Mesh->SetNetAddressable();
            Pool->Add(Mesh);
            Mesh->SetupAttachment(RootComponent);
            Mesh->SetRelativeLocation(FVector(I%Side*SD::TileCm, I/Side*SD::TileCm, 0));
            Mesh->SetCollisionProfileName(TEXT("BlockAll"));
            SetActiveMesh(Mesh, false);
            if (SurfaceMaterial) Mesh->SetMaterial(0, SurfaceMaterial);
            if (MapManifest)
                for (int32 Slot=0; Slot<MapManifest->Grounds.Num(); ++Slot)
                    if (auto* G=MapManifest->Grounds[Slot].Get())
                    {
                        auto* Mat=G->SurfaceMaterial.LoadSynchronous();
                        Mesh->SetMaterial(Slot,Mat ? Mat : SurfaceMaterial.Get());
                    }
            Mesh->RegisterComponent();
        }
    Super::BeginPlay();
}

void ASDRegionHost::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ASDRegionHost, Directory);
}


bool ASDRegionHost::Install(SD::FTileStore&& Candidate, int64 NewRevision, FSDPreparedMeshes* Prepared)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(SD_Install);
    Candidate.Base=BaseHeights;
    Candidate.Stride=Side*SD::Cells+1;
    auto* State = GetWorld()->GetSubsystem<USDWorldSubsystem>();
    const SD::FTicket Ticket{State->GetEpoch(), Generation, FPlatformTime::Seconds()+5};
    FGroup Group;
    TArray<int32> Dirty;
    for (int32 I = 0; I < Side*Side; ++I)
    {
        if (bUsePrepared ? !CookingTiles.Contains(I) :
            Prepared ? !Prepared->Tiles.Contains(I) :
            Revision && !TileChanged(Candidate,Committed,FIntPoint(I%Side,I/Side)*SD::Cells)) continue;
        Dirty.Add(I);
        auto& Tile = Group.Tiles.Emplace_GetRef(Revision ? Active[I].Get() : nullptr, Staging[I].Get(), Candidate);
        Tile.Offset = FIntPoint(I%Side,I/Side)*SD::Cells;
        Tile.bPreCooked=bUsePrepared;
        if (Prepared) Tile.Prepared=Prepared->Tiles.Find(I);
    }
    if (Revision && HasAuthority() && bAsyncCooking && !bUsePrepared)
    {
        for (auto& Tile:Group.Tiles) Tile.bLaunchAsync=true;
        if (!Group.Prepare()) return false;
        CookEpoch=Ticket.Epoch;
        CookGeneration=Generation;
        BaseRevision=Revision;
        CookDeadline=Ticket.Deadline;
        Cooking=MoveTemp(Candidate);
        CookingTiles=MoveTemp(Dirty);
        return true;
    }
    if (!SD::TryCommit(Ticket, [&]()
        { return State->GetEpoch() == Ticket.Epoch && Generation == Ticket.Generation; }, Group))
        return false;

    double Cook = 0, Switch = 0;
    for (auto& Tile : Group.Tiles) { Cook += Tile.CookMs; Switch += Tile.SwapMs; }
    Publish(MoveTemp(Candidate),NewRevision,Dirty,Cook,Switch,true);
    return true;
}

void ASDRegionHost::Publish(SD::FTileStore&& Candidate,int64 NewRevision,const TArray<int32>& Dirty,double Cook,double Switch,bool Notify)
{
    auto* State=GetWorld()->GetSubsystem<USDWorldSubsystem>();
    for (int32 I : Dirty) Swap(Active[I], Staging[I]);
    for (int32 I:Dirty)
        FNavigationSystem::UpdateComponentData(*Active[I]);
    for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
    {
        const FVector Pos=It->GetActorLocation();
        if (!BoundsXY().IsInsideOrOn(FVector2D(Pos))) continue;
        if (auto* Movement=It->GetCharacterMovement()) Movement->bForceNextFloorCheck=true;
    }
    // Track local page and geometry invalidations separately. Edge-only cooks do not write the page.
    if (!Revision)
    {
        TileRevisions.Init(NewRevision,Side*Side);
        ProxyRevisions.Init(NewRevision,Side*Side);
    }
    for (int32 I:Dirty)
    {
        const FIntPoint Key(I%Side,I/Side);
        const auto& T=Candidate.Tiles.FindChecked(Key);
        if (!Revision || FMemory::Memcmp(Committed.Tiles.FindChecked(Key).Z,T.Z,sizeof(T.Z)))
            TileRevisions[I]=NewRevision;
        ProxyRevisions[I]=NewRevision;
    }
    Committed = MoveTemp(Candidate);
    const bool bFirstInstall = Revision == 0;
    Revision = NewRevision;
    if (GetNetMode()!=NM_DedicatedServer && FApp::CanEverRender())
        for (int32 I:Dirty) UpdateSurface(I);
    if (HasAuthority())
    {
        Snapshot.Encode(Committed, Side, Manifest, Revision);
        State->Snapshots.Add(ZoneId, Snapshot.Bytes);
        Directory.Publish(Snapshot,State->GetEpoch(),Manifest,Revision);
        if (auto* Journal = GetWorld()->GetSubsystem<USDJournal>())
            Journal->Commit(TEXT("Terrain_")+ZoneId.ToString(),Snapshot.Bytes);
        ForceNetUpdate();
    }
    const double Half = Side*SD::TileCm*0.5;
    const FVector Center = GetActorLocation()+FVector(Half,Half,0);
    TArray<FOverlapResult> Bodies;
    FCollisionObjectQueryParams Objects(ECC_PhysicsBody);
    GetWorld()->OverlapMultiByObjectType(Bodies, Center, FQuat::Identity, Objects,
        FCollisionShape::MakeBox(FVector(Half,Half,200)));
    for (const auto& Body : Bodies)
        if (auto* Component = Body.GetComponent()) Component->WakeAllRigidBodies();
    UE_LOG(LogTemp, Display, TEXT("SD %s rev=%lld center=%.2fcm cook=%.3fms swap=%.3fms tiles=%d hash=%08x"),
        bM0 ? TEXT("M0") : *ZoneId.ToString(), Revision, Committed.Sample(Half,Half).HeightCm, Cook, Switch, Dirty.Num(), FCrc::MemCrc32(Snapshot.Bytes.GetData(),Snapshot.Bytes.Num()-4));
    // Shipping builds can suppress logs. Emit a receipt only for an explicit M0 probe.
    if (bM0 && Revision==2 && FParse::Param(FCommandLine::Get(),TEXT("SDExitAfterProbe")))
    {
        const FString Result=FString::Printf(TEXT("rev=%lld center=%.2fcm cook=%.3fms swap=%.3fms tiles=%d hash=%08x"),
            Revision,Committed.Sample(Half,Half).HeightCm,Cook,Switch,Dirty.Num(),
            FCrc::MemCrc32(Snapshot.Bytes.GetData(),Snapshot.Bytes.Num()-4));
        FFileHelper::SaveStringToFile(Result,*(FPaths::ProjectSavedDir()/TEXT("SDM0.txt")));
    }
    if (auto* Demo = GetWorld()->GetDemoNetDriver(); Demo && Demo->IsFastForwarding()) return;
    if (!Notify) return;
    if (bFirstInstall) OnTerrainReady(Revision);
    else OnTerrainDeformed(Revision);
}

SD::FStamp ASDRegionHost::MakeStamp(const FSDStampRequest& R) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(SD_Stamp);
    const FVector P = R.Position-GetActorLocation();
    SD::FStamp Stamp;
    Stamp.CenterCm = {FMath::RoundToInt32(P.X), FMath::RoundToInt32(P.Y)};
    Stamp.RadiusCm = R.RadiusCm;
    Stamp.DepthMm = R.DepthMm;
    Stamp.RimMm = R.RimMm;
    Stamp.Weight = R.Strength*100;
    Stamp.Protection = SD::EProtection(R.Protection);
    Stamp.Tool=SD::EBrush(R.Tool);
    Stamp.TargetMm=R.TargetHeightMm;
    for (const FVector& Point:R.Path)
    {
        const FVector Local=Point-GetActorLocation();
        Stamp.PathCm.Add({FMath::RoundToInt32(Local.X),FMath::RoundToInt32(Local.Y)});
    }
    // Copy all rule data on the game thread. The worker only owns values.
    TArray<FSDGroundSample> Samples;
    if (MapManifest) Samples=MapManifest->Samples;
    TArray<FVector> Occupied;
    for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
    {
        const auto Pos=It->GetActorLocation()-GetActorLocation();
        const auto* Capsule=It->GetCapsuleComponent();
        if (Capsule && FMath::Abs(Pos.Z-Capsule->GetScaledCapsuleHalfHeight()-Committed.Sample(Pos.X,Pos.Y).HeightCm)<40)
            Occupied.Add(FVector(Pos.X,Pos.Y,Capsule->GetScaledCapsuleRadius()+36));
    }
    Stamp.RuleAt = [Samples=MoveTemp(Samples),Areas=Zones,Occupied=MoveTemp(Occupied),N=Side*SD::Cells+1](FIntPoint Sample)
    {
        SD::FRule Rule;
        if (!Sample.X || !Sample.Y) Rule.Mode = SD::EProtection::NoDig;
        for (const FVector& C:Occupied)
            if (FVector2D::DistSquared(FVector2D(C),FVector2D(Sample*SD::SpacingCm))<C.Z*C.Z)
                Rule.Up=0;
        if (!Samples.IsEmpty())
        {
            for (int32 Y=FMath::Max(0,Sample.Y-1); Y<=Sample.Y; ++Y)
                for (int32 X=FMath::Max(0,Sample.X-1); X<=Sample.X; ++X)
                {
                    const auto& G=Samples[Y*N+X];
                    Rule.Mode=FMath::Max(Rule.Mode,SD::EProtection(G.Protection));
                    Rule.Weight=FMath::Min(Rule.Weight,G.Weight);
                    Rule.Down=FMath::Min(Rule.Down,G.DownMm);
                    Rule.Up=FMath::Min(Rule.Up,G.UpMm);
                }
        }
        for (const auto& Z : Areas)
            if (FBox2D(Z.MinCm,Z.MaxCm).IsInsideOrOn(FVector2D(Sample*SD::SpacingCm)))
            {
                Rule.Mode = FMath::Max(Rule.Mode, SD::EProtection(Z.Protection));
                Rule.Weight = FMath::Min(Rule.Weight, Z.Weight);
                Rule.Down = FMath::Min(Rule.Down, Z.DownMm);
                Rule.Up = FMath::Min(Rule.Up, Z.UpMm);
            }
        return Rule;
    };
    return Stamp;
}

int32 ASDRegionHost::PlanStamp(const FSDStampRequest& R,SD::FTileStore& Out,int32 Scale) const
{
    auto Stamp=MakeStamp(R);
    Stamp.MaxScale=Scale;
    Out=Committed;
    return SD::ApplyStamp(Out,Stamp);
}

ESDResult ASDRegionHost::Apply(const FSDStampRequest& R)
{
    // A zone boundary is fixed. Adjacent zones still share a single slope factor and swap.
    FBox2D Footprint(ForceInit);
    Footprint+=FVector2D(R.Position);
    for (const auto& P:R.Path) Footprint+=FVector2D(P);
    Footprint=Footprint.ExpandBy(R.RadiusCm);
    struct FMember
    {
        ASDRegionHost* Host;
        SD::FTileStore Next;
        TArray<int32> Dirty;
        int64 Rev;
        uint64 Load;
        int32 Scale;
    };
    TArray<FMember> Members;
    int32 Common=8;
    for (TActorIterator<ASDRegionHost> It(GetWorld()); It; ++It)
    {
        auto* H=*It;
        if (!H->bRegistered || !H->BoundsXY().Intersect(Footprint)) continue;
        if (!H->Revision || !H->CookingTiles.IsEmpty()) return ESDResult::Busy;
        auto& M=Members.AddDefaulted_GetRef();
        M.Host=H;
        M.Rev=H->Revision;
        M.Load=H->Generation;
        M.Scale=H->PlanStamp(R,M.Next,Common);
        if (M.Scale<0) return ESDResult::Invalid;
        Common=FMath::Min(Common,M.Scale);
    }
    if (!Common || Members.IsEmpty()) return ESDResult::NoChange;
    FGroup Group;
    for (auto& M:Members)
    {
        auto* H=M.Host;
        if (M.Scale!=Common && H->PlanStamp(R,M.Next,Common)!=Common) return ESDResult::BackendFailed;
        for (int32 I=0; I<H->Side*H->Side; ++I)
        {
            const auto Offset=FIntPoint(I%H->Side,I/H->Side)*SD::Cells;
            bool Changed=false;
            for (int32 Y=-1; !Changed && Y<=SD::Cells+1; ++Y)
                for (int32 X=-1; X<=SD::Cells+1; ++X)
                {
                    auto Point=Offset+FIntPoint(X,Y);
                    if (M.Next.Read(Point)!=H->Committed.Read(Point)) { Changed=true; break; }
                }
            if (!Changed) continue;
            if (Members.Num()==1)
                return Install(MoveTemp(M.Next),Revision+1) ? ESDResult::Committed : ESDResult::BackendFailed;
            M.Dirty.Add(I);
            auto& Tile=Group.Tiles.Emplace_GetRef(H->Active[I].Get(),H->Staging[I].Get(),M.Next);
            Tile.Offset=Offset;
        }
    }
    if (Group.Tiles.IsEmpty()) return ESDResult::NoChange;
    auto* State=GetWorld()->GetSubsystem<USDWorldSubsystem>();
    SD::FTicket Ticket{State->GetEpoch(),Generation,FPlatformTime::Seconds()+5};
    if (!SD::TryCommit(Ticket,[&]{
        for (const auto& M:Members)
            if (!IsValid(M.Host) || M.Rev!=M.Host->Revision || M.Load!=M.Host->Generation) return false;
        return Ticket.Epoch==State->GetEpoch();
    },Group)) return ESDResult::BackendFailed;
    for (auto& M:Members)
        if (!M.Dirty.IsEmpty())
        {
            double Cook=0,SwapTime=0;
            for (const auto& Tile:Group.Tiles)
                if (Tile.Next->GetOwner()==M.Host) { Cook+=Tile.CookMs; SwapTime+=Tile.SwapMs; }
            M.Host->Publish(MoveTemp(M.Next),M.Rev+1,M.Dirty,Cook,SwapTime,false);
        }
    for (auto& M:Members)
        if (IsValid(M.Host) && !M.Dirty.IsEmpty()) M.Host->OnTerrainDeformed(M.Rev+1);
    return ESDResult::Committed;
}

bool ASDRegionHost::CanPlan(const FSDStampRequest& R) const
{
    if (!bRegistered || !bAsyncCooking || !R.Path.IsEmpty() || !CanWrite()) return false;
    const FVector2D Center(R.Position),Extent(R.RadiusCm,R.RadiusCm);
    const FBox2D Box=BoundsXY();
    return Box.IsInside(Center-Extent) && Box.IsInside(Center+Extent);
}

// Copy the inputs while the accepted request is at the head of the queue.
// Collision installation and completion events still happen in PrePhysics.
void ASDRegionHost::KickPlan(const FSDStampRequest& Resolved)
{
    if (!CanPlan(Resolved)) return;
    FScopedDurationTimer Timer(TerrainSeconds);
    FSDCommand C;
    if (GetWorld()->GetSubsystem<USDWorldSubsystem>()->Take(this,C)) StartPlan(MoveTemp(C));
}

void ASDRegionHost::StartPlan(FSDCommand&& C)
{
    auto* State=GetWorld()->GetSubsystem<USDWorldSubsystem>();
    CookGeneration=Generation;
    CookEpoch=State->GetEpoch();
    BaseRevision=Revision;
    InFlight=MoveTemp(C);
    Planning=Async(EAsyncExecution::ThreadPool,[Input=Committed,Stamp=MakeStamp(InFlight.Request),Count=Side]()
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(SD_Plan);
        FPlanned P;
        P.Data=Input;
        if (SD::ApplyStamp(P.Data,Stamp)<0) P.Result=ESDResult::Invalid;
        else for (const auto& Pair:P.Data.Tiles)
            if (FMemory::Memcmp(Pair.Value.Z,Input.Tiles.FindChecked(Pair.Key).Z,sizeof(Pair.Value.Z)))
            { P.Result=ESDResult::Committed; break; }
        if (P.Result==ESDResult::Committed)
        {
            P.Meshes=MakeShared<FSDPreparedMeshes>();
            for (int32 I=0;I<Count*Count;++I)
            {
                const FIntPoint Offset=FIntPoint(I%Count,I/Count)*SD::Cells;
                if (TileChanged(P.Data,Input,Offset))
                    BuildTileGeometry(P.Meshes->Tiles.Add(I),P.Data,Offset);
            }
        }
        return P;
    });
}

void ASDRegionHost::Tick(float DeltaSeconds)
{
    FScopedDurationTimer Timer(TerrainSeconds);
    Super::Tick(DeltaSeconds);
    auto* State = GetWorld()->GetSubsystem<USDWorldSubsystem>();
    if (!State || !bRegistered) return;
    if (!HasAuthority() || GetWorld()->IsPlayingReplay())
    {
        const bool Replay = GetWorld()->IsPlayingReplay();
        int64 Base = Replay ? 0 : Revision;
        if (Directory.bChanged)
        {
            Directory.bChanged = false;
            if (Replay) { ++Generation; ServerEpoch.Invalidate(); Directory.BaseRev=0; }
#if !UE_BUILD_SHIPPING
            if (!Replay && bInteractiveDemo && !Revision &&
                (bRecoveryProbe || FParse::Param(FCommandLine::Get(),TEXT("SDRepairTest"))))
            {
                // Keep the initial baseline unavailable across partial fragment deliveries.
                // Only the player-owned repair RPC can install the first revision in this test.
                Directory.BaseRev = FMath::Max<int64>(1,Directory.Latest()-1);
                bRecoveryProbe = true;
            }
#endif
            if (Directory.Assemble(Snapshot,ServerEpoch,Manifest,Base)) bReceived = true;
#if !UE_BUILD_SHIPPING
            if (bReceived && !Replay && Directory.BaseRev>0 && bInteractiveDemo)
            {
                UE_LOG(LogTemp,Display,TEXT("SD delta %s base=%lld target=%lld"),*ZoneId.ToString(),Directory.BaseRev,Directory.Latest());
            }
#endif
        }
        if (!Replay && !bReceived && (!Revision || Directory.Latest()>Revision))
        {
            const double Now = FPlatformTime::Seconds();
            if (!RecoveryAt) RecoveryAt = Now+0.25;
            if (auto* PC = GetWorld()->GetFirstPlayerController())
                if (auto* Channel = PC->FindComponentByClass<USDRepairChannel>())
                {
                    if (Channel->Take(this,ServerEpoch,Snapshot)) bReceived = true;
                    else if (Now>=RecoveryAt) Channel->Request(this,ServerEpoch);
                }
        }
        if (!bReceived) return;
        RecoveryAt = 0;
        int64 Next = Base;
        SD::FTileStore Candidate;
        if (!Snapshot.Decode(Candidate,Side,Manifest,Next) || Install(MoveTemp(Candidate),Next))
            bReceived = false;
        return;
    }
    const bool Test = FParse::Param(FCommandLine::Get(), TEXT("SDExitAfterProbe"));
    if (!Revision)
    {
        SD::FTileStore Candidate;
        int64 Next = 0;
        if (!State->Snapshots.Contains(ZoneId))
        {
            if (auto* Journal = GetWorld()->GetSubsystem<USDJournal>())
            {
                TArray<uint8> SavedBytes;
                if (!Journal->Read(TEXT("Terrain_")+ZoneId.ToString(),SavedBytes))
                {
                    State->UnregisterRegion(this);
                    bRegistered = false;
                    return;
                }
                if (!SavedBytes.IsEmpty()) State->Snapshots.Add(ZoneId,MoveTemp(SavedBytes));
            }
        }
        if (auto* Saved = State->Snapshots.Find(ZoneId))
        {
            Snapshot.Bytes = *Saved;
            if (!Snapshot.Decode(Candidate,Side,Manifest,Next))
            {
                UE_LOG(LogTemp, Error, TEXT("SD rejected incompatible snapshot"));
                State->UnregisterRegion(this);
                bRegistered = false;
                return;
            }
        }
        else
        {
            Next = 1;
            for (int32 I=0; I<Side*Side; ++I) Candidate.Tiles.Add({I%Side,I/Side});
        }
        if (!Install(MoveTemp(Candidate),Next))
        {
            State->UnregisterRegion(this);
            bRegistered = false;
            UE_LOG(LogTemp, Error, TEXT("SD initialization failed"));
            if (Test) FPlatformMisc::RequestExitWithStatus(false,1);
        }
        return;
    }
    if (Planning.IsValid())
    {
        if (!Planning.IsReady()) return;
        auto Plan=Planning.Get();
        Planning={};
        ESDResult Outcome=Plan.Result;
        if (BaseRevision!=Revision || CookGeneration!=Generation || CookEpoch!=State->GetEpoch())
            Outcome=ESDResult::Unloaded;
        else if (Outcome==ESDResult::Committed && !Install(MoveTemp(Plan.Data),Revision+1,Plan.Meshes.Get()))
            Outcome=ESDResult::BackendFailed;
        if (!CookingTiles.IsEmpty()) return;
        auto C=MoveTemp(InFlight);
        C.Ticket.Result=Outcome;
        State->Finish(C,Outcome,Revision);
        if (IsValid(this) && bRegistered) OnImpactResolved(C.Ticket,C.Request);
        if (Test && bM0) FPlatformMisc::RequestExitWithStatus(false,Outcome==ESDResult::Committed ? 0 : 1);
        return;
    }
    if (!CookingTiles.IsEmpty())
    {
        bool Complete=true, Good=Generation==CookGeneration && State->GetEpoch()==CookEpoch && Revision==BaseRevision;
        for (int32 I:CookingTiles)
        {
            const auto* Spare=CastChecked<USDCookMesh>(Staging[I]);
            Complete &= !Spare->Waiting;
            Good &= Spare->Ready;
        }
        if (!Complete && FPlatformTime::Seconds()<CookDeadline) return;
        bUsePrepared=true;
        const bool Ok=Good && Complete && FPlatformTime::Seconds()<CookDeadline && Install(MoveTemp(Cooking),Revision+1);
        bUsePrepared=false;
        CookingTiles.Reset();
        Cooking={};
        auto C=MoveTemp(InFlight);
        C.Ticket.Result=Ok ? ESDResult::Committed : ESDResult::BackendFailed;
        State->Finish(C,C.Ticket.Result,Revision);
        if (IsValid(this) && bRegistered) OnImpactResolved(C.Ticket,C.Request);
        if (Test && bM0) FPlatformMisc::RequestExitWithStatus(false,Ok ? 0 : 1);
        return;
    }
    if (bM0 || bInteractiveDemo) RunDemo(State);
    FSDCommand C;
    if (State->Take(this,C))
    {
        if (CanPlan(C.Request))
        {
            StartPlan(MoveTemp(C));
            return;
        }
        const auto Result = Apply(C.Request);
        if (!CookingTiles.IsEmpty()) { InFlight=MoveTemp(C); return; }
        C.Ticket.Result = Result;
        State->Finish(C,Result,Revision);
        if (IsValid(this) && bRegistered) OnImpactResolved(C.Ticket,C.Request);
        if (Test && bM0) FPlatformMisc::RequestExitWithStatus(false, Result == ESDResult::Committed ? 0 : 1);
    }
}

void ASDRegionHost::RunDemo(USDWorldSubsystem* State)
{
    FSDImpactRequest Request;
    Request.Source = DemoSource;
    Request.Sequence = DemoSequence;
    const double Half = Side*SD::TileCm*0.5;
    Request.Position = GetActorLocation()+FVector(Half,Half,0);
    if (bInteractiveDemo && FParse::Param(FCommandLine::Get(), TEXT("SDNetTest")) && DemoSequence == 1 &&
        GetWorld()->GetNumPlayerControllers() > 0)
    {
        if (JoinedAt < 0) JoinedAt = GetWorld()->GetTimeSeconds();
        if (GetWorld()->GetTimeSeconds()-JoinedAt < 3) return;
        if (State->SubmitImpact(Request).Result == ESDResult::Queued) ++DemoSequence;
        return;
    }
    if (bInteractiveDemo && FParse::Param(FCommandLine::Get(), TEXT("SDProofTest")))
    {
        auto Verify = [](bool Ok)
        {
            if (!Ok) FPlatformMisc::RequestExitWithStatus(false,1);
            return Ok;
        };
        if (DemoSequence < 2)
        {
            if (!Verify(State->SubmitImpact(Request).Result == ESDResult::Queued &&
                State->SubmitImpact(Request).Result == ESDResult::Duplicate)) return;
            ++DemoSequence;
            return;
        }
        if (DemoSequence == 2)
        {
            if (!Verify(Revision == 3 && SampleGround(Request.Position).HeightCm == -126.0)) return;
            int32 Checks = 0;
            for (double X : {-350.,-25.,-0.1,0.,0.1,25.,350.})
                for (double Y : {-26.7,0.,11.3})
                {
                    const FVector P = Request.Position+FVector(X,Y,0);
                    const auto Query = State->QueryCommittedGround(P);
                    FHitResult Hit;
                    const FVector Ray(0,0,400);
                    if (!Verify(GetWorld()->LineTraceSingleByChannel(Hit,P+Ray,P-Ray,ECC_Visibility) &&
                        Hit.GetActor() == this && FMath::Abs(Query.HeightCm-Hit.ImpactPoint.Z) <= 1)) return;
                    ++Checks;
                }
            UE_LOG(LogTemp,Display,TEXT("SD proof rays=%d duplicate=ok"),Checks);
            Request.Position.X += 900;
            if (!Verify(CreateCrater(Request.Position).Result == ESDResult::Queued)) return;
            ++DemoSequence;
            return;
        }
        if (!Verify(Revision == 4)) return;
        if (++DemoSequence > 5 && GetWorld()->GetTimeSeconds() > 1.5)
            FPlatformMisc::RequestExitWithStatus(false,0);
        return;
    }
    if (DemoSequence || Revision != 1)
    {
        auto* PC = GetWorld()->GetFirstPlayerController();
        if (!bInteractiveDemo || !PC || !PC->WasInputKeyJustPressed(EKeys::LeftMouseButton)) return;
        FHitResult Hit;
        if (!PC->GetHitResultUnderCursor(ECC_Visibility,true,Hit) || Hit.GetActor()!=this) return;
        Request.Position = Hit.ImpactPoint;
    }
    if (CreateCrater(Request.Position).Result == ESDResult::Queued) ++DemoSequence;
}

void ASDRegionHost::EndPlay(const EEndPlayReason::Type Reason)
{
    ++Generation;
    if (Planning.IsValid() || !CookingTiles.IsEmpty())
    {
        Planning={};
        CookingTiles.Reset();
        if (auto* State=GetWorld()->GetSubsystem<USDWorldSubsystem>()) State->Finish(InFlight,ESDResult::Unloaded,Revision);
    }
    if (bRegistered)
        if (auto* State = GetWorld()->GetSubsystem<USDWorldSubsystem>()) State->UnregisterRegion(this);
    bRegistered = false;
    for (auto* Pool : {&Active,&Staging})
    {
        for (auto& Mesh : *Pool) if (Mesh) Mesh->DestroyComponent();
        Pool->Reset();
    }
    Revision = 0;
    ServerEpoch.Invalidate();
    bReceived = false;
    Directory.bChanged = !Directory.Items.IsEmpty();
    Committed.Tiles.Reset();
    PageData.Reset();
    SurfacePages.Reset();
    Super::EndPlay(Reason);
}
