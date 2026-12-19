#pragma once
#include "SDWorldSubsystem.h"
#include "SDSurfaceScatter.generated.h"

class ASDRegionHost;
class UInstancedStaticMeshComponent;

// Stable ID is a grid vertex coordinate inside (ZoneId, LayerId). Never persist an ISM index.
UCLASS(Blueprintable)
class SDTERRAIN_API ASDSurfaceScatter : public AActor
{
    GENERATED_BODY()
public:
    ASDSurfaceScatter();
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata") FName ZoneId=TEXT("Training");
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata") FName LayerId=TEXT("Grass");
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata") int32 Seed=7329;
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata",meta=(ClampMin="2",ClampMax="32")) int32 StepCells=4;
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata",meta=(ClampMin="0",ClampMax="100")) int32 Density=60;
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata") bool bRemoveOnImpact=true;
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata",meta=(ClampMin="1")) int32 RemoveDepthMm=50;
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata",meta=(ClampMin="100")) float NearCm=3500;
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata",meta=(ClampMin="100")) float CullCm=8000;
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata") TObjectPtr<class UStaticMesh> DetailMesh;
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata") TObjectPtr<class UMaterialInterface> DetailMaterial;
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata") FVector Scale=FVector(.065,.065,.22);
    UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Strata") float LiftCm=0;
    UPROPERTY(VisibleAnywhere,BlueprintReadOnly,Category="Strata") TObjectPtr<UInstancedStaticMeshComponent> Instances;
    UFUNCTION(BlueprintPure,Category="Strata") bool IsRemoved(int32 StableId) const;
    UFUNCTION(BlueprintPure,Category="Strata") int32 FindInstance(int32 StableId) const;
    UFUNCTION(BlueprintCallable,Category="Strata") void RefreshDetails();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void Tick(float Delta) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
private:
    UPROPERTY(ReplicatedUsing=OnRep_Mask) TArray<uint8> Removed;
    UFUNCTION() void OnRep_Mask();
    UFUNCTION() void OnImpact(FSDTicket Ticket,FSDStampRequest Request,int64 Revision);
    TWeakObjectPtr<ASDRegionHost> Region;
    TMap<int32,int32> Index;
    int64 LastRevision=0;
    int32 LastLOD=-1;
    bool bDirty=true;
    bool bLoaded=false;
    bool bFailed=false;
    void Rebuild(int32 LOD);
    friend class FSDScatterTest;
};