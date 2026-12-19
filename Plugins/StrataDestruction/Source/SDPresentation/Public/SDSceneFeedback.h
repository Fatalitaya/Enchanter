#pragma once
#include "SDWorldSubsystem.h"
#include "SDSceneFeedback.generated.h"

// Client-side only. Spawned from a soft class on the example maps.
UCLASS(Blueprintable)
class SDPRESENTATION_API ASDSceneFeedback : public AActor
{
    GENERATED_BODY()
public:
    ASDSceneFeedback();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void Tick(float Delta) override;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Strata") TObjectPtr<class USDImpactFeedback> Listener;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Strata") TObjectPtr<class UInstancedStaticMeshComponent> Dust;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Strata") TObjectPtr<class UInstancedStaticMeshComponent> Chips;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata") TObjectPtr<class UMaterialInterface> DustMaterial;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata") TObjectPtr<class UMaterialInterface> StoneMaterial;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata") TObjectPtr<class USoundBase> Sound;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata") TObjectPtr<class UNiagaraDataChannelAsset> EventChannel;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata") TObjectPtr<class UNiagaraSystem> NiagaraDust;
private:
    struct FBurst { FVector Position; float Age,Strength; int32 Seed; };
    TArray<FBurst> Bursts;
    UFUNCTION() void AddBurst(FSDPresentationEvent Event);
};