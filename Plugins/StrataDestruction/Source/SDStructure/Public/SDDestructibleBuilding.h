#pragma once
#include "SDWall.h"
#include "SDDestructibleBuilding.generated.h"

/** A replaceable static mesh with foundation probes and replicated collapse. */
UCLASS(Blueprintable, BlueprintType)
class SDSTRUCTURE_API ASDDestructibleBuilding : public ASDWall
{
    GENERATED_BODY()
public:
    ASDDestructibleBuilding();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Strata|Damage")
    TObjectPtr<class USDDestructibleComponent> Destruction;
};