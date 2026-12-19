#include "Stamp.h"

namespace SD
{
static int64 RoundDiv(int64 N, int64 D)
{
    return N < 0 ? -((-N + D/2) / D) : (N + D/2) / D;
}

static int64 Delta(int64 X, int64 Y, int16 Z, const FStamp& Stamp)
{
    constexpr int64 Q = 10000;
    const int64 R = Stamp.RadiusCm;
    if (FMath::Abs(X) >= R || FMath::Abs(Y) >= R || Stamp.Protection == EProtection::NoDig)
        return 0;

    const int64 A = X*X + Y*Y;
    if (A >= R*R)
        return 0;

    const int64 S = RoundDiv(A*Q, R*R);
    int64 V;
    if (S <= 4900)
    {
        if (Stamp.Protection == EProtection::UpOnly)
            return 0;
        const int64 T = 4900 - S;
        V = -RoundDiv(Stamp.DepthMm*T*T, 4900*4900);
    }
    else
    {
        const int64 U = RoundDiv((S-4900)*Q, 5100);
        const int64 P = U*(Q-U);
        V = RoundDiv(16*Stamp.RimMm*P*P, Q*Q*Q*Q);
    }

    V = RoundDiv(V*Stamp.Weight, Q);
    const int32 Limit = V < 0 ? 1500 : 350;
    const int32 Used = FMath::Max(0, V < 0 ? -Z : int32(Z));
    return RoundDiv(V*FMath::Max(0, Limit-Used), Limit);
}

int32 ApplyStamp(FTileStore& Store, const FStamp& Stamp)
{
    if (!FMath::IsWithinInclusive(Stamp.RadiusCm, 1, 3200) ||
        !FMath::IsWithinInclusive(Stamp.DepthMm, 0, 3000) ||
        !FMath::IsWithinInclusive(Stamp.RimMm, 0, 500) ||
        !FMath::IsWithinInclusive(Stamp.Weight, 0, 10000))
        return -1;

    TMap<FIntPoint, int32> Changes;
    for (const auto& Pair : Store.Tiles)
    {
        if (FMath::Abs(int64(Pair.Key.X)) > MAX_int32 / TileCm ||
            FMath::Abs(int64(Pair.Key.Y)) > MAX_int32 / TileCm)
            return -1;
        for (int32 I = 0; I < Cells*Cells; ++I)
        {
            const FIntPoint P = Pair.Key * Cells + FIntPoint(I % Cells, I / Cells);
            const int64 D = Delta(int64(P.X)*SpacingCm - Stamp.CenterCm.X,
                int64(P.Y)*SpacingCm - Stamp.CenterCm.Y, Pair.Value.Z[I], Stamp);
            if (D)
                Changes.Add(P, int32(D));
        }
    }

    const FIntPoint Neighbors[] = {{1,0}, {-1,0}, {0,1}, {0,-1}};
    for (int32 K = 8; K > 0; --K)
    {
        auto Candidate = [&](FIntPoint P) -> int16
        {
            const int16 Old = Store.Read(P);
            const int32* D = Changes.Find(P);
            return D ? int16(FMath::Clamp<int64>(Old + RoundDiv(K * *D, 8), -1500, 350)) : Old;
        };
        bool bValid = true;
        for (const auto& Pair : Changes)
        {
            const FIntPoint A = Pair.Key;
            for (FIntPoint Offset : Neighbors)
            {
                const FIntPoint B = A + Offset;
                if (FMath::Abs(Candidate(A)-Candidate(B)) >
                    FMath::Max(250, FMath::Abs(Store.Read(A)-Store.Read(B))))
                {
                    bValid = false;
                    break;
                }
            }
            if (!bValid)
                break;
        }
        if (bValid)
        {
            for (const auto& Pair : Changes)
            {
                const FIntPoint Key = Store.Owner(Pair.Key);
                const FIntPoint Local = Pair.Key - Key * Cells;
                Store.Tiles.FindChecked(Key).Z[Local.Y * Cells + Local.X] = Candidate(Pair.Key);
            }
            return K;
        }
    }
    return 0;
}
}
