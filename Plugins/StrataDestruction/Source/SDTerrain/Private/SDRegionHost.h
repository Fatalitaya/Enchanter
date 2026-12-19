#pragma once

#include "GameFramework/Actor.h"
#include "TileStore.h"
#include "SDRegionHost.generated.h"

class UDynamicMeshComponent;

// M0 fixture: flat tile on the first tick, crater on the second.
UCLASS()
class SDTERRAIN_API ASDRegionHost final : public AActor
{
    GENERATED_BODY()

public:
    ASDRegionHost();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    UPROPERTY()
    TObjectPtr<UDynamicMeshComponent> Active;

    UPROPERTY()
    TObjectPtr<UDynamicMeshComponent> Staging;

    SD::FTileStore Committed;
    uint64 Generation = 1;
    int32 Revision = 0;
};
