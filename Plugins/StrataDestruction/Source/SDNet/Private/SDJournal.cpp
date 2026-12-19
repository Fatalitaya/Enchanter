#include "SDJournal.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace
{
    constexpr uint32 RecordSchema = 0x014A4453;
    constexpr uint32 CommitFlag = 0xC01117ED;
    constexpr int32 MaxRecord = 1024*1024;
    constexpr int32 MaxJournal = 64*(MaxRecord+24);
}

TArray<uint8> SD::FrameRecord(int64 Serial, const TArray<uint8>& Payload)
{
    TArray<uint8> Out;
    if (Payload.IsEmpty() || Payload.Num() > MaxRecord || Serial <= 0) return Out;
    FMemoryWriter Writer(Out);
    uint32 Magic = RecordSchema, End = CommitFlag;
    int32 Size = Payload.Num();
    Writer << Magic << Size << Serial;
    Writer.Serialize(const_cast<uint8*>(Payload.GetData()),Size);
    uint32 CRC = FCrc::MemCrc32(Out.GetData(),Out.Num());
    Writer << CRC << End;
    return Out;
}

int32 SD::ReadRecords(const TArray<uint8>& Bytes, int64& Serial, TArray<uint8>& Last)
{
    FMemoryReader Reader(Bytes);
    int32 Good = 0;
    while (Bytes.Num()-Good >= 24)
    {
        uint32 Magic = 0, CRC = 0, End = 0;
        int32 Size = 0;
        int64 Next = 0;
        Reader << Magic << Size << Next;
        if (Magic != RecordSchema || Size <= 0 || Size > MaxRecord || Size > Bytes.Num()-Good-24 ||
            Next <= Serial || (Good && Next-Serial != 1)) break;
        Reader.Seek(Good+16+Size);
        Reader << CRC << End;
        if (Reader.IsError() || End != CommitFlag || CRC != FCrc::MemCrc32(Bytes.GetData()+Good,16+Size)) break;
        Last.Reset();
        Last.Append(Bytes.GetData()+Good+16,Size);
        Serial = Next;
        Good += 24+Size;
    }
    return Good;
}

bool USDJournal::DoesSupportWorldType(EWorldType::Type Type) const
{
    return Type == EWorldType::Game || Type == EWorldType::PIE;
}

void USDJournal::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    FString Slot;
    if (!FParse::Value(FCommandLine::Get(),TEXT("SDSaveSlot="),Slot)) return;
    if (Slot.IsEmpty() || Slot.Len()>48 || FPaths::MakeValidFileName(Slot) != Slot || Slot.Contains(TEXT("..")))
    {
        UE_LOG(LogTemp,Error,TEXT("SD invalid save slot"));
        return;
    }
    Root = FPaths::ProjectSavedDir()/TEXT("Strata")/Slot/FPaths::MakeValidFileName(GetWorld()->GetPackage()->GetName(),TEXT('_'));
    IFileManager::Get().MakeDirectory(*Root,true);
}

FString USDJournal::FileFor(const FString& Key) const
{
    return Root/FString::Printf(TEXT("%.80s-%08x.sdj"),*FPaths::MakeValidFileName(Key,TEXT('_')),FCrc::StrCrc32(*Key));
}

bool USDJournal::Read(const FString& Key, TArray<uint8>& Out)
{
    if (GetWorld()->GetNetMode() == NM_Client) return false;
    if (!Streams.Contains(Key))
    {
        auto& Stream = Streams.Add(Key);
        if (!Root.IsEmpty())
        {
            const FString Name = FileFor(Key);
            if (IFileManager::Get().FileExists(*Name))
            {
                TArray<uint8> Data;
                Stream.bFailed = IFileManager::Get().FileSize(*Name)>MaxJournal ||
                    !FFileHelper::LoadFileToArray(Data,*Name);
                const int32 Good = Stream.bFailed ? 0 : SD::ReadRecords(Data,Stream.Serial,Stream.Bytes);
                Stream.bFailed |= Good == 0;
                Stream.bCompact = Good != Data.Num();
                if (Stream.bFailed)
                {
                    UE_LOG(LogTemp,Error,TEXT("SD rejected damaged journal %s"),*Key);
                }
                else if (Stream.bCompact)
                {
                    UE_LOG(LogTemp,Warning,TEXT("SD recovered %s through %lld"),*Key,Stream.Serial);
                }
            }
        }
    }
    const auto& Stream = Streams.FindChecked(Key);
    Out = Stream.Bytes;
    return !Stream.bFailed;
}

void USDJournal::Commit(const FString& Key, const TArray<uint8>& Bytes)
{
    if (Bytes.IsEmpty() || Bytes.Num()>MaxRecord || GetWorld()->GetNetMode()==NM_Client) return;
    TArray<uint8> Unused;
    if (!Streams.Contains(Key) && !Read(Key,Unused)) return;
    auto& Stream = Streams.FindChecked(Key);
    if (Stream.bFailed || Stream.Bytes == Bytes) return;
    Stream.Bytes = Bytes;
    if (Root.IsEmpty()) return;
    const int64 Serial = ++Stream.Serial;
    const bool Compact = Stream.bCompact || Serial%64==1;
    Stream.bCompact = false;
    Writes.Launch(UE_SOURCE_LOCATION,[Name=FileFor(Key),Payload=Bytes,Serial,Compact]()
    {
        const TArray<uint8> Frame = SD::FrameRecord(Serial,Payload);
        bool Ok;
        if (Compact)
        {
            const FString Temp = Name+TEXT(".tmp");
            TArray<uint8> Check;
            Ok = FFileHelper::SaveArrayToFile(Frame,*Temp) && FFileHelper::LoadFileToArray(Check,*Temp) &&
                Check == Frame && IFileManager::Get().Move(*Name,*Temp,true);
        }
        else Ok = FFileHelper::SaveArrayToFile(Frame,*Name,&IFileManager::Get(),FILEWRITE_Append);
        if (!Ok) UE_LOG(LogTemp,Error,TEXT("SD failed to persist %s at %lld"),*Name,Serial);
    });
}

void USDJournal::Deinitialize()
{
    if (SpawnHandle.IsValid()) GetWorld()->RemoveOnActorSpawnedHandler(SpawnHandle);
    Writes.WaitUntilEmpty();
    Streams.Reset();
    Super::Deinitialize();
}

void USDJournal::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
    if (InWorld.GetNetMode()==NM_Client || InWorld.GetNetMode()==NM_Standalone) return;
    SpawnHandle = InWorld.AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this,&USDJournal::AttachChannel));
    for (TActorIterator<APlayerController> It(&InWorld); It; ++It) AttachChannel(*It);
}

void USDJournal::AttachChannel(AActor* Actor)
{
    if (Actor && Actor->IsA<APlayerController>() && Actor->HasAuthority() && !Actor->FindComponentByClass<USDRepairChannel>())
        NewObject<USDRepairChannel>(Actor)->RegisterComponent();
}

USDRepairChannel::USDRepairChannel()
{
    SetIsReplicatedByDefault(true);
}

void USDRepairChannel::Request(ASDRegionBase* Region, FGuid Epoch)
{
    const double Now = FPlatformTime::Seconds();
    if (Now < NextRequest || GetWorld()->IsPlayingReplay()) return;
    NextRequest = Now+1.0;
    PendingToken = FGuid::NewGuid();
    PendingRegion = Region;
    Reply.Bytes.Reset();
    ServerRecover(Region,Epoch,PendingToken);
}

void USDRepairChannel::ServerRecover_Implementation(ASDRegionBase* Region, FGuid Epoch, FGuid Token)
{
    const double Now = FPlatformTime::Seconds();
    if (Now < NextResponse) return;
    NextResponse = Now+0.75;
    auto* PC = Cast<APlayerController>(GetOwner());
    auto* State = GetWorld()->GetSubsystem<USDWorldSubsystem>();
    if (!State || !PC || !Token.IsValid() || !IsValid(Region) || Region->GetWorld()!=GetWorld() ||
        (Epoch.IsValid() && State->GetEpoch()!=Epoch) || !Region->GetIsReplicated() ||
        !Region->IsNetRelevantFor(PC,PC->GetViewTarget(),PC->GetFocalLocation())) return;
    const auto* Data = State->Snapshots.Find(Region->ZoneId);
    if (!Data || Data->IsEmpty() || Data->Num()>FSDDirectory::Limit) return;
    FSDSnapshot Snapshot;
    Snapshot.Bytes = *Data;
    ClientRecover(Region,State->GetEpoch(),Token,Snapshot);
}

void USDRepairChannel::ClientRecover_Implementation(ASDRegionBase* Region, FGuid Epoch, FGuid Token, const FSDSnapshot& Data)
{
    if (Token != PendingToken || !Region || PendingRegion.Get()!=Region || !Epoch.IsValid()) return;
    ReplyEpoch = Epoch;
    Reply = Data;
    PendingToken.Invalidate();
}

bool USDRepairChannel::Take(ASDRegionBase* Region, FGuid& Epoch, FSDSnapshot& Out)
{
    if (PendingRegion.Get()!=Region || Reply.Bytes.IsEmpty() || (Epoch.IsValid() && Epoch != ReplyEpoch)) return false;
    Epoch = ReplyEpoch;
    Out.Bytes = MoveTemp(Reply.Bytes);
    PendingRegion.Reset();
    UE_LOG(LogTemp,Display,TEXT("SD recovered region %s"),*Region->ZoneId.ToString());
    return true;
}
