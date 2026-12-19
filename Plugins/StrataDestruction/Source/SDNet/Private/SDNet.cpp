#include "Modules/ModuleManager.h"
#if !UE_BUILD_SHIPPING
#include "SDWorldSubsystem.h"
#include "Engine/DemoNetDriver.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#endif

class FSDNetModule : public FDefaultModuleImpl
{
#if !UE_BUILD_SHIPPING
    FDelegateHandle Handle;
    FString ReplayName;
    int32 Phase = 0;
    bool SeekComplete = false;

    void Finish(bool Ok)
    {
        UE_LOG(LogTemp,Display,TEXT("SD replay pass=%d phase=%d"),Ok?1:0,Phase);
        Phase = 9;
        FPlatformMisc::RequestExitWithStatus(false,Ok?0:1);
    }
    void OnSeek(bool Ok)
    {
        SeekComplete = Ok;
        if (!Ok) Finish(false);
    }
    void Tick(UWorld* World, ELevelTick, float)
    {
        if (Phase==9 || !World || World->WorldType!=EWorldType::Game || !World->HasBegunPlay()) return;
        auto* GI = World->GetGameInstance();
        auto* Driver = World->GetDemoNetDriver();
        auto* State = World->GetSubsystem<USDWorldSubsystem>();
        if (!GI || !State) return;
        const auto Hit = State->QueryCommittedGround(FVector::ZeroVector);
        if (!Phase && Hit.Revision==2)
        {
            Phase = 1;
            GI->StartRecordingReplay(ReplayName,TEXT("Strata proof"));
            return;
        }
        if (Phase==3 && (!Driver || !Driver->IsRecording()))
        {
            Phase = 4;
            if (!GI->PlayReplay(ReplayName,World)) Finish(false);
            return;
        }
        if (!Driver) return;
        const float Time = Driver->GetDemoCurrentTime();
        if (Phase==1 && Driver->IsRecording() && Time>=1.5f)
        {
            FSDImpactRequest Request;
            Request.Source = FGuid::NewGuid();
            Request.Sequence = 1;
            if (State->SubmitImpact(Request).Result!=ESDResult::Queued) return Finish(false);
            Phase = 2;
        }
        else if (Phase==2 && Time>=5.f)
        {
            if (Hit.Revision!=3 || Hit.HeightCm!=-126.) return Finish(false);
            Phase = 3;
            GI->StopRecordingReplay();
        }
        else if (Phase==4 && Driver->IsPlaying() && Time>=2.5f && Hit.Revision==3)
        {
            Phase = 5;
            Driver->GotoTimeInSeconds(.5f,FOnGotoTimeDelegate::CreateRaw(this,&FSDNetModule::OnSeek));
        }
        else if (Phase==5 && SeekComplete && Hit.Revision==2 && Hit.HeightCm==-90.)
        {
            Phase = 6;
            SeekComplete = false;
            UE_LOG(LogTemp,Display,TEXT("SD replay backward=2"));
            Driver->GotoTimeInSeconds(3.5f,FOnGotoTimeDelegate::CreateRaw(this,&FSDNetModule::OnSeek));
        }
        else if (Phase==6 && SeekComplete && Hit.Revision==3 && Hit.HeightCm==-126.)
            Finish(true);
    }

public:
    virtual void StartupModule() override
    {
        if (FParse::Value(FCommandLine::Get(),TEXT("SDReplayTest="),ReplayName))
            Handle = FWorldDelegates::OnWorldPostActorTick.AddRaw(this,&FSDNetModule::Tick);
    }
    virtual void ShutdownModule() override
    {
        FWorldDelegates::OnWorldPostActorTick.Remove(Handle);
    }
#endif
};

IMPLEMENT_MODULE(FSDNetModule, SDNet)
