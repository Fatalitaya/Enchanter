#include "SDScenario.h"
#include "EngineUtils.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "InputCoreTypes.h"
#include "UnrealClient.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "DynamicRHI.h"
#include "RenderTimer.h"

ASDScenario::ASDScenario()
{
    PrimaryActorTick.bCanEverTick=true;
    PrimaryActorTick.TickGroup=TG_PostPhysics;
    RootComponent=CreateDefaultSubobject<USceneComponent>(TEXT("Origin"));
}

FSDTicket ASDScenario::DrawPath(const TArray<FVector>& Points)
{
    if (!Points.IsEmpty())
        for (auto H:Hosts)
            if (H.IsValid() && H->BoundsXY().IsInside(FVector2D(Points[0])))
                return H->PaintPath(Tool,Points,WidthCm,DepthMm,0);
    return {};
}

void ASDScenario::BeginPlay()
{
    Super::BeginPlay();
    for (TActorIterator<ASDRegionHost> It(GetWorld());It;++It) Hosts.Add(*It);
    Hosts.Sort([](const auto& A,const auto& B){return A->ZoneId.LexicalLess(B->ZoneId);});
    Started=FPlatformTime::Seconds();
    FParse::Value(FCommandLine::Get(),TEXT("SDLoad="),Scenario);
    FParse::Value(FCommandLine::Get(),TEXT("SDWarmup="),Warmup);
    FParse::Value(FCommandLine::Get(),TEXT("SDDuration="),Duration);
    FParse::Value(FCommandLine::Get(),TEXT("SDCapture="),Capture);
    if (Capture==TEXT("Collision") || Capture==TEXT("Clean") || Capture==TEXT("Full"))
        IFileManager::Get().MakeDirectory(*(FPaths::ProjectSavedDir()/TEXT("SDCapture")/Capture),true);
    else Capture.Reset();
    Cross=FParse::Param(FCommandLine::Get(),TEXT("SDCrossTest"));
    if (!Scenario.IsEmpty() && HasAuthority())
    {
        auto* State=GetWorld()->GetSubsystem<USDWorldSubsystem>();
        State->OnCommitted.AddDynamic(this,&ASDScenario::OnResolved);
        State->OnRejected.AddDynamic(this,&ASDScenario::OnResolved);
    }
}

void ASDScenario::EndPlay(const EEndPlayReason::Type Reason)
{
    if (auto* State=GetWorld()->GetSubsystem<USDWorldSubsystem>())
    {
        State->OnCommitted.RemoveDynamic(this,&ASDScenario::OnResolved);
        State->OnRejected.RemoveDynamic(this,&ASDScenario::OnResolved);
    }
    Super::EndPlay(Reason);
}

void ASDScenario::OnResolved(FSDTicket Ticket,FSDStampRequest Request,int64 Revision)
{
    double Sent=0;
    if (!Outstanding.RemoveAndCopyValue(Ticket.Id,Sent)) return;
    const double WaitMs=1000*(FPlatformTime::Seconds()-Sent);
    OldestMs=FMath::Max(OldestMs,WaitMs);
    if (Ticket.Result==ESDResult::Committed) Latencies.Add(WaitMs);
    else if (Ticket.Result==ESDResult::NoChange) ++Unchanged;
    else ++Failed;
}

void ASDScenario::Tick(float Delta)
{
    Super::Tick(Delta);
    auto* PC=GetWorld()->GetFirstPlayerController();
    if (PC && PC->WasInputKeyJustPressed(EKeys::F8)) bDrawProbes=!bDrawProbes;
    if (bDrawProbes)
        for (auto H:Hosts)
            if (H.IsValid())
            {
                auto Pos=H->GetTerrainCenter();
                const auto G=H->SampleGround(Pos);
                Pos.Z=G.HeightCm;
                DrawDebugDirectionalArrow(GetWorld(),Pos,Pos+G.Normal*120,20,FColor::Orange);
                DrawDebugString(GetWorld(),Pos+FVector(0,0,140),FString::Printf(TEXT("%s rev %lld | tile %d,%d v%lld | proxy %lld | %.1f cm | mat %d"),
                    *G.Zone.ToString(),G.Revision,G.TileKey.X,G.TileKey.Y,G.TileRevision,G.ProxyRevision,G.HeightCm,G.MaterialId),nullptr,FColor::White,0,true);
            }
    if (!HasAuthority() || Hosts.IsEmpty()) return;
    const double Age=FPlatformTime::Seconds()-Started;
    if (!Capture.IsEmpty() && PC && Age>=3)
    {
        if (CaptureFrame==0 && Capture==TEXT("Collision")) PC->ConsoleCommand(TEXT("show collision"));
        if (CaptureFrame==12)
        {
            for (auto H:Hosts)
                if (H.IsValid() && H->ZoneId==TEXT("Ground"))
                    H->CreateCrater(H->GetTerrainCenter()+FVector(830,0,0));
        }
        if (CaptureFrame>=90)
        {
            const auto Blocked=[this](double Y)
            {
                return GetWorld()->LineTraceTestByChannel(FVector(710,Y,140),FVector(1130,Y,140),ECC_Visibility);
            };
            const bool Cover=Blocked(-300) && Blocked(300);
            bool Gap=false;
            for (int32 Y=-110;Y<=110;Y+=10)
            {
                if (Blocked(Y))
                {
                    UE_LOG(LogTemp,Display,TEXT("SD range sight blocked y=%d"),Y);
                    continue;
                }
                // Follow the crater and the fallen slab, with a 45 cm step limit.
                const auto Capsule=FCollisionShape::MakeCapsule(34,88);
                FVector Previous=FVector::ZeroVector;
                bool Clear=true;
                for (int32 X=500;X<=1300;X+=20)
                {
                    FHitResult Floor;
                    if (!GetWorld()->SweepSingleByChannel(Floor,FVector(X,Y,450),FVector(X,Y,-150),
                        FQuat::Identity,ECC_Pawn,Capsule) || Floor.bStartPenetrating ||
                        Floor.Location.Z>188 || Floor.Location.Z<-40)
                    {
                        UE_LOG(LogTemp,Display,TEXT("SD range floor x=%d y=%d z=%.2f actor=%s"),X,Y,Floor.Location.Z,*GetNameSafe(Floor.GetActor()));
                        Clear=false;
                        break;
                    }
                    const FVector Here=Floor.Location+FVector(0,0,2);
                    if (X>500)
                    {
                        const double Top=FMath::Max(Previous.Z,Here.Z);
                        if (FMath::Abs(Previous.Z-Here.Z)>45 ||
                            GetWorld()->SweepTestByChannel(FVector(X-20,Y,Top),FVector(X,Y,Top),FQuat::Identity,ECC_Pawn,Capsule))
                        {
                            UE_LOG(LogTemp,Display,TEXT("SD range step x=%d y=%d from=%.2f to=%.2f actor=%s"),X,Y,Previous.Z,Here.Z,*GetNameSafe(Floor.GetActor()));
                            Clear=false;
                            break;
                        }
                    }
                    Previous=Here;
                }
                if (Clear)
                {
                    Gap=true;
                    break;
                }
            }
            UE_LOG(LogTemp,Display,TEXT("SD range cover=%d capsuleGap=%d"),Cover,Gap);
            FPlatformMisc::RequestExitWithStatus(false,Cover && Gap ? 0 : 1);
            return;
        }
        const FString File=FPaths::ProjectSavedDir()/TEXT("SDCapture")/Capture/FString::Printf(TEXT("%03d.png"),CaptureFrame++);
        FScreenshotRequest::RequestScreenshot(File,false,false);
    }
    if (Cross)
    {
        auto* W=GetWorld()->GetSubsystem<USDWorldSubsystem>();
        if (!Issued && Age>0.5)
        {
            const auto Ticket=DrawPath({FVector(1000,0,0),FVector(2200,0,0)});
            if (Ticket.Result==ESDResult::Queued) ++Issued;
        }
        if (Age>1.5)
        {
            auto A=W->QueryCommittedGround(FVector(1200,0,0)),B=W->QueryCommittedGround(FVector(2000,0,0));
            const bool Ok=A.Revision==2 && B.Revision==2 && A.HeightCm<0 && A.HeightCm==B.HeightCm;
            UE_LOG(LogTemp,Display,TEXT("SD cross zone %.2f %.2f passed=%d"),A.HeightCm,B.HeightCm,Ok);
            FPlatformMisc::RequestExitWithStatus(false,Ok ? 0 : 1);
        }
        return;
    }
    if (Scenario.IsEmpty() || Finished) return;
    const double Elapsed=Age-Warmup;
    double Terrain=0;
    for (auto H:Hosts) if (H.IsValid()) Terrain+=H->ConsumeTerrainMs();
    if (Elapsed<0) return;
    if (Elapsed<Duration)
    {
        if (GGameThreadTime) GameMs.Add(FPlatformTime::ToMilliseconds(GGameThreadTime));
        TerrainMs.Add(Terrain);
        if (FApp::CanEverRender())
            if (const uint32 Cycles=RHIGetGPUFrameCycles()) GpuMs.Add(FPlatformTime::ToMilliseconds(Cycles));
    }
    const bool Burst=Scenario==TEXT("Burst"), Scatter=Scenario==TEXT("Scatter");
    const int32 Rate=Burst ? 80 : Scatter ? 64 : 20;
    const double Window=Burst ? FMath::Min(1.0,double(Duration)) : double(Duration);
    // Issue at t=0, 1/rate ... strictly before the window ends. Catch up even on a long frame.
    const int32 Total=Scenario==TEXT("Baseline") ? 0 :
        FMath::Min(FMath::CeilToInt32(Window*Rate),FMath::FloorToInt32(Elapsed*Rate)+1);
    while (Issued<Total)
    {
        const int32 Slot=Issued++;
        auto H=Hosts[Burst ? 0 : Slot%Hosts.Num()];
        if (!H.IsValid()) continue;
        const auto Radius=Burst ? 100.f : 1100.f;
        FVector P=H->GetTerrainCenter()+FVector(Random.FRandRange(-Radius,Radius),Random.FRandRange(-Radius,Radius),0);
        if (Scenario==TEXT("Chain")) P=H->GetTerrainCenter();
        const double Sent=FPlatformTime::Seconds();
        const auto Ticket=H->CreateCrater(P);
        if (Ticket.Result==ESDResult::Queued)
        {
            ++Accepted;
            Outstanding.Add(Ticket.Id,Sent);
            HighWater=FMath::Max(HighWater,Outstanding.Num());
        }
    }
    // Keep draining accepted work after the timed frame sample. A timeout fails the run.
    if (Elapsed<Duration || (!Outstanding.IsEmpty() && Elapsed<Duration+30)) return;
    Finished=true;
    for (const auto& Pair:Outstanding)
        OldestMs=FMath::Max(OldestMs,1000*(FPlatformTime::Seconds()-Pair.Value));
    TerrainMs.Sort();
    GameMs.Sort();
    GpuMs.Sort();
    Latencies.Sort();
    auto Percentile=[](const TArray<double>& Values,int32 Percent)
    {
        if (Values.IsEmpty()) return -1.0;
        return Values[(int64(Values.Num())*Percent+99)/100-1];
    };
    UE_LOG(LogTemp,Display,TEXT("SD load=%s issued=%d accepted=%d committed=%d rejected=%d unchanged=%d failed=%d pending=%d peak=%d oldestMs=%.4f gtSamples=%d gpuSamples=%d gt95=%.4f gt99=%.4f gpu95=%.4f gpu99=%.4f commit95=%.4f commit99=%.4f terrain95=%.4f terrain99=%.4f samples=%d"),
        *Scenario,Issued,Accepted,Latencies.Num(),Issued-Accepted,Unchanged,Failed,Outstanding.Num(),HighWater,OldestMs,
        GameMs.Num(),GpuMs.Num(),Percentile(GameMs,95),Percentile(GameMs,99),Percentile(GpuMs,95),Percentile(GpuMs,99),
        Percentile(Latencies,95),Percentile(Latencies,99),
        Percentile(TerrainMs,95),Percentile(TerrainMs,99),TerrainMs.Num());
    FPlatformMisc::RequestExitWithStatus(false,Outstanding.IsEmpty() && !Failed ? 0 : 1);
}
