#pragma once

#include "TileStore.h"

namespace SD
{
enum class EProtection : uint8 { Normal, UpOnly, NoDig };

struct FStamp
{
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
