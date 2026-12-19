#include "SDRegionHost.h"
#include "SDAssets.h"
#include "Engine/World.h"

int32 ASDRegionHost::MaterialAt(const SD::FTileStore& Data,FIntPoint P) const
{
    const int32 N=Side*SD::Cells+1;
    int32 Id=MapManifest ? MapManifest->Samples[P.Y*N+P.X].MaterialId : 0;
    for (const auto& Zone:Zones)
        if (FBox2D(Zone.MinCm,Zone.MaxCm).IsInsideOrOn(FVector2D(P*SD::SpacingCm))) Id=Zone.MaterialId;
    if (MapManifest)
        for (const auto& Ground : MapManifest->Grounds)
            if (Ground && Ground->MaterialId==Id && Ground->LayerThicknessMm>0 &&
                Data.Read(P)<=-Ground->LayerThicknessMm) return Ground->ExposedMaterialId;
    return Id;
}

bool ASDRegionHost::ResolveBrush(FSDStampRequest& R) const
{
    R.ImpulseNs=0;
    const USDImpactProfile* Profile=MapManifest ? MapManifest->Impact.Get() : nullptr;
    if (!Profile || Profile->ProfileId!=R.ProfileId) Profile=nullptr;
    for (const auto& Item : ImpactProfiles)
        if (Item && Item->ProfileId==R.ProfileId) { Profile=Item.Get(); break; }
    if (!Profile) return R.ProfileId==TEXT("Default");
    if (R.Tool==ESDBrush::Crater && FMath::IsFinite(Profile->ImpulseNs))
        R.ImpulseNs=FMath::Clamp(Profile->ImpulseNs,0.f,100000.f)*R.Strength*0.01f;
    const int32 Id=SampleGround(R.Position).MaterialId;
    const int32* Depth=Profile->ResponsePercent.Find(Id);
    const int32* Width=Profile->WidthPercent.Find(Id);
    const int32 Scale=FMath::Clamp(Depth ? *Depth : Profile->DefaultPercent,0,1000);
    const int32 W=Width ? FMath::Clamp(*Width,0,1000) : 100;
    if (!Scale || !W) R.Protection=ESDProtection::NoDig;
    if (R.bUseImpactDefaults || R.ProfileId!=TEXT("Default"))
    {
        R.RadiusCm=Profile->RadiusCm;
        R.DepthMm=Profile->DepthMm;
        R.RimMm=Profile->RimMm;
    }
    R.DepthMm=int32(FMath::Clamp<int64>((int64(R.DepthMm)*Scale+50)/100,0,3000));
    R.RadiusCm=int32(FMath::Clamp<int64>((int64(R.RadiusCm)*W+50)/100,1,3200));
    return R.RimMm>=0 && R.RimMm<=500;
}

FSDTicket ASDRegionHost::PaintPath(ESDBrush Tool,const TArray<FVector>& Points,int32 WidthCm,int32 DepthMm,int32 TargetHeightMm)
{
    if (!bRegistered || Points.IsEmpty() || Points[0].ContainsNaN() || WidthCm<2 || WidthCm>6400 ||
        SampleGround(Points[0]).State!=ESDGroundState::Ready) return {};
    FSDStampRequest R;
    R.Source=BrushSource;
    R.Sequence=++BrushSequence;
    R.Position=Points[0];
    R.Tool=Tool;
    R.Path.Append(Points.GetData()+1,Points.Num()-1);
    R.RadiusCm=WidthCm/2;
    R.DepthMm=DepthMm;
    R.TargetHeightMm=TargetHeightMm;
    R.RimMm=Tool==ESDBrush::Rut ? 0 : Tool==ESDBrush::Trench ? 50 : 350;
    return GetWorld()->GetSubsystem<USDWorldSubsystem>()->SubmitStamp(R);
}