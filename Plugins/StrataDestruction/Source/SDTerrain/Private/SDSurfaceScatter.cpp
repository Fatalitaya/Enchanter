#include "SDSurfaceScatter.h"
#include "SDAssets.h"
#include "SDRegionHost.h"
#include "SDJournal.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"

ASDSurfaceScatter::ASDSurfaceScatter()
{
    bReplicates=true;
    PrimaryActorTick.bCanEverTick=true;
    PrimaryActorTick.TickGroup=TG_PostPhysics;
    PrimaryActorTick.TickInterval=.2f;
    Instances=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("SurfaceDetails"));
    RootComponent=Instances;
    Instances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Instances->SetCanEverAffectNavigation(false);
    Instances->SetCastShadow(false);
}
void ASDSurfaceScatter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ASDSurfaceScatter,Removed);
}
void ASDSurfaceScatter::BeginPlay()
{
    Super::BeginPlay();
    Instances->SetStaticMesh(DetailMesh);
    if (DetailMaterial) Instances->SetMaterial(0,DetailMaterial);
    if (HasAuthority())
        if (auto* State=GetWorld()->GetSubsystem<USDWorldSubsystem>())
            State->OnCommitted.AddDynamic(this,&ASDSurfaceScatter::OnImpact);
    RefreshDetails();
}
void ASDSurfaceScatter::EndPlay(const EEndPlayReason::Type Reason)
{
    if (auto* State=GetWorld()->GetSubsystem<USDWorldSubsystem>())
        State->OnCommitted.RemoveDynamic(this,&ASDSurfaceScatter::OnImpact);
    Instances->ClearInstances();
    Index.Empty();
    Region.Reset();
    bLoaded=false;
    bFailed=false;
    LastRevision=0;
    LastLOD=-1;
    Super::EndPlay(Reason);
}
void ASDSurfaceScatter::OnRep_Mask() { bDirty=true; }
void ASDSurfaceScatter::OnImpact(FSDTicket,FSDStampRequest,int64) { RefreshDetails(); }
void ASDSurfaceScatter::Tick(float Delta)
{
    Super::Tick(Delta);
    RefreshDetails();
}
bool ASDSurfaceScatter::IsRemoved(int32 Id) const
{
    return Id>=0 && Removed.IsValidIndex(Id/8) && (Removed[Id/8] & (1u<<(Id%8)))!=0;
}
int32 ASDSurfaceScatter::FindInstance(int32 Id) const
{
    const auto* Value=Index.Find(Id);
    return Value ? *Value : INDEX_NONE;
}
void ASDSurfaceScatter::RefreshDetails()
{
    if (bFailed) return;
    if (!Region.IsValid())
    {
        if (LastLOD!=-1)
        {
            Index.Empty();
            Instances->ClearInstances();
            LastLOD=-1;
            bLoaded=false;
            LastRevision=0;
        }
        for (TActorIterator<ASDRegionHost> It(GetWorld());It;++It)
            if (It->ZoneId==ZoneId) {Region=*It;break;}
    }
    if (!Region.IsValid() || !Region->GetTerrainRevision()) return;
    int32 LOD=2;
    if (GetNetMode()!=NM_DedicatedServer)
        for (auto It=GetWorld()->GetPlayerControllerIterator();It;++It)
            if (auto* PC=It->Get(); PC && PC->IsLocalController())
            {
                FVector Eye;
                FRotator Rotation;
                PC->GetPlayerViewPoint(Eye,Rotation);
                const double D=FVector::Dist(Eye,Region->GetTerrainCenter());
                LOD=FMath::Min(LOD,D>CullCm ? 2 : D>NearCm ? 1 : 0);
            }
    if (LastLOD!=LOD || bDirty || LastRevision!=Region->GetTerrainRevision()) Rebuild(LOD);
}

void ASDSurfaceScatter::Rebuild(int32 LOD)
{
    ASDRegionHost* H=Region.Get();
    if (!H || !H->GetTerrainRevision()) return;
    const int32 N=H->Side*SD::Cells;
    const int32 Bytes=N*N/8;
    USDJournal* Journal=GetWorld()->GetSubsystem<USDJournal>();
    const FString Key=FString::Printf(TEXT("Scatter_%s_%s_%d_%d_%d_%d_%lld"),*ZoneId.ToString(),*LayerId.ToString(),
        Seed,N,StepCells,RemoveDepthMm,H->MapManifest ? H->MapManifest->BaseHash : int64(0));
    if (!bLoaded && HasAuthority())
    {
        Removed.Reset();
        if (!Journal || !Journal->Read(Key,Removed) || (!Removed.IsEmpty() && Removed.Num()!=Bytes))
        {
            UE_LOG(LogTemp,Error,TEXT("SD invalid scatter mask %s"),*Key);
            bFailed=true;
            return;
        }
        if (Removed.IsEmpty()) Removed.SetNumZeroed(Bytes);
        bLoaded=true;
    }
    if (Removed.Num()!=Bytes) return;
    const bool Evaluate=HasAuthority() && bRemoveOnImpact && LastRevision!=H->GetTerrainRevision();
    LastLOD=LOD;
    LastRevision=H->GetTerrainRevision();
    bDirty=false;
    Index.Empty();
    Instances->ClearInstances();
    if (!Evaluate && LOD==2) return;
    TArray<FTransform> WorldTransforms;
    bool Changed=false;
    const int32 Step=FMath::Clamp(StepCells,2,32);
    for (int32 Y=Step;Y<N;Y+=Step)
        for (int32 X=Step;X<N;X+=Step)
        {
            const int32 Id=Y*N+X;
            if (IsRemoved(Id)) continue;
            FRandomStream Random(int32(uint32(Seed) ^ (uint32(Id)*2654435761u)));
            if (Random.RandRange(0,99)>=Density) continue;
            const bool Visible=LOD==0 || (LOD==1 && ((uint32(Random.GetInitialSeed())>>16)&3)==0);
            if (!Evaluate && !Visible) continue;
            const int32 Jitter=(X==N/2 && Y==N/2) ? 0 : (Step-1)/2;
            const int32 SX=X+Random.RandRange(-Jitter,Jitter), SY=Y+Random.RandRange(-Jitter,Jitter);
            FVector P=H->GetActorLocation()+FVector(SX*SD::SpacingCm,SY*SD::SpacingCm,0);
            const auto Ground=H->SampleGround(P);
            if (Ground.State!=ESDGroundState::Ready) continue;
            if (Evaluate)
            {
                const auto* Map=H->MapManifest.Get();
                const int32 Base=Map ? Map->Samples[SY*(N+1)+SX].HeightMm : 0;
                const int32 Delta=FMath::RoundToInt32((Ground.HeightCm-P.Z)*10)-Base;
                if (FMath::Abs(Delta)>=RemoveDepthMm)
                {
                    bool Remove=true;
                    if (Map)
                        for (const auto& G:Map->Grounds)
                            if (G && G->MaterialId==Ground.MaterialId) Remove=G->bRemoveVegetation;
                    if (Remove)
                    {
                        Removed[Id/8]|=uint8(1u<<(Id%8));
                        Changed=true;
                        continue;
                    }
                }
            }
            if (!Visible || !DetailMesh) continue;
            P.Z=Ground.HeightCm+LiftCm;
            const FQuat Rotation=FQuat(Ground.Normal,Random.FRand()*2*PI)*FQuat::FindBetweenNormals(FVector::UpVector,Ground.Normal);
            Index.Add(Id,WorldTransforms.Num());
            WorldTransforms.Emplace(Rotation,P,Scale*Random.FRandRange(.7,1.3));
        }
    if (!WorldTransforms.IsEmpty()) Instances->AddInstances(WorldTransforms,false,true,false);
    if (Changed)
    {
        Journal->Commit(Key,Removed);
        ForceNetUpdate();
    }
}

