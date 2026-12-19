#include "SDAssets.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "GeometryCollection/GeometryCollection.h"
#include "GeometryCollection/GeometryCollectionClusteringUtility.h"
#include "GeometryCollection/GeometryCollectionEngineConversion.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace SDPierBake
{
static UGeometryCollection* CreatePier()
{
    const FString PackagePath=TEXT("/Game/StrataDestruction/Presets/GC_SD_Pier");
    if (FPackageName::DoesPackageExist(PackagePath))
        return LoadObject<UGeometryCollection>(nullptr,*(PackagePath+TEXT(".GC_SD_Pier")));
    UStaticMesh* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
    UMaterialInterface* Stone=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Enchanter/TestYard/M_Concrete.M_Concrete"));
    UMaterialInterface* Granite=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Enchanter/TestYard/M_Granite.M_Granite"));
    if (!Cube || !Stone || !Granite) return nullptr;
    UPackage* Package=CreatePackage(*PackagePath);
    auto* Collection=NewObject<UGeometryCollection>(Package,TEXT("GC_SD_Pier"),RF_Public|RF_Standalone|RF_Transactional);
    // The intact pier is a unit cube scaled by its actor. Alternate joint directions each course.
    for (int32 Course=0; Course<4; ++Course)
        for (int32 Sign : {-1,1})
        {
            const bool AlongX=(Course%2)==0;
            const FVector Center(AlongX ? Sign*25.0 : 0.0,AlongX ? 0.0 : Sign*25.0,Course*25.0-37.5);
            const FVector Scale(AlongX ? 0.5 : 1.0,AlongX ? 1.0 : 0.5,0.25);
            const FTransform Transform(FQuat::Identity,Center,Scale);
            UMaterialInterface* Material=(Course==1 || Course==3) && Sign==1 ? Granite : Stone;
            const TArray<UMaterialInterface*> Materials={Material};
            if (!FGeometryCollectionEngineConversion::AppendStaticMesh(Cube,Materials,Transform,Collection,false,false))
                return nullptr;
            Collection->GeometrySource.Emplace(FSoftObjectPath(Cube),Transform,TArray<TObjectPtr<UMaterialInterface>>{Material});
        }
    Collection->InitializeMaterials(false);
    auto* Data=Collection->GetGeometryCollection().Get();
    if (!Data || Data->NumElements(FGeometryCollection::TransformGroup)!=8) return nullptr;
    using FCluster=FGeometryCollectionClusteringUtility;
    FCluster::ClusterAllBonesUnderNewRoot(Data,TEXT("Pier"));
    TArray<int32> Roots;
    FCluster::GetRootBones(Data,Roots);
    if (Roots.Num()!=1) return nullptr;
    FCluster::ClusterBonesUnderNewNodeWithParent(Data,Roots[0],{0,1,2,3},true);
    FCluster::ClusterBonesUnderNewNodeWithParent(Data,Roots[0],{4,5,6,7},true);
    FCluster::UpdateHierarchyLevelOfChildren(Data,Roots[0]);
    Collection->EnableClustering=true;
    Collection->bUseSizeSpecificDamageThreshold=false;
    Collection->DamageThreshold={100000.f,180000.f};
    Collection->InvalidateCollection();
    Collection->UpdateConvexGeometryIfMissing();
    Collection->CreateSimulationDataIfNeeded();
    Collection->RebuildRenderData();
    FAssetRegistryModule::AssetCreated(Collection);
    Package->MarkPackageDirty();
    const FString Filename=FPackageName::LongPackageNameToFilename(PackagePath,FPackageName::GetAssetPackageExtension());
    FSavePackageArgs Args;
    Args.TopLevelFlags=RF_Public|RF_Standalone;
    return UPackage::SavePackage(Package,Collection,*Filename,Args) ? Collection : nullptr;
}

static void Bake()
{
    if (!GEditor || GEditor->PlayWorld) return;
    USDStructureAsset* Frame=LoadObject<USDStructureAsset>(nullptr,
        TEXT("/Game/StrataDestruction/Presets/DA_SD_Frame.DA_SD_Frame"));
    if (!Frame || !Frame->Parts.ContainsByPredicate([](const FSDPartDefinition& P){ return P.PartId==TEXT("LeftPier"); }) ||
        !Frame->Parts.ContainsByPredicate([](const FSDPartDefinition& P){ return P.PartId==TEXT("RightPier"); }))
    {
        UE_LOG(LogTemp,Error,TEXT("SD.BakePier requires DA_SD_Frame and both pier parts"));
        return;
    }
    UGeometryCollection* Collection=CreatePier();
    if (!Collection || Collection->GetRootIndex()<0 || Collection->NumElements(TEXT("Transform"))!=11)
    {
        UE_LOG(LogTemp,Error,TEXT("SD.BakePier invalid generated collection"));
        return;
    }
    const FScopedTransaction Tx(NSLOCTEXT("Strata","BindPier","绑定桥墩破碎资产"));
    int32 Bound=0;
    for (auto& Part : Frame->Parts)
    {
        if (Part.PartId!=TEXT("LeftPier") && Part.PartId!=TEXT("RightPier")) continue;
        if (!Part.Collection.IsNull() && Part.Collection.ToSoftObjectPath()!=FSoftObjectPath(Collection)) continue;
        if (Part.Collection.IsNull() || Part.ClusterIndex!=Collection->GetRootIndex())
        {
            Frame->Modify();
            Part.Collection=Collection;
            Part.ClusterIndex=Collection->GetRootIndex();
            Frame->MarkPackageDirty();
        }
        ++Bound;
    }
    UE_LOG(LogTemp,Display,TEXT("SD.BakePier pieces=8 root=%d bound=%d"),Collection->GetRootIndex(),Bound);
}

static FAutoConsoleCommand BakeCommand(TEXT("SD.BakePier"),TEXT("Create the sample pier collection and bind DA_SD_Frame"),
    FConsoleCommandDelegate::CreateStatic(Bake));
}
