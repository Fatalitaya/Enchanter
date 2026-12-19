#include "SDAuthoringVolume.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "LandscapeProxy.h"
#include "LandscapeInfo.h"
#include "LandscapeEdit.h"
#include "LandscapeDataAccess.h"
#include "LandscapeEditLayer.h"
#include "Editor.h"
#include "HAL/IConsoleManager.h"
#include "ScopedTransaction.h"
#include "SDRegionHost.h"
#include "SDWall.h"
#include "Stamp.h"
#include "SupportGraph.h"

namespace SDTools
{
static FString CheckAssets(const ASDAuthoringVolume& V)
{
    if (V.Grounds.IsEmpty()) return TEXT("缺少默认地表");
    TSet<int32> Ids;
    for (const USDGroundProfile* G : V.Grounds)
    {
        if (!G || G->MaterialId <= 0 || Ids.Contains(G->MaterialId)) return TEXT("地表未指定或材质 ID 无效、重复");
        Ids.Add(G->MaterialId);
        if (!FMath::IsWithinInclusive(G->DownMm,0,1500) || !FMath::IsWithinInclusive(G->UpMm,0,350)
            || !FMath::IsWithinInclusive(G->Weight,0,10000) || G->LayerThicknessMm < 0)
            return G->GetName()+TEXT(" 地表范围越界");
    }
    for (const USDGroundProfile* G : V.Grounds)
        if (G->LayerThicknessMm && (!Ids.Contains(G->ExposedMaterialId) || G->ExposedMaterialId == G->MaterialId))
            return G->GetName()+TEXT(" 缺少有效下层材质");
    const USDImpactProfile* I = V.Impact;
    if (!I || I->ProfileId.IsNone() || !FMath::IsWithinInclusive(I->RadiusCm,1,3200)
        || !FMath::IsWithinInclusive(I->DepthMm,0,3000) || !FMath::IsWithinInclusive(I->RimMm,0,500)
        || !FMath::IsWithinInclusive(I->DefaultPercent,0,1000) || !FMath::IsFinite(I->ImpulseNs)
        || !FMath::IsFinite(I->Damage) || I->ImpulseNs < 0 || I->Damage < 0)
        return TEXT("命中预设无效，请检查半径、深度、回退比例及冲量");
    for (const auto& P : I->ResponsePercent)
        if (!FMath::IsWithinInclusive(P.Value,0,1000)) return TEXT("材质响应超出 0–1000%");
    for (const auto& P : I->WidthPercent)
        if (!FMath::IsWithinInclusive(P.Value,0,1000) || int64(P.Value)*I->RadiusCm > 320000)
            return TEXT("材质修正后的半径越界");
    for (const auto& B : V.Brushes)
        if (!FMath::IsWithinInclusive(B.DownMm,0,1500) || !FMath::IsWithinInclusive(B.UpMm,0,350)
            || !FMath::IsWithinInclusive(B.Weight,0,10000) || B.FeatherCm < 0
            || B.Start.ContainsNaN() || B.End.ContainsNaN()) return TEXT("保护区域参数越界");
    TSet<FGuid> Guids;
    for (const USDStructureAsset* A : V.Structures)
    {
        if (!A || A->Parts.IsEmpty()) return TEXT("缺少结构或构件");
        TMap<FName,int32> ByName;
        TArray<SD::FSupportPart> Graph;
        Graph.SetNum(A->Parts.Num());
        for (int32 Index=0; Index<A->Parts.Num(); ++Index)
        {
            const auto& Part = A->Parts[Index];
            if (Part.PartId.IsNone() || ByName.Contains(Part.PartId) || !Part.Guid.IsValid() || Guids.Contains(Part.Guid))
                return A->GetName()+TEXT(" 构件 ID 或 GUID 重复、无效");
            if (Part.IntactProxy.IsNull() || Part.RuinProxy.IsNull() || Part.RequiredWeight < 1 ||
                (!Part.Collection.IsNull() && Part.ClusterIndex < 0))
                return Part.PartId.ToString()+TEXT(" 缺少碰撞代理、支撑阈值或 GC 映射");
            Guids.Add(Part.Guid);
            ByName.Add(Part.PartId,Index);
        }
        for (int32 Index=0; Index<A->Parts.Num(); ++Index)
        {
            const auto& Part = A->Parts[Index];
            Graph[Index].Anchored = Part.bFoundation;
            Graph[Index].Required = Part.RequiredWeight;
            for (const auto& E : Part.Supports)
            {
                const int32* From = ByName.Find(E.Key);
                if (!From || *From == Index || E.Value <= 0) return Part.PartId.ToString()+TEXT(" 无效承重边");
                Graph[Index].Inputs.Add({*From,E.Value,1000});
            }
        }
        const auto Live = SD::ResolveSupports(Graph);
        for (int32 Index=0; Index<Graph.Num(); ++Index)
            if (!Live[Index]) return A->Parts[Index].PartId.ToString()+TEXT(" 初始无支撑");
    }
    for (const USDSequenceAsset* A : V.Sequences)
    {
        if (!A || A->Stages.IsEmpty() || A->FinalProxy.IsNull() || !A->Bounds.IsValid || A->Bounds.GetVolume() <= 0)
            return TEXT("阶段序列缺失范围、阶段或终态");
        float Last = 0;
        for (const auto& Stage : A->Stages)
        {
            if (!(Stage.StartSeconds >= Last && Stage.EndSeconds > Stage.StartSeconds) ||
                !FMath::IsFinite(Stage.EndSeconds) || Stage.Proxy.IsNull() ||
                (!Stage.Cache.IsNull() && !FMath::IsNearlyEqual(Stage.CacheDuration,Stage.EndSeconds-Stage.StartSeconds,0.001f)))
                return A->GetName()+TEXT(" 阶段时间倒置、缺代理或缓存未对齐");
            Last = Stage.EndSeconds;
        }
    }
    return FString();
}

struct FSource
{
    FTransform Transform = FTransform::Identity;
    TMap<FIntPoint,uint16> Heights;
    TArray<TMap<FIntPoint,uint8>> Weights;

    FString Read(const ASDAuthoringVolume& V)
    {
        if (!V.LandscapeSource) return {};
        ULandscapeInfo* Info = V.LandscapeSource->GetLandscapeInfo();
        Transform = V.LandscapeSource->LandscapeActorToWorld();
        if (!Info || !Transform.GetRotation().IsIdentity() || Transform.GetScale3D().GetMin() < 1)
            return TEXT("请加载正向、轴对齐且采样间距至少 1cm 的 Landscape");
        const FVector A = Transform.InverseTransformPosition(V.GetActorLocation());
        const FVector B = Transform.InverseTransformPosition(V.GetActorLocation()+FVector(1,1,0)*SD::TileCm*V.Side);
        const int32 X=FMath::FloorToInt(A.X), Y=FMath::FloorToInt(A.Y);
        const int32 X2=FMath::CeilToInt(B.X), Y2=FMath::CeilToInt(B.Y);
        if (int64(X2-X+1)*(Y2-Y+1)*V.Grounds.Num()>4000000)
            return TEXT("采样量过大，请缩小区域或减少图层");
        // Invalid GUID reads the composed layer, independent of the active edit layer.
        FLandscapeEditDataInterface Edit(Info,FGuid(),false);
        Edit.GetHeightDataFast(X,Y,X2,Y2,Heights);
        Weights.SetNum(V.Grounds.Num());
        for (int32 K=0; K<V.Grounds.Num(); ++K)
        {
            FName Layer = V.Grounds[K]->LandscapeLayer;
            if (Layer.IsNone()) continue;
            auto* LayerInfo = Info->GetLayerInfoByName(Layer);
            if (!LayerInfo) return TEXT("缺少 Landscape 图层 ")+Layer.ToString();
            Edit.GetWeightDataFast(LayerInfo,X,Y,X2,Y2,Weights[K]);
        }
        return {};
    }

    bool Sample(const ASDAuthoringVolume& V, FVector World, FSDGroundSample& Out) const
    {
        const USDGroundProfile* G = V.Grounds[0];
        if (V.LandscapeSource)
        {
            const FVector P = Transform.InverseTransformPosition(World);
            const FIntPoint A(FMath::FloorToInt(P.X),FMath::FloorToInt(P.Y));
            const double U=P.X-A.X, W=P.Y-A.Y;
            const FIntPoint Corners[] = {A,A+FIntPoint(1,0),A+FIntPoint(0,1),A+FIntPoint(1,1)};
            const double Coeff[] = {1-FMath::Max(U,W),FMath::Max(U-W,0.),FMath::Max(W-U,0.),FMath::Min(U,W)};
            double Height=0, Best=0;
            for (int32 K=0; K<4; ++K)
            {
                if (Coeff[K] <= 0) continue;
                const auto* H = Heights.Find(Corners[K]);
                if (!H) return false;
                Height += LandscapeDataAccess::GetLocalHeight(*H)*Coeff[K];
            }
            Out.HeightMm = FMath::RoundToInt((Transform.TransformPosition(FVector(P.X,P.Y,Height)).Z-World.Z)*10);
            for (int32 K=0; K<Weights.Num(); ++K)
            {
                double Value=0;
                for (int32 J=0; J<4; ++J) Value += Weights[K].FindRef(Corners[J])*Coeff[J];
                const USDGroundProfile* Candidate = V.Grounds[K];
                if (Value > Best || (Value == Best && Value > 0 && (Candidate->Priority > G->Priority ||
                    (Candidate->Priority == G->Priority && Candidate->MaterialId < G->MaterialId))))
                {
                    G = Candidate;
                    Best = Value;
                }
            }
        }
        Out.MaterialId=G->MaterialId;
        Out.DownMm=G->DownMm;
        Out.UpMm=G->UpMm;
        Out.Weight=G->Weight;
        const FVector Local = World-V.GetActorLocation();
        for (const auto& B : V.Brushes)
        {
            const FVector Min = B.Start.ComponentMin(B.End), Max = B.Start.ComponentMax(B.End);
            const double Distance = FVector::Dist2D(Local,Local.BoundToBox(Min,Max));
            if (Distance > 0)
            {
                if (B.Protection == ESDProtection::NoDig && Distance < B.FeatherCm)
                    Out.Weight=FMath::Min(Out.Weight,FMath::RoundToInt(10000.*Distance/B.FeatherCm));
                continue;
            }
            if (B.Protection > Out.Protection) Out.Protection=B.Protection;
            Out.Weight=FMath::Min(Out.Weight,B.Weight);
            Out.DownMm=FMath::Min(Out.DownMm,B.DownMm);
            Out.UpMm=FMath::Min(Out.UpMm,B.UpMm);
        }
        return true;
    }
};
}

ASDAuthoringVolume::ASDAuthoringVolume()
{
    bIsEditorOnlyActor = true;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("GridOrigin"));
    Outline = CreateDefaultSubobject<UBoxComponent>(TEXT("Outline"));
    Outline->SetupAttachment(RootComponent);
    Outline->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Outline->SetGenerateOverlapEvents(false);
    Outline->SetCanEverAffectNavigation(false);
    Outline->ShapeColor=FColor::Cyan;
}

void ASDAuthoringVolume::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    const double Half = FMath::Clamp(Side,1,2)*SD::TileCm*0.5;
    Outline->SetRelativeLocation(FVector(Half,Half,0));
    Outline->SetBoxExtent(FVector(Half,Half,150));
}

void ASDAuthoringVolume::SnapToGrid()
{
    const FScopedTransaction Tx(NSLOCTEXT("Strata","Snap","吸附破坏区域"));
    Modify();
    FVector P = GetActorLocation();
    P.X=FMath::GridSnap(P.X,double(SD::TileCm));
    P.Y=FMath::GridSnap(P.Y,double(SD::TileCm));
    SetActorTransform(FTransform(P));
}

void ASDAuthoringVolume::CheckInputs() { ValidateZone(); }
void ASDAuthoringVolume::ApplyBake() { BakeZone(); }
void ASDAuthoringVolume::PreviewZone() { Report=Build(false,true); UE_LOG(LogTemp,Display,TEXT("%s"),*Report); }
FString ASDAuthoringVolume::ValidateZone() { Report=Build(false,false); UE_LOG(LogTemp,Display,TEXT("%s"),*Report); return Report; }
FString ASDAuthoringVolume::BakeZone() { Report=Build(true,false); UE_LOG(LogTemp,Display,TEXT("%s"),*Report); return Report; }

FString ASDAuthoringVolume::Build(bool bBake, bool bPreview)
{
    UWorld* World=GetWorld();
    const FVector O=GetActorLocation();
    if (!World || World->IsGameWorld() || ZoneId.IsNone() || Side<1 || Side>2 || LayerVersion<1 ||
        !GetActorQuat().IsIdentity() || !GetActorScale3D().Equals(FVector::OneVector) ||
        !FMath::IsNearlyEqual(O.X,FMath::GridSnap(O.X,double(SD::TileCm))) ||
        !FMath::IsNearlyEqual(O.Y,FMath::GridSnap(O.Y,double(SD::TileCm))))
        return TEXT("ERROR 请在编辑器中指定有效区域并吸附网格");
    if (bBake && !Output) return TEXT("ERROR 请指定输出地图清单");
    if (Output && !Output->ZoneId.IsNone() && Output->ZoneId!=ZoneId) return TEXT("ERROR 输出清单归属其他区域");
    FString Error=SDTools::CheckAssets(*this);
    if (!Error.IsEmpty()) return TEXT("ERROR ")+Error;

    const int32 N=Side*SD::Cells, Width=N+1, Size=N*SD::SpacingCm;
    ASDRegionHost* Host=nullptr;
    for (TActorIterator<ASDRegionHost> It(World); It; ++It)
    {
        const FBox2D B=It->BoundsXY();
        if (It->ZoneId==ZoneId)
        {
            if (Host || It->Side!=Side || !It->GetActorLocation().Equals(O) ||
                !It->GetActorQuat().IsIdentity() || !It->GetActorScale3D().Equals(FVector::OneVector))
                return TEXT("ERROR 同名运行时地面重复或变换、块数不一致 ")+It->GetActorLabel();
            Host=*It;
        }
        else if (O.X<B.Max.X && O.X+Size>B.Min.X && O.Y<B.Max.Y && O.Y+Size>B.Min.Y)
            return TEXT("ERROR 与运行时地面重叠 ")+It->GetActorLabel();
    }
    SDTools::FSource Source;
    Error=Source.Read(*this);
    if (!Error.IsEmpty()) return TEXT("ERROR ")+Error;
    TArray<FSDGroundSample> Data;
    Data.SetNum(Width*Width);
    for (int32 Y=0; Y<=N; ++Y)
        for (int32 X=0; X<=N; ++X)
            if (!Source.Sample(*this,O+FVector(X,Y,0)*SD::SpacingCm,Data[Y*Width+X]))
                return FString::Printf(TEXT("ERROR 缺少地形采样 (%d,%d)，请加载源组件"),X,Y);

    for (TActorIterator<ASDAuthoringVolume> It(World); It; ++It)
    {
        if (*It==this) continue;
        const FVector D=It->GetActorLocation()-O;
        const int32 Other=It->Side*SD::Cells;
        if (ZoneId==It->ZoneId || (Output && Output==It->Output) ||
            (D.X<Size && D.Y<Size && D.X>-Other*SD::SpacingCm && D.Y>-Other*SD::SpacingCm))
            return TEXT("ERROR 区域重叠或重复使用 ID、清单 ")+It->GetActorLabel();
        if (!It->Output || Other<1 || Other>128 || It->Output->Samples.Num()!=(Other+1)*(Other+1)) continue;
        const int32 DX=FMath::RoundToInt(D.X/SD::SpacingCm), DY=FMath::RoundToInt(D.Y/SD::SpacingCm);
        for (int32 Y=FMath::Max(0,DY); Y<=FMath::Min(N,DY+Other); ++Y)
            for (int32 X=FMath::Max(0,DX); X<=FMath::Min(N,DX+Other); ++X)
                if (Data[Y*Width+X].HeightMm!=It->Output->Samples[(Y-DY)*(Other+1)+X-DX].HeightMm+FMath::RoundToInt(D.Z*10))
                    return FString::Printf(TEXT("ERROR 接缝不一致 (%d,%d) 邻区 %s"),X,Y,*It->GetActorLabel());
    }

    TArray<int64> Hashes;
    FString Changes;
    uint32 Seed=FCrc::StrCrc32(*ZoneId.ToString());
    Seed=FCrc::MemCrc32(&O,sizeof(O),Seed);
    Seed=FCrc::MemCrc32(&LayerVersion,sizeof(LayerVersion),Seed);
    for (const auto& G : Grounds)
    {
        Seed=FCrc::StrCrc32(*G->GetPathName(),Seed);
        const int32 Layer[]={G->MaterialId,G->LayerThicknessMm,G->ExposedMaterialId,G->Priority};
        Seed=FCrc::MemCrc32(Layer,sizeof(Layer),Seed);
    }
    Seed=FCrc::StrCrc32(*Impact->GetPathName(),Seed);
    const int32 Brush[]={Impact->RadiusCm,Impact->DepthMm,Impact->RimMm,Impact->DefaultPercent};
    Seed=FCrc::MemCrc32(Brush,sizeof(Brush),Seed);
    Seed=FCrc::StrCrc32(*Impact->ProfileId.ToString(),Seed);
    for (const auto* Table : {&Impact->ResponsePercent,&Impact->WidthPercent})
    {
        TArray<int32> Keys;
        Table->GetKeys(Keys);
        Keys.Sort();
        const int32 Count=Keys.Num();
        Seed=FCrc::MemCrc32(&Count,sizeof(Count),Seed);
        for (int32 Key : Keys)
        {
            const int32 Entry[]={Key,Table->FindChecked(Key)};
            Seed=FCrc::MemCrc32(Entry,sizeof(Entry),Seed);
        }
    }
    for (int32 TY=0; TY<Side; ++TY)
        for (int32 TX=0; TX<Side; ++TX)
        {
            uint32 Hash=Seed;
            for (int32 Y=0; Y<=SD::Cells; ++Y)
                for (int32 X=0; X<=SD::Cells; ++X)
                {
                    const auto& S=Data[(TY*SD::Cells+Y)*Width+TX*SD::Cells+X];
                    const int32 V[]={S.HeightMm,S.MaterialId,S.DownMm,S.UpMm,S.Weight,int32(S.Protection)};
                    Hash=FCrc::MemCrc32(V,sizeof(V),Hash);
                }
            const int32 Index=Hashes.Add(Hash);
            if (!Output || !Output->TileHashes.IsValidIndex(Index) || Output->TileHashes[Index]!=Hash)
                Changes+=FString::Printf(TEXT(" (%d,%d)"),TX,TY);
        }
    const int64 Base=FCrc::MemCrc32(Hashes.GetData(),Hashes.Num()*sizeof(int64));
    FString Warnings;
    if (!Host) Warnings+=TEXT(" 未绑定地面，请放置同区域 ID 的运行时地面。");
    if (LandscapeSource) Warnings+=TEXT(" 发布前请在工作副本开口，重建 HLOD 和导航并检查重复碰撞。");
    if (bPreview)
    {
        SD::FTileStore Store;
        if (PreviewMode==ESDPreviewMode::Crater)
        {
            for (int32 Y=0; Y<Side; ++Y)
                for (int32 X=0; X<Side; ++X) Store.Tiles.Add(FIntPoint(X,Y));
            SD::FStamp Stamp;
            Stamp.CenterCm=FIntPoint(FMath::RoundToInt(Target.X),FMath::RoundToInt(Target.Y));
            const int32 Id=Data[FMath::Clamp(Stamp.CenterCm.Y/SD::SpacingCm,0,N)*Width+
                FMath::Clamp(Stamp.CenterCm.X/SD::SpacingCm,0,N)].MaterialId;
            const int32* Depth=Impact->ResponsePercent.Find(Id);
            const int32* Radius=Impact->WidthPercent.Find(Id);
            const int32 Scale=Depth ? *Depth : Impact->DefaultPercent;
            if (!Scale || (Radius && !*Radius)) Stamp.Protection=SD::EProtection::NoDig;
            Stamp.DepthMm=FMath::Clamp((Impact->DepthMm*Scale+50)/100,0,3000);
            Stamp.RadiusCm=FMath::Clamp((Impact->RadiusCm*(Radius ? *Radius : 100)+50)/100,1,3200);
            Stamp.RimMm=Impact->RimMm;
            Stamp.RuleAt=[&](FIntPoint P){
                SD::FRule Rule;
                if (!P.X || !P.Y) Rule.Mode=SD::EProtection::NoDig;
                for (int32 Y=FMath::Max(0,P.Y-1); Y<=P.Y; ++Y)
                    for (int32 X=FMath::Max(0,P.X-1); X<=P.X; ++X)
                    {
                        const auto& S=Data[Y*Width+X];
                        Rule.Mode=FMath::Max(Rule.Mode,SD::EProtection(S.Protection));
                        Rule.Weight=FMath::Min(Rule.Weight,S.Weight);
                        Rule.Down=FMath::Min(Rule.Down,S.DownMm);
                        Rule.Up=FMath::Min(Rule.Up,S.UpMm);
                    }
                return Rule;
            };
            SD::ApplyStamp(Store,Stamp);
        }
        for (int32 Y=0; Y<=N; Y+=2)
            for (int32 X=0; X<=N; X+=2)
            {
                const auto& S=Data[Y*Width+X];
                const int32 Z=Store.Read(FIntPoint(X,Y));
                const FVector P=O+FVector(X*SD::SpacingCm,Y*SD::SpacingCm,(S.HeightMm+Z)*0.1);
                FColor Color=FColor::MakeRedToGreenColorFromScalar(float(S.DownMm)/1500);
                if (PreviewMode==ESDPreviewMode::Material) Color=FLinearColor::MakeFromHSV8(uint8(uint32(S.MaterialId)*73),200,255).ToFColor(true);
                else if (PreviewMode==ESDPreviewMode::Crater) Color=Z<0 ? FColor::Orange : Z>0 ? FColor::Green : FColor::White;
                else if (PreviewMode==ESDPreviewMode::Collision)
                {
                    FHitResult Hit;
                    // Landscape adds an editor-only Visibility shape that deliberately fills holes.
                    Color=World->LineTraceSingleByChannel(Hit,P+FVector(0,0,10),P-FVector(0,0,10),ECC_Camera)
                        ? FColor::Red : Host ? FColor::Green : FColor::Yellow;
                }
                else if (S.Protection!=ESDProtection::Normal) Color=S.Protection==ESDProtection::NoDig ? FColor::Red : FColor::Blue;
                DrawDebugPoint(World,P+FVector(0,0,3),4,Color,false,15.f);
            }
    }
    for (TActorIterator<ASDWall> It(World); It; ++It)
    {
        const UStaticMesh* Mesh=It->GetStaticMeshComponent()->GetStaticMesh();
        if (!It->bFoundation || !Mesh) continue;
        const auto Box=Mesh->GetBounds();
        const int32 Count=It->LocalProbes.IsEmpty() ? 4 : It->LocalProbes.Num();
        int32 Locked=0;
        for (int32 J=0; J<Count; ++J)
            {
                const FVector Probe=It->LocalProbes.IsEmpty() ?
                    Box.Origin+Box.BoxExtent*FVector((J&1) ? .65 : -.65,(J&2) ? .65 : -.65,-1) : It->LocalProbes[J];
                const FVector P=It->GetActorTransform().TransformPosition(Probe);
                const int32 X=FMath::RoundToInt((P.X-O.X)/SD::SpacingCm), Y=FMath::RoundToInt((P.Y-O.Y)/SD::SpacingCm);
                if (X<0 || X>N || Y<0 || Y>N) continue;
                const auto& S=Data[Y*Width+X];
                const bool Fixed=S.Protection!=ESDProtection::Normal || S.Weight==0 || S.DownMm<=It->MaxGapCm*10;
                Locked+=Fixed;
                if (bPreview && PreviewMode==ESDPreviewMode::Supports)
                    DrawDebugSphere(World,P,10,12,Fixed ? FColor::Red : FColor::Green,false,15.f,0,3);
            }
        if (Locked>=FMath::Clamp(It->RequiredContacts,1,Count)) Warnings+=It->GetActorLabel()+TEXT(" 支撑点受保护，可能永久支撑。");
    }
    if (bBake)
    {
        const FScopedTransaction Tx(NSLOCTEXT("Strata","Bake","烘焙破坏区域"));
        if (Output->BaseHash!=Base || Output->Samples.Num()!=Data.Num() || Output->Grounds!=Grounds || Output->Impact!=Impact)
        {
            Output->Modify();
            Output->ZoneId=ZoneId;
            Output->Origin=O;
            Output->Side=Side;
            Output->SpacingCm=SD::SpacingCm;
            Output->LayerVersion=LayerVersion;
            Output->Grounds=Grounds;
            Output->Impact=Impact;
            Output->TileHashes=MoveTemp(Hashes);
            Output->Samples=MoveTemp(Data);
            Output->BaseHash=Base;
            Output->MarkPackageDirty();
        }
        if (Host && Host->MapManifest!=Output)
        {
            Host->Modify();
            Host->MapManifest=Output;
            Host->MarkPackageDirty();
        }
    }
    return FString::Printf(TEXT("OK %s %s 基线 %lld 变更块%s %s"),*ZoneId.ToString(),
        bBake ? TEXT("已烘焙，请保存资产及地图") : TEXT("校验通过"),Base,
        Changes.IsEmpty() ? TEXT("无") : *Changes,*Warnings);
}

namespace SDTools
{
// Opt-in, separate from baking. Only a work map's own Landscape can be changed.
static void OpenZone(const TArray<FString>& Args)
{
    if (!GEditor || GEditor->PlayWorld) return;
    UWorld* World=GEditor->GetEditorWorldContext().World();
    if (!World || Args.Num()!=1 || !World->GetName().EndsWith(TEXT("_SDWork")))
    {
        UE_LOG(LogTemp,Warning,TEXT("请先另存地图为 *_SDWork，执行 SD.OpenZone 区域ID"));
        return;
    }
    for (TActorIterator<ASDAuthoringVolume> It(World); It; ++It)
    {
        if (It->ZoneId!=FName(*Args[0])) continue;
        ALandscape* Land=It->LandscapeSource ? It->LandscapeSource->GetLandscapeActor() : nullptr;
        if (!Land || Land->GetLevel()!=World->PersistentLevel ||
            It->LandscapeSource->GetLevel()!=World->PersistentLevel || !It->Output ||
            !It->ValidateZone().StartsWith(TEXT("OK")) || !It->Report.Contains(TEXT("变更块无")))
        {
            UE_LOG(LogTemp,Warning,TEXT("请使用工作地图持久关卡中的 Landscape 并先烘焙"));
            return;
        }
        const FTransform T=Land->LandscapeActorToWorld();
        const FVector A=T.InverseTransformPosition(It->GetActorLocation());
        const FVector B=T.InverseTransformPosition(It->GetActorLocation()+FVector(1,1,0)*It->Side*SD::TileCm);
        const int32 X=FMath::RoundToInt(A.X),Y=FMath::RoundToInt(A.Y);
        const int32 X2=FMath::RoundToInt(B.X),Y2=FMath::RoundToInt(B.Y);
        if (FMath::Abs(A.X-X)+FMath::Abs(A.Y-Y)+FMath::Abs(B.X-X2)+FMath::Abs(B.Y-Y2)>0.0001 ||
            X2<=X || Y2<=Y || !ALandscapeProxy::VisibilityLayer)
        {
            UE_LOG(LogTemp,Warning,TEXT("开口四角必须落在 Landscape 顶点且可用 Visibility"));
            return;
        }
        const FScopedTransaction Tx(NSLOCTEXT("Strata","Open","创建地形开口"));
        const FName Name(TEXT("SD_Visibility"));
        auto* Layer=Land->GetEditLayer(Name);
        if (!Layer)
        {
            Land->Modify();
            const int32 Index=Land->CreateLayer(Name);
            if (Index!=INDEX_NONE) Layer=Land->GetEditLayer(Index);
        }
        if (!Layer || Layer->IsLocked() || !Layer->IsVisible() || !Layer->IsA<ULandscapeEditLayer>())
        {
            UE_LOG(LogTemp,Warning,TEXT("需要可编辑的普通图层 SD_Visibility"));
            return;
        }
        {
            FLandscapeEditDataInterface Edit(Land->GetLandscapeInfo(),Layer->GetGuid());
            TArray<uint8> Mask;
            Mask.Init(255,(X2-X)*(Y2-Y));
            Edit.SetAlphaData(ALandscapeProxy::VisibilityLayer,X,Y,X2-1,Y2-1,Mask.GetData(),X2-X,
                ELandscapeLayerPaintingRestriction::None);
        }
        Land->RequestLayersContentUpdateForceAll();
        UE_LOG(LogTemp,Display,TEXT("已写入 SD_Visibility，请复核遮罩材质、碰撞与边缘后保存。可撤销。"));
        return;
    }
    UE_LOG(LogTemp,Warning,TEXT("找不到区域 %s"),*Args[0]);
}
static FAutoConsoleCommand Open(TEXT("SD.OpenZone"),TEXT("SD.OpenZone ZoneId in *_SDWork maps"),
    FConsoleCommandWithArgsDelegate::CreateStatic(OpenZone));
}
