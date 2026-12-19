#pragma once
#include "SDRegionHost.h"
#include "SDDestructibleTerrain.generated.h"

/** Placeable terrain. Leave ZoneId empty for an automatic instance name. */
UCLASS(Blueprintable, BlueprintType)
class SDTERRAIN_API ASDDestructibleTerrain : public ASDRegionHost
{
    GENERATED_BODY()
public:
    ASDDestructibleTerrain();
};