#include "SDImpactFeedback.h"
#include "Engine/World.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Camera/PlayerCameraManager.h"

void USDImpactFeedback::BeginPlay()
{
    Super::BeginPlay();
    if (GetWorld()->GetNetMode() != NM_DedicatedServer)
        if (auto* State = GetWorld()->GetSubsystem<USDWorldSubsystem>())
            State->OnPresentation.AddDynamic(this,&USDImpactFeedback::Respond);
}

void USDImpactFeedback::EndPlay(const EEndPlayReason::Type Reason)
{
    if (auto* State = GetWorld()->GetSubsystem<USDWorldSubsystem>())
        State->OnPresentation.RemoveDynamic(this,&USDImpactFeedback::Respond);
    Super::EndPlay(Reason);
}

#include "NiagaraDataChannelAsset.h"
#include "NiagaraDataChannelAccessor.h"
#include "NiagaraDataChannelFunctionLibrary.h"
#include "NiagaraDataChannel.h"

USDImpactFeedback::USDImpactFeedback()
{
    PrimaryComponentTick.bCanEverTick=true;
    PrimaryComponentTick.TickInterval=0.05f;
}

void USDImpactFeedback::Respond(FSDPresentationEvent Event)
{
    const auto* Camera=UGameplayStatics::GetPlayerCameraManager(this,0);
    if (!Camera || FVector::Dist(Camera->GetCameraLocation(),Event.WorldPosition)>MaxDistanceCm) return;
    if (!FilterZone.IsNone() && GetWorld()->GetSubsystem<USDWorldSubsystem>()->QueryCommittedGround(Event.WorldPosition).Zone!=FilterZone) return;
    for (const auto& E:Seen)
        if (E.Epoch==Event.Epoch && E.TxnId==Event.TxnId && E.Phase==Event.Phase && E.Ordinal==Event.Ordinal) return;
    if (Seen.Num()>=128) Seen.RemoveAt(0);
    Seen.Add(Event);
    for (auto& E:Pending)
        if (E.MaterialId==Event.MaterialId && E.Phase==Event.Phase && FVector::DistSquared(E.WorldPosition,Event.WorldPosition)<2500)
        {
            if (E.Intensity<Event.Intensity) E=Event;
            return;
        }
    if (Pending.Num()<64) Pending.Add(Event);
}

void USDImpactFeedback::TickComponent(float Delta,ELevelTick Type,FActorComponentTickFunction* Function)
{
    Super::TickComponent(Delta,Type,Function);
    if (Pending.IsEmpty()) return;
    UNiagaraDataChannelWriter* Writer=nullptr;
    if (Channel && Channel->Get())
    {
        auto& Context=Channel->Get()->GetTransientAccessContext();
        Writer=UNiagaraDataChannelLibrary::WriteToNiagaraDataChannel_WithContext(this,Channel,Context,Pending.Num(),false,true,true,TEXT("SD"));
    }
    for (int32 I=0; I<Pending.Num(); ++I)
    {
        const auto& E=Pending[I];
        if (Writer)
        {
            Writer->WritePosition(TEXT("Position"),I,E.WorldPosition);
            Writer->WriteVector(TEXT("Normal"),I,E.Normal);
            Writer->WriteInt(TEXT("MaterialId"),I,E.MaterialId);
            Writer->WriteInt(TEXT("Seed"),I,E.Seed);
            Writer->WriteFloat(TEXT("Intensity"),I,E.Intensity);
        }
        else if (I<12)
        {
            UNiagaraSystem* FX=SurfaceDust.Contains(E.MaterialId) ? SurfaceDust[E.MaterialId].Get() : Dust.Get();
            if (FX) UNiagaraFunctionLibrary::SpawnSystemAtLocation(this,FX,E.WorldPosition,FRotationMatrix::MakeFromZ(E.Normal).Rotator());
        }
        if (ImpactSound && I<4) UGameplayStatics::PlaySoundAtLocation(this,ImpactSound,E.WorldPosition,E.Intensity);
    }
    Pending.Reset();
}
