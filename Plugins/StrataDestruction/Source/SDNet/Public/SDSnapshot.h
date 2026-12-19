#pragma once
#include "TileStore.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "SDSnapshot.generated.h"

USTRUCT()
struct SDNET_API FSDSnapshot
{
    GENERATED_BODY()
    UPROPERTY() TArray<uint8> Bytes;
    bool NetSerialize(FArchive& Ar, UPackageMap*, bool& bSuccess);
    void Encode(const SD::FTileStore& Data, int32 Side, uint32 Manifest, int64 Revision);
    bool Decode(SD::FTileStore& Data, int32 Side, uint32 Manifest, int64& Revision) const;
};

template<> struct TStructOpsTypeTraits<FSDSnapshot> : TStructOpsTypeTraitsBase2<FSDSnapshot>
{
    enum { WithNetSerializer = true };
};

// Self-contained latest baseline. Fast Array retains dirty entries per connection
// until acknowledged, including clients that join after the transaction.
USTRUCT()
struct SDNET_API FSDFragment : public FFastArraySerializerItem
{
    GENERATED_BODY()
    UPROPERTY() FGuid Epoch;
    UPROPERTY() int64 Revision = 0;
    UPROPERTY() uint32 Manifest = 0;
    UPROPERTY() uint32 Digest = 0;
    UPROPERTY() uint32 CRC = 0;
    UPROPERTY() uint16 Length = 0;
    UPROPERTY() uint8 Index = 0;
    // Only fragment zero carries the immutable slice of all required fragment revisions.
    UPROPERTY() TArray<int64> Members;
    UPROPERTY() TArray<uint8> Payload;
};

USTRUCT()
struct SDNET_API FSDDirectory : public FFastArraySerializer
{
    GENERATED_BODY()
    static constexpr int32 Chunk = 896;
    static constexpr int32 Limit = 32800;
    UPROPERTY() TArray<FSDFragment> Items;
    bool bChanged = false;
    int64 BaseRev = 0;
    int64 Latest() const;
    int64 BaseForKey(int32 Key) const;
    TArray<TPair<int32,int64>> History;
    void Publish(const FSDSnapshot& Source, FGuid Epoch, uint32 Manifest, int64 Revision);
    bool Assemble(FSDSnapshot& Target, FGuid& Epoch, uint32 Manifest, int64 Current) const;
    void PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters&) { bChanged = true; }
    bool NetDeltaSerialize(FNetDeltaSerializeInfo& Params);
};

template<> struct TStructOpsTypeTraits<FSDDirectory> : TStructOpsTypeTraitsBase2<FSDDirectory>
{
    enum { WithNetDeltaSerializer = true };
};
