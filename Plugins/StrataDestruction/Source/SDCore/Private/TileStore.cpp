#include "TileStore.h"

namespace SD
{
FIntPoint FTileStore::Owner(FIntPoint Sample)
{
    auto FloorTile = [](int32 I) { return I / Cells - (I % Cells < 0); };
    return {FloorTile(Sample.X), FloorTile(Sample.Y)};
}

int16 FTileStore::Read(FIntPoint Sample) const
{
    const FIntPoint Key = Owner(Sample);
    const FIntPoint Local = Sample - Key * Cells;
    const FTile* Tile = Tiles.Find(Key);
    return Tile ? Tile->Z[Local.Y * Cells + Local.X] : 0;
}

FSurface FTileStore::Sample(double Xcm, double Ycm) const
{
    const double X = Xcm / SpacingCm, Y = Ycm / SpacingCm;
    const FIntPoint P(FMath::FloorToInt(X), FMath::FloorToInt(Y));
    const double U = X - P.X, V = Y - P.Y;
    const double A = Height(P), D = Height(P + FIntPoint(1,1));
    const double B = Height(P + FIntPoint(1,0)), C = Height(P + FIntPoint(0,1));
    const double DX = U >= V ? B-A : D-C;
    const double DY = U >= V ? D-B : C-A;
    return {(A + DX*U + DY*V)*0.1, FVector(-DX, -DY, SpacingCm*10).GetSafeNormal()};
}
}