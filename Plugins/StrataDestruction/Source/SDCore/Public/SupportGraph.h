#pragma once
#include "CoreMinimal.h"

namespace SD
{
struct FSupportEdge
{
    int32 From;
    int32 Weight;
    int32 Strength;
};

struct FSupportPart
{
    bool Anchored = false;
    int32 Required = 500;
    TArray<FSupportEdge> Inputs;
};

// Resolve reachability again after each simultaneous threshold removal.
SDCORE_API TBitArray<> ResolveSupports(const TArray<FSupportPart>& Parts);
}