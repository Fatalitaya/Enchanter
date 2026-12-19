#include "Stamp.h"

namespace SD
{
static int64 RoundDiv(int64 N, int64 D)
{
    return N < 0 ? -((-N + D/2) / D) : (N + D/2) / D;
}

static int64 Delta(int64 A, int32 Height, int16 Z, const FStamp& Stamp, FRule Rule)
{
    constexpr int64 Q = 10000;
    const int64 R = Stamp.RadiusCm;
    if (Stamp.Protection == EProtection::NoDig || Rule.Mode == EProtection::NoDig)
        return 0;


    if (A >= R*R)
        return 0;

    const int64 S = RoundDiv(A*Q, R*R);
    int64 V;
    if (Stamp.Tool == EBrush::Grade || Stamp.Tool == EBrush::Fill)
    {
        V = RoundDiv((int64(Stamp.TargetMm)-Height)*(Q-S)*(Q-S),Q*Q);
        if (V < 0 && (Stamp.Tool == EBrush::Fill || Stamp.Protection == EProtection::UpOnly ||
            Rule.Mode == EProtection::UpOnly)) return 0;
        V = FMath::Clamp<int64>(V,-Stamp.DepthMm,Stamp.RimMm);
    }
    else if (S <= 4900)
    {
        if (Stamp.Protection == EProtection::UpOnly || Rule.Mode == EProtection::UpOnly)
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
    V = RoundDiv(V*Rule.Weight, Q);
    const int32 Limit = V < 0 ? Rule.Down : Rule.Up;
    if (!Limit) return 0;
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

    if (Stamp.PathCm.Num()>64 || FMath::Abs(int64(Stamp.TargetMm))>10000000) return -1;
    // Squared distance to the closest segment. Round just once, including at joins.
    auto DistanceSq = [&](FIntPoint P)
    {
        int64 Best = int64(Stamp.RadiusCm)*Stamp.RadiusCm;
        FIntPoint A = Stamp.CenterCm;
        for (int32 N=0; N<FMath::Max(1,Stamp.PathCm.Num()); ++N)
        {
            FIntPoint B = Stamp.PathCm.IsEmpty() ? A : Stamp.PathCm[N];
            const int64 X = int64(P.X)*SpacingCm-A.X, Y = int64(P.Y)*SpacingCm-A.Y;
            const int64 DX = int64(B.X)-A.X, DY = int64(B.Y)-A.Y;
            A=B;
            if (FMath::Abs(DX)>12800 || FMath::Abs(DY)>12800 ||
                FMath::Abs(X)>16000 || FMath::Abs(Y)>16000) continue;
            const int64 L=DX*DX+DY*DY, Dot=X*DX+Y*DY;
            const int64 Cross=X*DY-Y*DX;
            const int64 D=Dot<=0 ? X*X+Y*Y : Dot>=L ? (X-DX)*(X-DX)+(Y-DY)*(Y-DY) : RoundDiv(Cross*Cross,L);
            Best=FMath::Min(Best,D);
        }
        return Best;
    };
    struct FChange { int32 DeltaMm; FRule Rule; };
    TMap<FIntPoint, FChange> Changes;
    for (const auto& Pair : Store.Tiles)
    {
        if (FMath::Abs(int64(Pair.Key.X)) > MAX_int32 / TileCm ||
            FMath::Abs(int64(Pair.Key.Y)) > MAX_int32 / TileCm)
            return -1;
        for (int32 I = 0; I < Cells*Cells; ++I)
        {
            const FIntPoint P = Pair.Key * Cells + FIntPoint(I % Cells, I / Cells);
            const int64 Dist = DistanceSq(P);
            if (Dist >= int64(Stamp.RadiusCm)*Stamp.RadiusCm) continue;
            const FRule Rule = Stamp.RuleAt ? Stamp.RuleAt(P) : FRule{};
            if (Rule.Weight < 0 || Rule.Weight > 10000 || Rule.Down < 0 || Rule.Down > 1500 ||
                Rule.Up < 0 || Rule.Up > 350) return -1;
            const int64 D = Delta(Dist,Store.Height(P), Pair.Value.Z[I], Stamp, Rule);
            if (D)
                Changes.Add(P, FChange{int32(D), Rule});
        }
    }

    const FIntPoint Neighbors[] = {{1,0}, {-1,0}, {0,1}, {0,-1}};
    for (int32 K = FMath::Clamp(Stamp.MaxScale,0,8); K > 0; --K)
    {
        auto Candidate = [&](FIntPoint P) -> int16
        {
            const int16 Old = Store.Read(P);
            const FChange* D = Changes.Find(P);
            return D ? int16(FMath::Clamp<int64>(Old + RoundDiv(K * D->DeltaMm, 8), -D->Rule.Down, D->Rule.Up)) : Old;
        };
        bool bValid = true;
        for (const auto& Pair : Changes)
        {
            const FIntPoint A = Pair.Key;
            for (FIntPoint Offset : Neighbors)
            {
                const FIntPoint B = A + Offset;
                if (FMath::Abs(Store.Height(A)-Store.Read(A)+Candidate(A)-(Store.Height(B)-Store.Read(B)+Candidate(B))) >
                    FMath::Max(250, FMath::Abs(Store.Height(A)-Store.Height(B))))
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