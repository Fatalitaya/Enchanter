#pragma once
#include "Engine/DataAsset.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "SDWorldSubsystem.h"
#include "SDAssets.generated.h"

USTRUCT(BlueprintType)
struct SDRUNTIME_API FSDGroundSample
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) int32 HeightMm = 0;
    UPROPERTY(BlueprintReadOnly) int32 MaterialId = 1;
    UPROPERTY(BlueprintReadOnly) int32 DownMm = 1500;
    UPROPERTY(BlueprintReadOnly) int32 UpMm = 350;
    UPROPERTY(BlueprintReadOnly) int32 Weight = 10000;
    UPROPERTY(BlueprintReadOnly) ESDProtection Protection = ESDProtection::Normal;
};

UCLASS(BlueprintType, meta=(DisplayName="Strata 地表材质"))
class SDRUNTIME_API USDGroundProfile : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Surface") int32 MaterialId = 1;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Surface") FName LandscapeLayer;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Surface") int32 Priority = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Surface", meta=(ClampMin="0",ClampMax="1500",Units="mm")) int32 DownMm = 1500;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Surface", meta=(ClampMin="0",ClampMax="350",Units="mm")) int32 UpMm = 350;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Surface", meta=(ClampMin="0",ClampMax="10000")) int32 Weight = 10000;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Surface", meta=(ClampMin="0",Units="mm")) int32 LayerThicknessMm = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Surface") int32 ExposedMaterialId = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Surface") TSoftObjectPtr<UMaterialInterface> SurfaceMaterial;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Surface") TSoftObjectPtr<UPhysicalMaterial> PhysicalMaterial;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Feedback") TSoftObjectPtr<class USoundBase> ImpactSound;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Feedback") TSoftObjectPtr<class UTexture2D> Mask;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Feedback") bool bRemoveVegetation = true;
};

UCLASS(BlueprintType, meta=(DisplayName="Strata 命中预设"))
class SDRUNTIME_API USDImpactProfile : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Brush") FName ProfileId = TEXT("Default");
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Brush", meta=(ClampMin="1",ClampMax="3200",Units="cm")) int32 RadiusCm = 400;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Brush", meta=(ClampMin="0",ClampMax="3000",Units="mm")) int32 DepthMm = 900;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Brush", meta=(ClampMin="0",ClampMax="500",Units="mm")) int32 RimMm = 160;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Brush") int32 DefaultPercent = 100;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Brush") TMap<int32,int32> ResponsePercent;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Brush") TMap<int32,int32> WidthPercent;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Feedback") float ImpulseNs = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Feedback") float Damage = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Feedback") FName PresentationTag;
};

UCLASS(BlueprintType, meta=(DisplayName="Strata 地图清单"))
class SDRUNTIME_API USDMapManifest : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Bake") FName ZoneId;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Bake") FVector Origin = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Bake") int32 Side = 2;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Bake") int32 SpacingCm = 25;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Bake") int64 BaseHash = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Bake") int32 LayerVersion = 1;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Bake") TArray<TObjectPtr<USDGroundProfile>> Grounds;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Bake") TObjectPtr<USDImpactProfile> Impact;
    // Inclusive borders, row-major. Heights are relative to Origin.Z.
    UPROPERTY(BlueprintReadOnly, Category="Bake") TArray<FSDGroundSample> Samples;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Bake") TArray<int64> TileHashes;
};

USTRUCT(BlueprintType)
struct SDRUNTIME_API FSDPartDefinition
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FGuid Guid;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FName PartId;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bFoundation = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FVector> LocalProbes;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) TMap<FName,int32> Supports;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 RequiredWeight = 500;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ClusterIndex = INDEX_NONE;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UObject> Collection;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<class UStaticMesh> IntactProxy;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<class UStaticMesh> RuinProxy;
};

UCLASS(BlueprintType, meta=(DisplayName="Strata 结构定义"))
class SDRUNTIME_API USDStructureAsset : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Structure") TArray<FSDPartDefinition> Parts;
};

USTRUCT(BlueprintType)
struct SDRUNTIME_API FSDSequenceStage
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float StartSeconds = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float EndSeconds = 1;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<class UStaticMesh> Proxy;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UObject> Cache;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) float CacheDuration = 0;
};

UCLASS(BlueprintType, meta=(DisplayName="Strata 阶段序列"))
class SDRUNTIME_API USDSequenceAsset : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Sequence") FBox Bounds = FBox(ForceInit);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Sequence") TArray<FSDSequenceStage> Stages;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Sequence") TSoftObjectPtr<class UStaticMesh> FinalProxy;
};
