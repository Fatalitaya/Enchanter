#include "SupportGraph.h"

TBitArray<> SD::ResolveSupports(const TArray<FSupportPart>& Parts)
{
    TBitArray<> Allowed(true,Parts.Num());
    for (;;)
    {
        TBitArray<> Live(false,Parts.Num());
        bool Changed;
        do
        {
            Changed = false;
            for (int32 I=0; I<Parts.Num(); ++I)
            {
                if (!Allowed[I] || Live[I]) continue;
                bool Connected = Parts[I].Anchored;
                for (const auto& E : Parts[I].Inputs)
                    if (E.Strength > 0 && E.Weight > 0 && Live.IsValidIndex(E.From) && Live[E.From])
                        Connected = true;
                if (Connected) { Live[I] = true; Changed = true; }
            }
        } while (Changed);
        for (int32 I=0; I<Parts.Num(); ++I)
        {
            if (!Live[I] || Parts[I].Anchored) continue;
            int64 Weight = 0;
            for (const auto& E : Parts[I].Inputs)
                if (E.Strength > 0 && E.Weight > 0 && Live.IsValidIndex(E.From) && Live[E.From])
                    Weight += E.Weight;
            if (Weight < Parts[I].Required) { Allowed[I] = false; Changed = true; }
        }
        if (!Changed) return Live;
    }
}