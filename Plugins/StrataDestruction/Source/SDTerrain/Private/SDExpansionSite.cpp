#include "SDExpansionSite.h"
#include "Chaos/HeightField.h"
#include "SDJournal.h"
#include "EngineUtils.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/MeshNormals.h"
#include "Engine/AssetManager.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "Generators/MarchingCubes.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Physics/PhysicsInterfaceCore.h"
#include "Physics/Experimental/PhysInterface_Chaos.h"
#include "PhysicsEngine/BodyInstance.h"
#include "UObject/ConstructorHelpers.h"
#if !UE_SERVER
#include "GeometryCache.h"
#include "GeometryCacheComponent.h"
#endif
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace SDExpansion
{
using namespace UE::Geometry;
using EMode = ESDExpansionBackend;
constexpr int32 Row = 33;
constexpr int32 Samples = Row*Row;
constexpr int32 Step = 25;
constexpr double Size = (Row-1)*Step;

bool Protected(int32 X, int32 Y)
{
    return X <= 0 || Y <= 0 || X >= Row-1 || Y >= Row-1 || (Y == 22 && X < 19);
}

// One shared array spans all four bricks. Transport uses old depths only.
bool Transport(TArray<int32>& Layer, double Degrees)
{
    const int32 Threshold = FMath::RoundToInt(10.0*Step*FMath::Tan(FMath::DegreesToRadians(Degrees)));
    TArray<int32> Next = Layer;
    bool Moved = false;
    for (int32 Y=1; Y<Row-1; ++Y)
    for (int32 X=1; X<Row-1; ++X)
    {
        const int32 I = Y*Row+X;
        if (!Layer[I] || Protected(X,Y)) continue;
        int32 Remaining = Layer[I];
        for (int32 J : {I-1,I+1,I-Row,I+Row})
        {
            if (Protected(J%Row,J/Row)) continue;
            const int32 Drop = Layer[I]-Layer[J]+(J/Row-Y)*50;
            const int32 Flow = FMath::Min(Remaining,(Drop-Threshold)/8);
            if (Flow <= 0) continue;
            Remaining -= Flow;
            Next[I] -= Flow;
            Next[J] += Flow;
            Moved = true;
        }
    }
    Layer = MoveTemp(Next);
    return Moved;
}

double Field(const FSDExpansionState& State, FVector P)
{
    // Half-step offset prevents coincident zero-valued marching corners.
    double Value = P.Z;
    if (P.X <= 0 || P.Y <= 0 || P.X >= Size || P.Y >= Size || P.Z <= -375) return Value;
    for (const FVector4& B : State.Cuts)
        Value = FMath::Max(Value,B.W-FVector::Distance(P,FVector(B.X,B.Y,B.Z)));
    return Value;
}

void Extract(const FSDExpansionState& State, FVector Base, FDynamicMesh3& Mesh)
{
    FMarchingCubes MC;
    MC.bParallelCompute = false;
    MC.Bounds = FAxisAlignedBox3d(Base+FVector(0,0,-387.5),Base+FVector(399,399,36.5));
    MC.CubeSize = Step;
    MC.Implicit = [&](FVector P) { return Field(State,P); };
    MC.Generate();
    for (const FVector& V : MC.Vertices) Mesh.AppendVertex(V-Base);
    for (auto Tri : MC.Triangles)
    {
        const FVector A=MC.Vertices[Tri.A], B=MC.Vertices[Tri.B], C=MC.Vertices[Tri.C];
        const FVector N=FVector::CrossProduct(B-A,C-A).GetSafeNormal();
        const FVector P=(A+B+C)/3;
        if (Field(State,P+N)>Field(State,P-N)) Swap(Tri.B,Tri.C);
        Mesh.AppendTriangle(Tri.A,Tri.B,Tri.C);
    }
}

double Elevation(const FSDExpansionState& State, int32 X, int32 Y)
{
    if (State.Backend == EMode::LooseLayer)
        return (Row-1-Y)*5.0 + State.Layer[Y*Row+X]*0.1;
    if (State.Backend == EMode::Landslide)
    {
        const double D = FMath::Abs(X-16)*Step;
        const double Ridge = FMath::Max(0.0,160.0-D*0.8);
        return Ridge*FMath::Clamp((State.Stage-1)*12.0-Y,0.0,4.0)/4;
    }
    if (!X || !Y || X==Row-1 || Y==Row-1) return 0;
    double Z=0;
    for (const FVector4& B : State.Cuts)
    {
        const double R2=B.W*B.W-FMath::Square(X*Step-B.X)-FMath::Square(Y*Step-B.Y);
        if (R2<=0) continue;
        const double DZ=FMath::Sqrt(R2);
        if (B.Z+DZ>=Z) Z=FMath::Min(Z,B.Z-DZ);
    }
    return Z;
}

void Grid(const FSDExpansionState& State, FDynamicMesh3& Mesh,TArray<Chaos::FReal>& Heights)
{
    for (int32 Y=0; Y<Row; ++Y)
    for (int32 X=0; X<Row; ++X)
    {
        const double Z=Elevation(State,X,Y);
        Heights.Add(Z);
        const int32 I=Mesh.AppendVertex(FVector(X*Step,Y*Step,Z));
        if (X && Y)
        {
            Mesh.AppendTriangle(I-Row-1,I-1,I);
            Mesh.AppendTriangle(I-Row-1,I,I-Row);
        }
    }
}

// Replace a single staged shape under the physics write lock. SetGeometry also
// updates the scene acceleration structure. Never edit a shape used by Landscape.
bool SetHeightField(UDynamicMeshComponent* Component, TArray<Chaos::FReal> Heights)
{
    FBodyInstance* Body=Component->GetBodyInstance();
    if (!Body || !Body->IsValidBodyInstance()) return false;
    // The real-valued constructor normalizes by range. Avoid 0/0 on flat ground.
    if (!Heights.ContainsByPredicate([](double H){return H!=0;})) Heights.Last()=0.0001;
    Chaos::FImplicitObjectPtr Shape=MakeImplicitObjectPtr<Chaos::FHeightField>(
        MoveTemp(Heights),TArray<uint8>{0},Row,Row,Chaos::FVec3(Step,Step,1));
    bool Installed=false;
    FPhysicsCommand::ExecuteWrite(Body->GetPhysicsActorHandle(),[&](const FPhysicsActorHandle&)
    {
        TArray<FPhysicsShapeHandle> Shapes;
        Body->GetAllShapes_AssumesLocked(Shapes);
        if (Shapes.Num()!=1) return;
        FPhysicsInterface::SetGeometry(Shapes[0],MoveTemp(Shape));
        Installed=true;
    });
    return Installed;
}

bool Valid(const FSDExpansionState& S)
{
    if (S.Backend>EMode::ChaosHeightField || S.Stage<0 || S.Stage>4 ||
        !FMath::IsFinite(S.Elapsed) || S.Elapsed<0 || S.Cuts.Num()>128 ||
        S.Layer.Num()!=(S.Backend==EMode::LooseLayer?Samples:0)) return false;
    for (const auto& C : S.Cuts)
        if (C.ContainsNaN() || C.W<25 || C.W>300 || C.X<0 || C.Y<0 || C.X>Size || C.Y>Size || FMath::Abs(C.Z)>375) return false;
    int64 Total=0;
    for (int32 H : S.Layer)
    {
        if (H<0) return false;
        Total+=H;
    }
    return Total<=1000000;
}
void Archive(FArchive& Ar,FSDExpansionState& S)
{
    uint32 Magic=0x01584553;
    Ar << Magic;
    if (Magic!=0x01584553) { Ar.SetError(); return; }
    Ar << S.Backend << S.Revision << S.Stage << S.Elapsed << S.Cuts << S.Layer << S.Struck;
}
}

bool FSDExpansionState::NetSerialize(FArchive& Ar, UPackageMap*, bool& bSuccess)
{
    // A revision is one replication property. Native per-element deltas can deliver the
    // terminal stage before a lost update to an otherwise unchanged layer sample.
    FSDExpansionState Incoming;
    auto& Data=Ar.IsLoading() ? Incoming : *this;
    bSuccess=false;
    if (Ar.IsSaving() && !SDExpansion::Valid(Data)) { Ar.SetError(); return true; }
    Ar << Data.Backend << Data.Revision << Data.Stage << Data.Elapsed;
    uint32 Count=Data.Cuts.Num();
    Ar.SerializeInt(Count,129);
    if (Ar.IsLoading()) Data.Cuts.SetNum(Count);
    for (auto& Cut:Data.Cuts) Ar << Cut;
    if (Data.Backend==ESDExpansionBackend::LooseLayer)
    {
        if (Ar.IsLoading()) Data.Layer.SetNumZeroed(SDExpansion::Samples);
        for (int32& H:Data.Layer)
        {
            uint8 Present=H>0;
            Ar.SerializeBits(&Present,1);
            if (Present) Ar.SerializeBits(&H,20);
        }
    }
    // Struck is the authority's once-only damage ledger and stays in the save archive.
    auto Checksum=[](const FSDExpansionState& State)
    {
        return FCrc::MemCrc32(State.Layer.GetData(),State.Layer.Num()*sizeof(int32),
            FCrc::MemCrc32(State.Cuts.GetData(),State.Cuts.Num()*sizeof(FVector4),State.Stage ^ State.Revision));
    };
    uint32 Expected=Ar.IsSaving() ? Checksum(Data) : 0;
    Ar << Expected;
    if (Ar.IsError() || !SDExpansion::Valid(Data) || Expected!=Checksum(Data))
    {
        Ar.SetError();
        return true;
    }
    if (Ar.IsLoading()) *this=MoveTemp(Incoming);
    bSuccess=true;
    return true;
}

ASDExpansionSite::ASDExpansionSite()
{
    bReplicates=true;
    PrimaryActorTick.bCanEverTick=true;
    PrimaryActorTick.TickGroup=TG_PrePhysics;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Site")));
    Boulder=CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FallbackBoulder"));
    Boulder->SetupAttachment(RootComponent);
    Boulder->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Boulder->SetVisibility(false);
    Boulder->SetRelativeScale3D(FVector(1.6,1.4,1.35));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Rock(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    if (Rock.Succeeded()) Boulder->SetStaticMesh(Rock.Object);
#if WITH_EDITORONLY_DATA
    auto* Preview=CreateEditorOnlyDefaultSubobject<UStaticMeshComponent>(TEXT("Footprint"));
    if (Preview)
    {
        static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
        Preview->SetupAttachment(RootComponent);
        Preview->SetStaticMesh(Cube.Object);
        Preview->SetRelativeLocation(FVector(400,400,-5));
        Preview->SetRelativeScale3D(FVector(8,8,0.1));
        Preview->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Preview->SetHiddenInGame(true);
    }
#endif
}

void ASDExpansionSite::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ASDExpansionSite,Site);
    DOREPLIFETIME(ASDExpansionSite,StartTime);
}

void ASDExpansionSite::BeginPlay()
{
    Super::BeginPlay();
    if (HasAuthority())
    {
        FSDExpansionState Initial;
        TArray<uint8> Bytes;
        auto* Journal=GetWorld()->GetSubsystem<USDJournal>();
        if (Journal && !Journal->Read(TEXT("Expansion_")+GetPathName(),Bytes)) return;
        if (Bytes.Num())
        {
            FMemoryReader Reader(Bytes);
            SDExpansion::Archive(Reader,Initial);
            if (Reader.IsError() || !Reader.AtEnd() || Initial.Revision<=0 || Initial.Revision>=MAX_int32 ||
                !SDExpansion::Valid(Initial) || Initial.Backend!=Backend)
            {
                UE_LOG(LogTemp,Error,TEXT("SD Expansion incompatible save %s"),*GetName());
                return;
            }
            StartTime=Clock()-Initial.Elapsed;
            Site.Revision=Initial.Revision-1;
            if (Publish(Initial))
            {
                bDemoPending=bAutoDemo && Initial.Revision==1;
                UE_LOG(LogTemp,Display,TEXT("SD Expansion recovered %s rev=%d"),*GetName(),Applied);
            }
            return;
        }
        Initial.Backend=Backend;
        if (Backend==ESDExpansionBackend::LooseLayer) Initial.Layer.Init(0,SDExpansion::Samples);
        bDemoPending=Publish(MoveTemp(Initial)) && bAutoDemo;
    }
    else OnRep_Site();
}

void ASDExpansionSite::Persist() const
{
    if (!HasAuthority() || Applied<=0) return;
    if (auto* Journal=GetWorld()->GetSubsystem<USDJournal>())
    {
        FSDExpansionState Value=CaptureState();
        TArray<uint8> Bytes;
        FMemoryWriter Writer(Bytes);
        SDExpansion::Archive(Writer,Value);
        if (!Writer.IsError()) Journal->Commit(TEXT("Expansion_")+GetPathName(),Bytes);
    }
}

void ASDExpansionSite::EndPlay(const EEndPlayReason::Type Reason)
{
    if (Backend==ESDExpansionBackend::Landslide && Site.Stage>0 && Site.Stage<4) Persist();
    Super::EndPlay(Reason);
}

double ASDExpansionSite::Clock() const
{
    const auto* Game=GetWorld()->GetGameState();
    return Game ? Game->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
}

void ASDExpansionSite::OnRep_Site()
{
    if (Site.Revision>Applied && HasActorBegunPlay() && InstallSite(Site))
    {
        Backend=Site.Backend;
        Applied=Site.Revision;
        OnSitePublished(Applied,Site.Stage);
    }
}

bool ASDExpansionSite::Publish(FSDExpansionState Next)
{
    if (!HasAuthority() || bPublishing || !SDExpansion::Valid(Next)) return false;
    TGuardValue<bool> Guard(bPublishing,true);
    Next.Revision=Site.Revision+1;
    if (!InstallSite(Next)) return false;
    Site=MoveTemp(Next);
    Applied=Site.Revision;
    Persist();
    ForceNetUpdate();
    OnSitePublished(Applied,Site.Stage);
    return true;
}

bool ASDExpansionSite::InstallSite(const FSDExpansionState& Next)
{
    using namespace SDExpansion;
    if (!Valid(Next) || !GetActorQuat().IsIdentity() || !GetActorScale3D().Equals(FVector::OneVector))
        return false;
    const bool Volume=Next.Backend==EMode::LocalSDF;
    const int32 Count=Volume?4:1;
    TArray<TObjectPtr<UDynamicMeshComponent>> New;
    New.SetNum(Count);
    auto Abort=[&]()
    {
        for (UDynamicMeshComponent* Mesh : New) if (Mesh) Mesh->DestroyComponent();
        return false;
    };
    const bool Incremental=Volume && HasAuthority() && Bricks.Num()==Count &&
        Next.Cuts.Num()>Site.Cuts.Num() &&
        (Site.Cuts.IsEmpty() || !FMemory::Memcmp(Next.Cuts.GetData(),Site.Cuts.GetData(),Site.Cuts.Num()*sizeof(FVector4)));
    for (int32 I=0; I<Count; ++I)
    {
        const FVector Base((I%2)*400,(I/2)*400,0);
        if (Incremental)
        {
            bool Dirty=false;
            for (int32 J=Site.Cuts.Num(); J<Next.Cuts.Num(); ++J)
            {
                const auto& C=Next.Cuts[J];
                // Include one ghost cell for interpolation on shared faces.
                if (FMath::Abs(C.X-Base.X-200)<=225+C.W && FMath::Abs(C.Y-Base.Y-200)<=225+C.W)
                    Dirty=true;
            }
            if (!Dirty) continue;
        }
        UE::Geometry::FDynamicMesh3 Mesh;
        TArray<Chaos::FReal> Heights;
        if (Volume) Extract(Next,Base,Mesh);
        else Grid(Next,Mesh,Heights);
        if (!Mesh.TriangleCount()) return Abort();
        UE::Geometry::FMeshNormals::QuickComputeVertexNormals(Mesh);
        auto* Part=NewObject<UDynamicMeshComponent>(this);
        New[I]=Part;
        Part->SetupAttachment(RootComponent);
        Part->SetRelativeLocation(Base);
        Part->SetVisibility(false);
        Part->SetCanEverAffectNavigation(false);
        Part->SetCollisionProfileName(TEXT("BlockAll"));
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->RegisterComponent();
        Part->bUseAsyncCooking=false;
        Part->SetDeferredCollisionUpdatesEnabled(true,false);
        Part->SetComplexAsSimpleCollisionEnabled(true,false);
        Part->SetMesh(MoveTemp(Mesh));
        Part->UpdateCollision(false);
        Part->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        if (!Part->IsPhysicsStateCreated()) return Abort();
        if (Next.Backend==EMode::ChaosHeightField && !SetHeightField(Part,Heights))
            UE_LOG(LogTemp,Warning,TEXT("SD Expansion used triangle fallback for %s"),*GetName());
        const FVector Origin=Part->GetComponentLocation();
        for (const FIntPoint XY : {FIntPoint(1,1),FIntPoint(11,6),FIntPoint(15,15),FIntPoint(28,17)})
        {
            if (Volume && XY.X>15) continue;
            const FVector P=Origin+FVector(XY.X*Step,XY.Y*Step,0);
            FHitResult Hit;
            if (!Part->LineTraceComponent(Hit,P+FVector(0,0,800),P-FVector(0,0,800),
                FCollisionQueryParams::DefaultQueryParam)) return Abort();
            if (!Volume && FMath::Abs(Hit.ImpactPoint.Z-P.Z-Heights[XY.X+XY.Y*Row])>1) return Abort();
        }
    }
    Bricks.SetNum(Count);
    for (int32 I=0; I<Count; ++I)
    {
        if (!New[I]) continue;
        if (Bricks[I]) Bricks[I]->DestroyComponent();
        Bricks[I]=New[I];
        Bricks[I]->SetVisibility(true);
        Bricks[I]->SetCanEverAffectNavigation(true);
    }
    TArray<FOverlapResult> Bodies;
    GetWorld()->OverlapMultiByObjectType(Bodies,GetActorLocation()+FVector(400,400,0),FQuat::Identity,
        FCollisionObjectQueryParams(ECC_PhysicsBody),FCollisionShape::MakeBox(FVector(410,410,650)));
    for (auto& Body : Bodies) if (auto* Part=Body.GetComponent()) Part->WakeAllRigidBodies();
    UE_LOG(LogTemp,Display,TEXT("SD Expansion %s backend=%d rev=%d stage=%d hash=%08x"),
        *GetName(),int32(Next.Backend),Next.Revision,Next.Stage,
        FCrc::MemCrc32(Next.Layer.GetData(),Next.Layer.Num()*sizeof(int32),
            FCrc::MemCrc32(Next.Cuts.GetData(),Next.Cuts.Num()*sizeof(FVector4),Next.Stage)));
    return true;
}

bool ASDExpansionSite::ProbeSurface(FVector Start,FVector End,FHitResult& Hit) const
{
    bool Found=false;
    Hit=FHitResult();
    for (UDynamicMeshComponent* Brick : Bricks)
    {
        FHitResult Other;
        if (Brick && Brick->LineTraceComponent(Other,Start,End,FCollisionQueryParams::DefaultQueryParam) &&
            (!Found || Other.Time<Hit.Time))
        {
            Hit=Other;
            Found=true;
        }
    }
    return Found;
}

bool ASDExpansionSite::DigSphere(FVector WorldCenter,float RadiusCm)
{
    using namespace SDExpansion;
    if (!HasAuthority() || !Applied || (Backend!=EMode::LocalSDF && Backend!=EMode::ChaosHeightField))
        return false;
    FSDExpansionState Next=Site;
    Next.Cuts.Add(FVector4(WorldCenter-GetActorLocation(),RadiusCm));
    return Publish(MoveTemp(Next));
}

bool ASDExpansionSite::TriggerDemo()
{
    using namespace SDExpansion;
    if (!HasAuthority() || !Applied || bPublishing) return false;
    bDemoPending=false;
    FSDExpansionState Next=Site;
    if (Backend==EMode::LocalSDF)
    {
        for (int32 I=0; I<7; ++I)
            Next.Cuts.Add(FVector4(190+70*I,400,(I==0 || I==6)?-45:-155,112));
    }
    else if (Backend==EMode::ChaosHeightField)
        return DigSphere(GetActorLocation()+FVector(275,150,0),125);
    else if (Backend==EMode::LooseLayer)
    {
        for (int32 Y=10; Y<17; ++Y)
        for (int32 X=13; X<20; ++X)
            Next.Layer[Y*Row+X]+=FMath::Max(0,1250-190*(FMath::Abs(X-16)+FMath::Abs(Y-13)));
        Next.Stage=1;
    }
    else
    {
        if (Site.Stage) return false;
        Next.Stage=1;
    }
    const double Previous=StartTime;
    StartTime=Clock();
    if (Publish(MoveTemp(Next))) return true;
    StartTime=Previous;
    return false;
}

FSDExpansionState ASDExpansionSite::CaptureState() const
{
    FSDExpansionState Result=Site;
    if (Site.Stage) Result.Elapsed=FMath::Max(0.0,Clock()-StartTime);
    return Result;
}

bool ASDExpansionSite::RestoreState(const FSDExpansionState& Saved)
{
    if (!HasAuthority() || Saved.Backend!=Backend || !SDExpansion::Valid(Saved)) return false;
    const double Previous=StartTime;
    StartTime=Clock()-Saved.Elapsed;
    if (!Publish(Saved))
    {
        StartTime=Previous;
        return false;
    }
    bDemoPending=false;
    Accumulated=0;
    return true;
}

void ASDExpansionSite::CheckHazard()
{
    if (!HasAuthority() || Site.Stage<2 || Site.Stage>=4) return;
    TArray<FOverlapResult> Actors;
    const double Mid=(Site.Stage-1)*150;
    GetWorld()->OverlapMultiByObjectType(Actors,GetActorLocation()+FVector(400,Mid,105),FQuat::Identity,
        FCollisionObjectQueryParams(ECC_Pawn),FCollisionShape::MakeBox(FVector(190,Mid,135)));
    for (auto& Overlap : Actors)
    {
        auto* Pawn=Cast<APawn>(Overlap.GetActor());
        if (!Pawn || Site.Struck.Contains(Pawn->GetName())) continue;
        Site.Struck.Add(Pawn->GetName());
        Persist();
        UGameplayStatics::ApplyDamage(Pawn,HazardDamage,nullptr,this,nullptr);
    }
}

void ASDExpansionSite::PlaySlide()
{
    if (GetNetMode()==NM_DedicatedServer) return;
    const double T=FMath::Max(0.0,Clock()-StartTime);
#if !UE_SERVER
    if (Site.Stage && !SlideCache.IsNull() && !bCacheRequested)
    {
        bCacheRequested=true;
        UAssetManager::GetStreamableManager().RequestAsyncLoad(SlideCache.ToSoftObjectPath(),
            FStreamableDelegate::CreateWeakLambda(this,[this]()
            {
                if (auto* Cache=Cast<UGeometryCache>(SlideCache.Get()))
                {
                    auto* Player=NewObject<UGeometryCacheComponent>(this);
                    Player->SetupAttachment(RootComponent);
                    Player->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                    Player->SetCanEverAffectNavigation(false);
                    Player->RegisterComponent();
                    if (Player->SetGeometryCache(Cache))
                    {
                        Player->SetManualTick(true);
                        Player->Play();
                        CachePlayer=Player;
                    }
                    else Player->DestroyComponent();
                }
            }));
    }
    if (auto* Player=Cast<UGeometryCacheComponent>(CachePlayer.Get()))
    {
        Player->SetVisibility(Site.Stage!=0);
        if (Site.Stage) Player->TickAtThisTime(float(FMath::Min(T,4.0)),true,false,false);
    }
#endif
    Boulder->SetVisibility(Site.Stage!=0 && !CachePlayer);
    const double A=FMath::Clamp((T-1)/3,0.0,1.0);
    Boulder->SetRelativeLocation(FVector(400,75+435*A,227+200*(1-A*A)));
    Boulder->SetRelativeRotation(FRotator(0,0,-360*A));
}

void ASDExpansionSite::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!HasAuthority() && Site.Revision>Applied) OnRep_Site();
    if (!Applied) return;
    Accumulated+=DeltaSeconds;
    if (bDemoPending && Accumulated>=1)
    {
        Accumulated=0;
        TriggerDemo();
    }
    if (Backend==ESDExpansionBackend::Landslide)
    {
        if (HasAuthority() && Site.Stage>0 && Site.Stage<4)
        {
            const double Age=Clock()-StartTime;
            const int32 Target=Age<1?1:(Age<2.5?2:(Age<4?3:4));
            if (Target>Site.Stage)
            {
                FSDExpansionState Next=Site;
                ++Next.Stage;
                Publish(MoveTemp(Next));
            }
            CheckHazard();
        }
        PlaySlide();
    }
    if (HasAuthority() && Backend==ESDExpansionBackend::LooseLayer && Site.Stage==1 && Accumulated>=0.1)
    {
        Accumulated-=0.1;
        FSDExpansionState Next=Site;
        if (!SDExpansion::Transport(Next.Layer,ReposeDegrees)) Next.Stage=2;
        Publish(MoveTemp(Next));
    }
    if (!bChecked && FParse::Param(FCommandLine::Get(),TEXT("SDExpansionTest"))) RunProbe();
}

void ASDExpansionSite::RunProbe()
{
    using namespace SDExpansion;
    if (Applied<2 || (Backend==EMode::LooseLayer && Site.Stage!=2) ||
        (Backend==EMode::Landslide && Site.Stage!=4)) return;
    bChecked=true;
    FSDExpansionState Saved=CaptureState();
    TArray<uint8> Bytes;
    FMemoryWriter Writer(Bytes);
    SDExpansion::Archive(Writer,Saved);
    FMemoryReader Reader(Bytes);
    FSDExpansionState Decoded;
    SDExpansion::Archive(Reader,Decoded);
    bool OK=!Reader.IsError() && Reader.AtEnd() && Valid(Decoded);
    if (OK && HasAuthority()) OK=RestoreState(Decoded);
    const FVector Base=GetActorLocation();
    FHitResult Hit;
    if (Backend==EMode::LocalSDF)
    {
        OK &= ProbeSurface(Base+FVector(412,411,-150),Base+FVector(412,411,-390),Hit)
            && Hit.ImpactPoint.Z-Base.Z < -230;
        OK &= ProbeSurface(Base+FVector(412,411,80),Base+FVector(412,411,-100),Hit)
            && FMath::Abs(Hit.ImpactPoint.Z-Base.Z)<1;
    }
    else
    {
        for (auto XY : {FIntPoint(11,6),FIntPoint(16,16),FIntPoint(16,20),FIntPoint(22,8)})
        {
            const FVector P=Base+FVector(XY.X*Step,XY.Y*Step,0);
            OK &= ProbeSurface(P+FVector(0,0,700),P-FVector(0,0,700),Hit) &&
                FMath::Abs(Hit.ImpactPoint.Z-P.Z-Elevation(Decoded,XY.X,XY.Y))<=1;
        }
    }
    UE_LOG(LogTemp,Display,TEXT("SD Expansion probe backend=%d saveCollision=%s"),int32(Backend),OK?TEXT("ok"):TEXT("failed"));
    if (!OK)
    {
        FPlatformMisc::RequestExitWithStatus(false,1);
        return;
    }
    for (TActorIterator<ASDExpansionSite> It(GetWorld()); It; ++It)
        if (!It->bChecked) return;
    FPlatformMisc::RequestExitWithStatus(false,0);
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDExpansionTest, "StrataDestruction.Expansion.Backends",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSDExpansionTest::RunTest(const FString&)
{
    using namespace SDExpansion;
    FSDExpansionState S;
    S.Backend=EMode::LooseLayer;
    S.Layer.Init(0,Samples);
    S.Layer[15*Row+15]=6000;
    for (int32 I=0; I<256 && Transport(S.Layer,30); ++I) {}
    int32 Total=0;
    for (int32 V : S.Layer) Total+=V;
    TestEqual(TEXT("Conserved loose material"),Total,6000);
    TestTrue(TEXT("Crosses brick boundary"),S.Layer[16*Row+15]>0);
    TestEqual(TEXT("Protected strip"),S.Layer[22*Row+15],0);
    TestFalse(TEXT("Compacts at rest"),Transport(S.Layer,30));
    S.Layer.Reset();
    S.Backend=EMode::LocalSDF;
    S.Cuts.Add(FVector4(400,400,-160,100));
    TestTrue(TEXT("Undercut"),Field(S,FVector(400,400,-160))>0);
    TestTrue(TEXT("Roof"),Field(S,FVector(400,400,-40))<0);
    UE::Geometry::FDynamicMesh3 Surface;
    Extract(S,FVector::ZeroVector,Surface);
    TestTrue(TEXT("Extra faces in cavity"),Surface.TriangleCount()>512);
    S.Backend=EMode::ChaosHeightField;
    S.Cuts.Reset();
    for (int32 Radius : {50,125,210})
    {
        S.Cuts.Add(FVector4(275,150,0,Radius));
        UE::Geometry::FDynamicMesh3 Mesh;
        TArray<Chaos::FReal> Heights;
        Grid(S,Mesh,Heights);
        Chaos::FHeightField HF(MoveTemp(Heights),TArray<uint8>{0},Row,Row,Chaos::FVec3(Step,Step,1));
        TestTrue(TEXT("Asymmetric depression"),FMath::Abs(HF.GetHeight(11,6)+Radius)<0.01);
        TestTrue(TEXT("No column reversal"),FMath::Abs(HF.GetHeight(21,6))<0.01);
    }
    S.Backend=EMode::Landslide;
    S.Stage=1;
    TestEqual(TEXT("Road open"),Elevation(S,16,10),0.);
    S.Stage=2;
    TestTrue(TEXT("Partial blockage"),Elevation(S,16,10)>0 && Elevation(S,16,20)==0);
    S.Stage=4;
    TestTrue(TEXT("Sediment"),Elevation(S,16,20)>0 && Elevation(S,2,20)==0);
    return true;
}
#endif

