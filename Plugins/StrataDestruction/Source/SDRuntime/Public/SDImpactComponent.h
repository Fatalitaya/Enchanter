#pragma once

#include "Components/ActorComponent.h"
#include "SDWorldSubsystem.h"
#include "SDImpactComponent.generated.h"

/** Add to a projectile and call ImpactAt from a server hit or explosion event. */
UCLASS(Blueprintable, BlueprintType, ClassGroup=(Strata), meta=(BlueprintSpawnableComponent))
class SDRUNTIME_API USDImpactComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|Brush", meta=(ClampMin=1,ClampMax=3200))
    int32 RadiusCm = 400;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|Brush", meta=(ClampMin=0,ClampMax=3000))
    int32 DepthMm = 900;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|Brush", meta=(ClampMin=0,ClampMax=500))
    int32 RimMm = 160;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Strata|Brush")
    ESDProtection Protection = ESDProtection::Normal;

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Strata")
    FSDTicket ImpactAt(FVector WorldPosition, int32 Strength = 100);
private:
    FGuid Source;
    int64 Sequence = 0;
};