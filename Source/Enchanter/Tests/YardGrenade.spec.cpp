#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "YardGrenade.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "UnrealClient.h"
#include "SDRegionHost.h"
#include "SDWall.h"
#include "Tests/AutomationCommon.h"

namespace
{
class FYardInputSequence final : public IAutomationLatentCommand
{
public:
    FYardInputSequence(UWorld* InWorld, FAutomationTestBase* InTest)
        : World(InWorld), Test(InTest), Started(InWorld->GetTimeSeconds()) {}

    bool Update() override
    {
        UWorld* W = World.Get();
        if (!W) { Test->AddError(TEXT("Lost test world")); return true; }
        APlayerController* PC = W->GetFirstPlayerController();
        TActorIterator<AYardThrower> Launcher(W);
        TActorIterator<ASDRegionHost> Terrain(W);
        if (!PC || !PC->GetPawn() || !Launcher || !Terrain)
        {
            Test->AddError(TEXT("Missing pawn, thrower or terrain"));
            return true;
        }
        auto Key = [PC](EInputEvent Event)
        {
            PC->InputKey(FInputKeyEventArgs(nullptr,INPUTDEVICEID_NONE,EKeys::G,Event,
                Event == IE_Pressed ? 1.f : 0.f,false,FPlatformTime::Cycles64()));
        };
        const double T = W->GetTimeSeconds()-Started;
        if (FParse::Param(FCommandLine::Get(),TEXT("YardScreens")))
        {
            if (Phase==1 && T>.10 && Capture==0)
            {
                FScreenshotRequest::RequestScreenshot(TEXT("YardAim.png"),false,false);
                ++Capture;
            }
            else if (Phase==3 && Capture==1)
            {
                TActorIterator<AYardGrenade> Shot(W);
                if (Shot && Shot->HasExploded())
                {
                    FScreenshotRequest::RequestScreenshot(TEXT("YardBlast.png"),false,false);
                    ++Capture;
                }
            }
            else if (Capture==2 && T-ReleasedAt>2.04)
            {
                FScreenshotRequest::RequestScreenshot(TEXT("YardDust.png"),false,false);
                ++Capture;
            }
        }
        if (Phase==0)
        {
            PC->SetControlRotation(FRotator(0,16,0));
            Key(IE_Pressed);
            Phase++;
        }
        else if (Phase==1 && T>.16)
        {
            Test->TestTrue(TEXT("G pressed"),Launcher->IsAiming());
            Key(IE_Released);
            ReleasedAt = T;
            EyeX = PC->GetPawn()->GetActorLocation().X;
            Phase++;
        }
        else if (Phase==2 && T-ReleasedAt>.24)
        {
            TActorIterator<AYardGrenade> Shot(W);
            Test->TestTrue(TEXT("G released"),!Launcher->IsAiming());
            if (!Shot) { Test->AddError(TEXT("No projectile")); return true; }
            Test->TestTrue(TEXT("Projectile moved forward"),Shot->GetActorLocation().X > EyeX+160.);
            Test->TestTrue(TEXT("Effects assigned"),Shot->BlastSound && Shot->GlowMaterial && Shot->DustMaterial);
            Phase++;
        }
        else if (Phase==3 && T-ReleasedAt>3.65)
        {
            int32 Fallen=0;
            for (TActorIterator<ASDWall> It(W); It; ++It) if (It->bFallen) ++Fallen;
            Test->TestTrue(TEXT("Structure affected"),Fallen>0);
            Test->TestEqual(TEXT("One terrain edit"),Terrain->GetTerrainRevision(),int64(2));
            TActorIterator<AYardGrenade> Remaining(W);
            Test->TestFalse(TEXT("Projectile retired"),bool(Remaining));
            Test->TestTrue(TEXT("Player survived"),IsValid(PC->GetPawn()));
            return true;
        }
        return false;
    }
private:
    TWeakObjectPtr<UWorld> World;
    FAutomationTestBase* Test;
    double Started;
    int32 Phase = 0;
    double ReleasedAt = 0;
    double EyeX = 0;
    int32 Capture = 0;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FYardGrenadeTest,"Enchanter.Yard.Grenade",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FYardGrenadeTest::RunTest(const FString&)
{
    for (const auto& Context : GEngine->GetWorldContexts())
        if (Context.WorldType == EWorldType::Game && Context.World() &&
            Context.World()->GetMapName().EndsWith(TEXT("Lvl_Test")))
        {
            ADD_LATENT_AUTOMATION_COMMAND(FYardInputSequence(Context.World(),this));
            return true;
        }
    AddError(TEXT("Run with /Game/Enchanter/Lvl_Test -game"));
    return false;
}
#endif