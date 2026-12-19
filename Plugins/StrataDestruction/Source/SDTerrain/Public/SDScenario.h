#pragma once
#include "SDRegionHost.h"
#include "SDScenario.generated.h"

UCLASS(Blueprintable)
class SDTERRAIN_API ASDScenario : public AActor
{
    GENERATED_BODY()
public:
    ASDScenario();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void Tick(float Delta) override;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Strata") bool bDrawProbes=false;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Strata") int32 WidthCm=350;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Strata") int32 DepthMm=750;
    UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Strata") ESDBrush Tool=ESDBrush::Trench;
    UFUNCTION(BlueprintCallable,BlueprintAuthorityOnly,Category="Strata") FSDTicket DrawPath(const TArray<FVector>& Points);
private:
    TArray<TWeakObjectPtr<ASDRegionHost>> Hosts;
    FRandomStream Random{1959};
    double Started=0;
    float Warmup=30,Duration=120;
    int32 Issued=0, Accepted=0;
    UFUNCTION() void OnResolved(FSDTicket Ticket,FSDStampRequest Request,int64 Revision);
    TMap<int64,double> Outstanding;
    TArray<double> GameMs, GpuMs, Latencies, TerrainMs;
    int32 HighWater=0, Unchanged=0, Failed=0;
    double OldestMs=0;
    bool Finished=false;
    FString Scenario;
    bool Cross=false;
    FString Capture;
    int32 CaptureFrame=0;
};
