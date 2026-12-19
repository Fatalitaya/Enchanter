#pragma once
#include "Subsystems/WorldSubsystem.h"
#include "Tasks/Pipe.h"
#include "Components/ActorComponent.h"
#include "SDSnapshot.h"
#include "SDWorldSubsystem.h"
#include "SDJournal.generated.h"

namespace SD
{
    SDNET_API TArray<uint8> FrameRecord(int64 Serial, const TArray<uint8>& Payload);
    SDNET_API int32 ReadRecords(const TArray<uint8>& Bytes, int64& Serial, TArray<uint8>& Last);
}

UCLASS()
class SDNET_API USDRepairChannel final : public UActorComponent
{
    GENERATED_BODY()
public:
    USDRepairChannel();
    void Request(ASDRegionBase* Region, FGuid Epoch);
    bool Take(ASDRegionBase* Region, FGuid& Epoch, FSDSnapshot& Out);
private:
    UFUNCTION(Server, Reliable) void ServerRecover(ASDRegionBase* Region, FGuid Epoch, FGuid Token);
    UFUNCTION(Client, Reliable) void ClientRecover(ASDRegionBase* Region, FGuid Epoch, FGuid Token, const FSDSnapshot& Data);
    double NextRequest = 0;
    double NextResponse = 0;
    FGuid PendingToken;
    FGuid ReplyEpoch;
    TWeakObjectPtr<ASDRegionBase> PendingRegion;
    FSDSnapshot Reply;
};

// Each stream stores full immutable states. Disk persistence is opt-in via -SDSaveSlot=Name.
UCLASS()
class SDNET_API USDJournal final : public UWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual bool DoesSupportWorldType(EWorldType::Type Type) const override;
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;
    virtual void Deinitialize() override;
    bool Read(const FString& Key, TArray<uint8>& Out);
    void Commit(const FString& Key, const TArray<uint8>& Bytes);
private:
    struct FStream
    {
        TArray<uint8> Bytes;
        int64 Serial = 0;
        bool bCompact = false;
        bool bFailed = false;
    };
    TMap<FString,FStream> Streams;
    FString Root;
    UE::Tasks::FPipe Writes{TEXT("SDJournalWrites")};
    FString FileFor(const FString& Key) const;
    void AttachChannel(AActor* Actor);
    FDelegateHandle SpawnHandle;
};
