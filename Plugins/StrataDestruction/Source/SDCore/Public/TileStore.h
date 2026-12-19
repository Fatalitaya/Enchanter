#pragma once

#include "CoreMinimal.h"

namespace SD
{
constexpr int32 Cells = 64;
constexpr int32 SpacingCm = 25;
constexpr int32 TileCm = Cells * SpacingCm;

struct FTile
{
    int16 Z[Cells * Cells] = {};
};

class SDCORE_API FTileStore
{
public:
    TMap<FIntPoint, FTile> Tiles;

    // Global sample coordinates, with a read-only flat exterior for M0.
    static FIntPoint Owner(FIntPoint Sample);
    int16 Read(FIntPoint Sample) const;
};
}
