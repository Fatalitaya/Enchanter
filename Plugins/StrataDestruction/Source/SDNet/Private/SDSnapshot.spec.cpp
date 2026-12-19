#include "SDSnapshot.h"
#include "SDJournal.h"
#include "Stamp.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDSnapshotTest, "StrataDestruction.Net.Snapshot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDSnapshotTest::RunTest(const FString&)
{
    SD::FTileStore Data, Loaded;
    for (int32 I=0; I<4; ++I) Data.Tiles.Add({I%2,I/2});
    SD::FStamp Stamp;
    Stamp.CenterCm = {1600,1600};
    SD::ApplyStamp(Data,Stamp);
    FSDSnapshot First, Second;
    First.Encode(Data,2,123,7);
    SD::ApplyStamp(Data,Stamp);
    for (int16& Z : Data.Tiles.FindChecked({0,0}).Z) Z = -50;
    Second.Encode(Data,2,123,8);
    int64 Rev = 0;
    TestFalse(TEXT("manifest"), Second.Decode(Loaded,2,124,Rev));
    TestTrue(TEXT("late join"), Second.Decode(Loaded,2,123,Rev));
    TestFalse(TEXT("duplicate"), Second.Decode(Loaded,2,123,Rev));
    TestFalse(TEXT("stale"), First.Decode(Loaded,2,123,Rev));
    TestEqual(TEXT("revision"),Rev,int64(8));
    for (const auto& Pair : Data.Tiles)
        TestTrue(TEXT("page"), FMemory::Memcmp(Pair.Value.Z, Loaded.Tiles.FindChecked(Pair.Key).Z,8192)==0);
    Second.Encode(Data,2,123,9);
    Second.Bytes.Last() ^= 1;
    TestFalse(TEXT("CRC"), Second.Decode(Loaded,2,123,Rev));
    Second.Bytes.SetNum(23);
    TestFalse(TEXT("short"), Second.Decode(Loaded,2,123,Rev));
    TestEqual(TEXT("retained"),Rev,int64(8));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDFragmentsTest, "StrataDestruction.Net.FragmentRecovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSDFragmentsTest::RunTest(const FString&)
{
    SD::FTileStore Data;
    for (int32 I=0; I<4; ++I)
        for (int16& Z : Data.Tiles.Add({I%2,I/2}).Z) Z = int16(-50-I);
    FSDSnapshot Source, Target;
    Source.Encode(Data,2,123,91);
    FGuid Epoch = FGuid::NewGuid();
    FGuid Receiver;
    FSDDirectory Directory;
    Directory.Publish(Source,Epoch,123,91);
    TestEqual(TEXT("dense count"),Directory.Items.Num(),37);
    if (Directory.Items.Num()<2) return false;
    for (int32 I=0; I<Directory.Items.Num()/2; ++I)
        Directory.Items.Swap(I,Directory.Items.Num()-1-I);
    auto Missing = Directory.Items.Pop();
    TestFalse(TEXT("no partial install"),Directory.Assemble(Target,Receiver,123,90));
    TestFalse(TEXT("no epoch latch"),Receiver.IsValid());
    Directory.Items.Add(Missing);
    Directory.Items[0].Payload[0] ^= 1;
    TestFalse(TEXT("fragment CRC"),Directory.Assemble(Target,Receiver,123,90));
    Directory.Items[0].Payload[0] ^= 1;
    Directory.Items[1].Revision--;
    TestFalse(TEXT("mixed revisions"),Directory.Assemble(Target,Receiver,123,90));
    Directory.Items[1].Revision++;
    TestTrue(TEXT("repair out of order"),Directory.Assemble(Target,Receiver,123,90));
    TestTrue(TEXT("payload"),Source.Bytes == Target.Bytes && Receiver == Epoch);
    TestFalse(TEXT("replay"),Directory.Assemble(Target,Receiver,123,91));
    Receiver = FGuid::NewGuid();
    TestFalse(TEXT("previous epoch"),Directory.Assemble(Target,Receiver,123,90));
    FSDDirectory Sender;
    Sender.Publish(Source,Epoch,123,91);
    const int32 FirstKey = Sender.ArrayReplicationKey;
    const int32 Unchanged = Sender.Items[3].ReplicationKey;
    Data.Tiles.FindChecked({0,0}).Z[1100] = -77;
    Source.Encode(Data,2,123,92);
    Sender.Publish(Source,Epoch,123,92);
    TestEqual(TEXT("baseline per channel"),Sender.BaseForKey(FirstKey),int64(91));
    TestEqual(TEXT("initial channel"),Sender.BaseForKey(INDEX_NONE),int64(0));
    TestEqual(TEXT("unchanged fragment retained"),Sender.Items[3].ReplicationKey,Unchanged);
    TestEqual(TEXT("only header, payload and footer dirty"),Sender.ArrayReplicationKey-FirstKey,3);
    Sender.BaseRev = Sender.BaseForKey(FirstKey);
    Receiver = Epoch;
    TestFalse(TEXT("request repair on gap"),Sender.Assemble(Target,Receiver,123,90));
    TestTrue(TEXT("delta"),Sender.Assemble(Target,Receiver,123,91));
    TestTrue(TEXT("delta content"),Source.Bytes==Target.Bytes);
    Sender.BaseRev = 0;
    TestTrue(TEXT("new channel snapshot"),Sender.Assemble(Target,Receiver,123,0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDJournalTest, "StrataDestruction.Net.JournalRecovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSDJournalTest::RunTest(const FString&)
{
    const TArray<uint8> A = {1,2,3}, B = {4,5,6,7};
    const auto First = SD::FrameRecord(8,A);
    const auto Second = SD::FrameRecord(9,B);
    for (int32 Cut=0; Cut<=Second.Num(); ++Cut)
    {
        auto Bytes = First;
        Bytes.Append(Second.GetData(),Cut);
        TArray<uint8> State;
        int64 Serial = 0;
        const bool Complete = Cut == Second.Num();
        TestEqual(TEXT("last complete offset"),SD::ReadRecords(Bytes,Serial,State),Complete ? Bytes.Num() : First.Num());
        TestEqual(TEXT("watermark"),Serial,int64(Complete ? 9 : 8));
        TestTrue(TEXT("content"),State == (Complete ? B : A));
    }
    auto Bytes = First;
    Bytes.Append(Second);
    Bytes[First.Num()+16] ^= 1;
    int64 Serial = 0;
    TArray<uint8> State;
    TestEqual(TEXT("bad checksum"),SD::ReadRecords(Bytes,Serial,State),First.Num());
    TestTrue(TEXT("retain previous commit"),Serial==8 && State==A);
    return true;
}
#endif

