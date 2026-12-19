#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "SDChannelTools.generated.h"

/** Editor-only setup for the sample Niagara impact stream. */
UCLASS()
class SDEDITOR_API USDChannelTools final : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable,Category="Strata|Authoring")
    static FString SetupImpactChannel(UObject* Asset);

    UFUNCTION(BlueprintCallable,Category="Strata|Authoring")
    static FString ReloadImpactSample();
};
