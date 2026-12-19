#pragma once

#include "CoreMinimal.h"

namespace SD
{
constexpr int32 Cells = 64;
constexpr int32 SpacingCm = 25;
constexpr int32 TileCm = Cells * SpacingCm;

struct FSurface
{
    double HeightCm;
    FVector Normal;
};

struct FTile
{
    int16 Z[Cells * Cells] = {};
};

class SDCORE_API FTileStore
{
public:
    TMap<FIntPoint, FTile> Tiles;

    // Immutable local base, including the read-only north and east edges.
    TSharedPtr<const TArray<int32>, ESPMode::ThreadSafe> Base;
    int32 Stride = 0;
    int32 Height(FIntPoint P) const
    {
        int32 H = 0;
        if (Base && Stride > 0)
            H = (*Base)[FMath::Clamp(P.Y,0,Stride-1)*Stride + FMath::Clamp(P.X,0,Stride-1)];
        return H + Read(P);
    }
    FSurface Sample(double Xcm, double Ycm) const;
    static FIntPoint Owner(FIntPoint Sample);
    int16 Read(FIntPoint Sample) const;
};
}