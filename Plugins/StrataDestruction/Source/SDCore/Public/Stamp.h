#pragma once

#include "TileStore.h"

namespace SD
{
enum class EProtection : uint8 { Normal, UpOnly, NoDig };

struct FRule
{
    EProtection Mode = EProtection::Normal;
    int32 Weight = 10000;
    int32 Down = 1500;
    int32 Up = 350;
};

enum class EBrush : uint8 { Crater, Trench, Rut, Grade, Fill };
struct FStamp
{
    EBrush Tool = EBrush::Crater;
    TArray<FIntPoint> PathCm;
    int32 TargetMm = 0;
    int32 MaxScale = 8;
    TFunction<FRule(FIntPoint)> RuleAt;
    FIntPoint CenterCm = FIntPoint::ZeroValue;
    int32 RadiusCm = 400;
    int32 DepthMm = 900;
    int32 RimMm = 160;
    int32 Weight = 10000;
    EProtection Protection = EProtection::Normal;
};

// Returns the common slope scale (eighths), or -1 for invalid input.
SDCORE_API int32 ApplyStamp(FTileStore& Store, const FStamp& Stamp);
}