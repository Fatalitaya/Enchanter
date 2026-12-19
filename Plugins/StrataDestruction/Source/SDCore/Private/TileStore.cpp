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
}
