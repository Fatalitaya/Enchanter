#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SDExpansionSite.generated.h"

class UDynamicMeshComponent;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class ESDExpansionBackend : uint8
{
    Landslide,
    LooseLayer,
    LocalSDF,
    ChaosHeightField
};

// Local sphere history is a compact, ordered representation of the voxel deltas.
USTRUCT(BlueprintType)
struct SDTERRAIN_API FSDExpansionState
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, SaveGame, Category="Strata") ESDExpansionBackend Backend = ESDExpansionBackend::Landslide;
    UPROPERTY(BlueprintReadOnly, SaveGame, Category="Strata") int32 Revision = 0;
    UPROPERTY(BlueprintReadOnly, SaveGame, Category="Strata") int32 Stage = 0;
    UPROPERTY(BlueprintReadOnly, SaveGame, Category="Strata") double Elapsed = 0;
    UPROPERTY(SaveGame) TArray<FVector4> Cuts;
    UPROPERTY(SaveGame) TArray<int32> Layer;
    UPROPERTY(SaveGame) TArray<FString> Struck;
    bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bSuccess);
};

template<> struct TStructOpsTypeTraits<FSDExpansionState> : TStructOpsTypeTraitsBase2<FSDExpansionState>
{
    enum { WithNetSerializer = true };
};

/** Origin is the low XY corner of a standalone 8 m square. Use unit scale and no rotation. */
UCLASS(Blueprintable)
class SDTERRAIN_API ASDExpansionSite : public AActor
{
    GENERATED_BODY()
public:
    ASDExpansionSite();
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata")
    ESDExpansionBackend Backend = ESDExpansionBackend::Landslide;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata")
    bool bAutoDemo = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata|Landslide", meta=(AllowedClasses="/Script/GeometryCache.GeometryCache"))
    TSoftObjectPtr<UObject> SlideCache;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata|Landslide", meta=(ClampMin="0"))
    float HazardDamage = 25;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata|Loose layer", meta=(ClampMin="5", ClampMax="60"))
    float ReposeDegrees = 30;

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Strata")
    bool TriggerDemo();
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Strata")
    bool DigSphere(FVector WorldCenter, float RadiusCm);
    UFUNCTION(BlueprintCallable, Category="Strata")
    bool ProbeSurface(FVector Start, FVector End, FHitResult& Hit) const;
    UFUNCTION(BlueprintPure, Category="Strata")
    FSDExpansionState CaptureState() const;
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Strata")
    bool RestoreState(const FSDExpansionState& Saved);
    UFUNCTION(BlueprintImplementableEvent, Category="Strata")
    void OnSitePublished(int32 Revision, int32 Stage);
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
private:
    UPROPERTY(ReplicatedUsing=OnRep_Site) FSDExpansionState Site;
    UPROPERTY(Replicated) double StartTime = 0;
    UPROPERTY(Transient) TArray<TObjectPtr<UDynamicMeshComponent>> Bricks;
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Boulder;
    UPROPERTY(Transient) TObjectPtr<USceneComponent> CachePlayer;
    UFUNCTION() void OnRep_Site();
    bool Publish(FSDExpansionState Next);
    bool InstallSite(const FSDExpansionState& Next);
    double Clock() const;
    void PlaySlide();
    void CheckHazard();
    void Persist() const;
    void RunProbe();
    bool bChecked = false;
    int32 Applied = 0;
    double Accumulated = 0;
    bool bDemoPending = false;
    bool bCacheRequested = false;
    bool bPublishing = false;
};
