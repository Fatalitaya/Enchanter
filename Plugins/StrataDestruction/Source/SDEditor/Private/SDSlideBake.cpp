#include "SDExpansionSite.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "GeometryCache.h"
#include "GeometryCacheMeshData.h"
#include "GeometryCacheConstantTopologyWriter.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace SDSlideBake
{
static UGeometryCache* Sample()
{
    const FString Path=TEXT("/Game/Strata/GC_SD_Slide");
    if (FPackageName::DoesPackageExist(Path))
        return LoadObject<UGeometryCache>(nullptr,*(Path+TEXT(".GC_SD_Slide")));
    UPackage* Package=CreatePackage(*Path);
    auto* Cache=NewObject<UGeometryCache>(Package,TEXT("GC_SD_Slide"),RF_Public|RF_Standalone|RF_Transactional);
    using FWriter=UE::GeometryCacheHelpers::FGeometryCacheConstantTopologyWriter;
    {
        FWriter Writer(*Cache);
        Writer.AddMaterials({UMaterial::GetDefaultMaterial(MD_Surface)});
        auto& Track=Writer.AddTrackWriter(TEXT("Slide"));
        TArray<TArray<FVector3f>> Frames;
        Frames.SetNum(121);
        FRandomStream Random(21379);
        // Deterministic local-space boulders. Duplicate vertices at fracture faces.
        for (int32 Piece=0; Piece<24; ++Piece)
        {
            const float X=Random.FRandRange(-130,130);
            const float Y=Random.FRandRange(75,710);
            const float R=Random.FRandRange(32,65);
            const float Delay=1+Y/550+Random.FRandRange(-0.2f,0.3f);
            const float FinalZ=160-FMath::Abs(X)*0.8f+R*0.48f;
            TArray<FVector3f> Ring;
            for (int32 I=0; I<6; ++I)
            {
                const float A=I*UE_PI/3;
                Ring.Add(FVector3f(R*FMath::Cos(A),0.8f*R*FMath::Sin(A),Random.FRandRange(-9,9)));
            }
            for (int32 I=0; I<6; ++I)
            for (int32 Sign : {-1,1})
            {
                const FVector3f A=Ring[I], B=Ring[(I+6-Sign)%6], C(7,-5,Sign*R*0.84f);
                for (const FVector2f UV : {FVector2f(0,0),FVector2f(1,0),FVector2f(0.5f,1)})
                {
                    Track.Indices.Add(Track.UVs.Num());
                    Track.UVs.Add(UV);
                }
                for (int32 Frame=0; Frame<Frames.Num(); ++Frame)
                {
                    const float T=FMath::Clamp((Frame/30.f-Delay)/1.1f,0.f,1.f);
                    const FQuat4f Turn(FVector3f(1,0,0),-T*Y/R);
                    const FVector3f Position(400+X*T,60+(Y-60)*T,
                        FinalZ+405*(1-T*T));
                    for (const auto& V : {A,B,C}) Frames[Frame].Add(Position+Turn.RotateVector(V));
                }
            }
        }
        auto& Batch=Track.BatchesInfo.AddDefaulted_GetRef();
        Batch.MaterialIndex=0;
        Batch.StartIndex=0;
        Batch.NumTriangles=Track.Indices.Num()/3;
        if (!Track.WriteAndClose(MakeArrayView(Frames))) return nullptr;
    }
    Cache->PostEditChange();
    FAssetRegistryModule::AssetCreated(Cache);
    Package->MarkPackageDirty();
    const FString File=FPackageName::LongPackageNameToFilename(Path,FPackageName::GetAssetPackageExtension());
    FSavePackageArgs Args;
    Args.TopLevelFlags=RF_Public|RF_Standalone;
    return UPackage::SavePackage(Package,Cache,*File,Args)?Cache:nullptr;
}

static void Bake()
{
    if (!GEditor || GEditor->PlayWorld) return;
    auto* World=GEditor->GetEditorWorldContext().World();
    if (!World) return;
    UGeometryCache* Cache=Sample();
    if (!Cache)
    {
        UE_LOG(LogTemp,Error,TEXT("Strata slide cache bake failed"));
        return;
    }
    const FScopedTransaction Transaction(NSLOCTEXT("Strata","BakeSlide","Assign landslide cache"));
    int32 Assigned=0;
    for (TActorIterator<ASDExpansionSite> It(World); It; ++It)
    {
        if (It->Backend!=ESDExpansionBackend::Landslide || !It->SlideCache.IsNull()) continue;
        It->Modify();
        It->SlideCache=Cache;
        It->MarkPackageDirty();
        ++Assigned;
    }
    UE_LOG(LogTemp,Display,TEXT("Strata slide cache %s assigned=%d"),*Cache->GetPathName(),Assigned);
}

static FAutoConsoleCommand BakeSlide(TEXT("Strata.BakeSlide"),TEXT("Create the sample geometry cache and assign unconfigured slides in this map."),FConsoleCommandDelegate::CreateStatic(&Bake));
}
