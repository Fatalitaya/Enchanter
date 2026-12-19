#pragma once
#include "Components/ActorComponent.h"
#include "SDWorldSubsystem.h"
#include "SDImpactFeedback.generated.h"

class UNiagaraSystem;
class USoundBase;

UCLASS(Blueprintable, BlueprintType, ClassGroup=(Strata),meta=(BlueprintSpawnableComponent))
class SDPRESENTATION_API USDImpactFeedback : public UActorComponent
{
    GENERATED_BODY()
public:
    USDImpactFeedback();
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Strata") TObjectPtr<class UNiagaraDataChannelAsset> Channel;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Strata") TMap<int32,TObjectPtr<UNiagaraSystem>> SurfaceDust;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Strata") TObjectPtr<UNiagaraSystem> Dust;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Strata") TObjectPtr<USoundBase> ImpactSound;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Strata") FName FilterZone;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Strata") float MaxDistanceCm = 8000;
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    UFUNCTION() void Respond(FSDPresentationEvent Event);
    virtual void TickComponent(float Delta,ELevelTick Type,FActorComponentTickFunction* Function) override;
    TArray<FSDPresentationEvent> Pending;
    TArray<FSDPresentationEvent> Seen;
};