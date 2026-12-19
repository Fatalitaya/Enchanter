#include "SDSnapshot.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

bool FSDSnapshot::NetSerialize(FArchive& Ar, UPackageMap*, bool& bSuccess)
{
    uint16 Size = uint16(Bytes.Num());
    Ar << Size;
    if (Size > 32800) Ar.SetError();
    if (!Ar.IsError())
    {
        if (Ar.IsLoading()) Bytes.SetNumUninitialized(Size);
        Ar.Serialize(Bytes.GetData(), Size);
    }
    bSuccess = !Ar.IsError();
    return true;
}

// Win64 little endian. Sparse rows refer to the flat baseline, never to a previous packet.
void FSDSnapshot::Encode(const SD::FTileStore& Data, int32 Side, uint32 Manifest, int64 Revision)
{
    check(Side == 1 || Side == 2);
    Bytes.Reset();
    FMemoryWriter Out(Bytes);
    uint32 Magic = 0x014453;
    Out << Magic << Manifest << Revision;
    for (int32 I = 0; I < Side*Side; ++I)
    {
        const auto& Tile = Data.Tiles.FindChecked({I%Side, I/Side});
        TArray<uint8> Runs;
        for (int32 J = 0; J < 4096;)
        {
            if (!Tile.Z[J]) { ++J; continue; }
            const int32 Start = J;
            Runs.Add(J/64);
            Runs.Add(J%64);
            Runs.Add(0);
            const int32 Count = Runs.Num()-1;
            do
            {
                const uint16 V = uint16(Tile.Z[J++]);
                Runs.Add(uint8(V));
                Runs.Add(uint8(V>>8));
                ++Runs[Count];
            } while (J%64 && Tile.Z[J]);
        }
        uint16 Size = uint16(FMath::Min(8192, Runs.Num()));
        Out << Size;
        if (Size == 8192) Out.Serialize(const_cast<int16*>(Tile.Z), Size);
        else if (Size) Out.Serialize(Runs.GetData(), Size);
    }
    uint32 CRC = FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
    Out << CRC;
}

bool FSDSnapshot::Decode(SD::FTileStore& Data, int32 Side, uint32 Manifest, int64& Revision) const
{
    if ((Side != 1 && Side != 2) || Bytes.Num() < 22 || Bytes.Num() > 32800) return false;
    FMemoryReader In(Bytes);
    uint32 Magic = 0, Hash = 0, CRC = 0;
    int64 Rev = 0;
    In << Magic << Hash << Rev;
    if (Magic != 0x014453 || Hash != Manifest || Rev <= Revision) return false;
    SD::FTileStore Temp;
    for (int32 I = 0; I < Side*Side; ++I)
    {
        auto& Tile = Temp.Tiles.Add({I%Side,I/Side});
        uint16 Size = 0;
        In << Size;
        const int64 End = In.Tell()+Size;
        if (In.IsError() || Size > 8192 || End > Bytes.Num()-4) return false;
        if (Size == 8192) In.Serialize(Tile.Z, Size);
        int32 Last = 0;
        while (In.Tell() < End)
        {
            if (End-In.Tell() < 3) return false;
            uint8 Row=0, Col=0, Count=0;
            In << Row << Col << Count;
            const int32 Offset = Row*64+Col;
            if (!Count || Row >= 64 || Col+Count > 64 || Offset < Last || In.Tell()+2*Count > End) return false;
            In.Serialize(Tile.Z+Offset, Count*2);
            Last = Offset+Count;
        }
        for (int16 Z : Tile.Z) if (Z < -1500 || Z > 350) return false;
    }
    In << CRC;
    if (In.IsError() || !In.AtEnd() || CRC != FCrc::MemCrc32(Bytes.GetData(), Bytes.Num()-4)) return false;
    Data = MoveTemp(Temp);
    Revision = Rev;
    return true;
}
int64 FSDDirectory::Latest() const
{
    for (const auto& Part : Items) if (Part.Index==0) return Part.Revision;
    return 0;
}

int64 FSDDirectory::BaseForKey(int32 Key) const
{
    if (Key==INDEX_NONE || Key==0) return 0;
    for (const auto& Pair : History) if (Pair.Key==Key) return Pair.Value;
    return -1;
}

bool FSDDirectory::NetDeltaSerialize(FNetDeltaSerializeInfo& Params)
{
    // UE maintains the previous Fast Array state independently for every actor
    // channel and rolls it back on NAK. Never use the global previous publish here.
    const auto* Old = static_cast<const FNetFastTArrayBaseState*>(Params.OldState);
    const int64 From = Params.Writer && Old && !Old->IDToCLMap.IsEmpty()
        ? BaseForKey(Old->ArrayReplicationKey) : 0;
    if (!FastArrayDeltaSerialize<FSDFragment,FSDDirectory>(Items,Params,*this)) return false;
    // Demo checkpoints are standalone states and may legitimately move backwards.
    if (!Params.bInternalAck && !Params.bUpdateUnmappedObjects && !Params.GatherGuidReferences &&
        !Params.MoveGuidToUnmapped && !Params.bIsInitializingBaseFromDefault)
    {
        if (Params.Writer)
        {
            int64 WireBase = From;
            *Params.Writer << WireBase;
        }
        else if (Params.Reader) *Params.Reader << BaseRev;
    }
    return true;
}

void FSDDirectory::Publish(const FSDSnapshot& Source, FGuid Epoch, uint32 Manifest, int64 Revision)
{
    const int32 Size = Source.Bytes.Num();
    check(Size >= 22 && Size <= Limit);
    const int32 Count = (Size+Chunk-1)/Chunk;
    const uint32 Digest = FCrc::MemCrc32(Source.Bytes.GetData(),Size-4);
    if (Items.Num() > Count) MarkArrayDirty();
    Items.SetNum(Count);
    Items[0].Members.SetNum(Count);
    for (int32 I=0; I<Count; ++I)
    {
        auto& Part = Items[I];
        const int32 N = FMath::Min(Chunk,Size-I*Chunk);
        const uint8* Start = Source.Bytes.GetData()+I*Chunk;
        // Reuse stable IDs and replication keys for unchanged payloads. Fragment
        // zero always changes and contains the new header, digest and dependency list.
        if (I>0 && Part.Epoch==Epoch && Part.Manifest==Manifest && Part.Index==I &&
            Part.Payload.Num()==N && !FMemory::Memcmp(Part.Payload.GetData(),Start,N))
        {
            Items[0].Members[I] = Part.Revision;
            continue;
        }
        Items[0].Members[I] = Revision;
        Part.Epoch = Epoch;
        Part.Revision = Revision;
        Part.Manifest = Manifest;
        Part.Digest = I==0 ? Digest : 0;
        Part.Length = I==0 ? uint16(Size) : 0;
        Part.Index = uint8(I);
        Part.Payload.Reset();
        Part.Payload.Append(Start,N);
        Part.CRC = FCrc::MemCrc32(Part.Payload.GetData(),Part.Payload.Num());
        MarkItemDirty(Part);
    }
    if (History.Num()>=64) History.RemoveAt(0);
    History.Emplace(ArrayReplicationKey,Revision);
}

bool FSDDirectory::Assemble(FSDSnapshot& Target, FGuid& Epoch, uint32 Manifest, int64 Current) const
{
    if (Items.IsEmpty() || BaseRev<0 || (BaseRev && Current!=BaseRev)) return false;
    const auto* Header = Items.FindByPredicate([](const FSDFragment& Item){return Item.Index==0;});
    if (!Header || Header->Members.Num()!=Items.Num()) return false;
    const auto& First = *Header;
    const int32 Size = First.Length;
    if (!First.Epoch.IsValid() || (Epoch.IsValid() && Epoch != First.Epoch) ||
        First.Manifest != Manifest || First.Revision <= Current || Size < 22 || Size > Limit ||
        Items.Num() != (Size+Chunk-1)/Chunk) return false;
    TBitArray<> Seen(false,Items.Num());
    TArray<uint8> Bytes;
    Bytes.SetNumUninitialized(Size);
    for (const auto& Part : Items)
    {
        const int32 Offset = Part.Index*Chunk;
        if (!Seen.IsValidIndex(Part.Index) || Seen[Part.Index] || Part.Revision != First.Members[Part.Index] ||
            Part.Revision<=0 || Part.Revision>First.Revision || Part.Epoch != First.Epoch || Part.Manifest != Manifest ||
            Part.Payload.Num() != FMath::Min(Chunk,Size-Offset) ||
            Part.CRC != FCrc::MemCrc32(Part.Payload.GetData(),Part.Payload.Num())) return false;
        Seen[Part.Index] = true;
        FMemory::Memcpy(Bytes.GetData()+Offset,Part.Payload.GetData(),Part.Payload.Num());
    }
    int64 Inner = 0;
    FMemory::Memcpy(&Inner,Bytes.GetData()+8,sizeof(Inner));
    if (Inner != First.Revision || First.Digest != FCrc::MemCrc32(Bytes.GetData(),Size-4)) return false;
    Target.Bytes = MoveTemp(Bytes);
    Epoch = First.Epoch;
    return true;
}
