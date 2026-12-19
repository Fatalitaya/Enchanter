#include "Stamp.h"
#include "Misc/AutomationTest.h"
#include "Misc/Crc.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDStampTest, "StrataDestruction.Core.G01",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDStampTest::RunTest(const FString&)
{
    using namespace SD;
    const FIntPoint Keys[] = {{-1,-1}, {0,-1}, {-1,0}, {0,0}};
    const int32 Counts[] = {179,194,194,210};
    for (int32 Order = 0; Order < 2; ++Order)
    {
        FTileStore Store;
        for (int32 I = 0; I < 4; ++I)
            Store.Tiles.Add(Keys[Order ? 3-I : I]);

        auto Verify = [&](EProtection Mode, int32 Center, int32 Changed, int32 Slope, uint32 CRC)
        {
            FStamp Stamp;
            Stamp.Protection = Mode;
            TestEqual(TEXT("Scale"), ApplyStamp(Store, Stamp), 8);
            TestEqual(TEXT("Center"), int32(Store.Read({0,0})), Center);
            int32 Total = 0;
            int32 MaxSlope = 0;
            TArray<uint8> Bytes;
            for (int32 Y = -16; Y <= 16; ++Y)
                for (int32 X = -16; X <= 16; ++X)
                {
                    const int16 Z = Store.Read({X,Y});
                    Bytes.Add(uint8(Z));
                    Bytes.Add(uint8(uint16(Z) >> 8));
                    Total += (Z != 0);
                    MaxSlope = FMath::Max3(MaxSlope, FMath::Abs(Z-Store.Read({X+1,Y})),
                        FMath::Abs(Z-Store.Read({X,Y+1})));
                }
            TestEqual(TEXT("Count"), Total, Changed);
            TestEqual(TEXT("Slope"), MaxSlope, Slope);
            TestEqual(TEXT("CRC"), FCrc::MemCrc32(Bytes.GetData(), Bytes.Num()), CRC);
        };
        Verify(EProtection::Normal, -900, 777, 124, 0xD9612EF8);
        for (int32 I = 0; I < 4; ++I)
        {
            int32 Count = 0;
            for (int16 Z : Store.Tiles.FindChecked(Keys[I]).Z)
                Count += (Z != 0);
            TestEqual(TEXT("Ownership"), Count, Counts[I]);
        }
        Verify(EProtection::Normal, -1260, 777, 193, 0xBA6B1A6E);
        for (FIntPoint Key : Keys)
            Store.Tiles.Add(Key, FTile{});
        Verify(EProtection::NoDig, 0, 0, 0, 0x6D758995);
        Verify(EProtection::UpOnly, 0, 392, 102, 0x82557C65);
    }
    return true;
}
#endif
