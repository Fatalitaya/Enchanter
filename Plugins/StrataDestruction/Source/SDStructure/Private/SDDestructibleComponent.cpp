#include "SDDestructibleComponent.h"
#include "SDWall.h"
#include "GameFramework/DamageType.h"
#include "Net/UnrealNetwork.h"

USDDestructibleComponent::USDDestructibleComponent()
{
    SetIsReplicatedByDefault(true);
}

void USDDestructibleComponent::BeginPlay()
{
    if (GetOwner()->HasAuthority())
    {
        Health = FMath::Max(1.f,MaxHealth);
        if (bListenForEngineDamage)
            GetOwner()->OnTakeAnyDamage.AddUniqueDynamic(this,&USDDestructibleComponent::ReceiveDamage);
    }
    Super::BeginPlay();
}

void USDDestructibleComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    if (auto* Owner = GetOwner()) Owner->OnTakeAnyDamage.RemoveDynamic(this,&USDDestructibleComponent::ReceiveDamage);
    Super::EndPlay(Reason);
}

void USDDestructibleComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(USDDestructibleComponent,Health);
}

void USDDestructibleComponent::ReceiveDamage(AActor*, float Amount, const UDamageType*, AController*, AActor*)
{
    ApplyDestructionDamage(Amount);
}

bool USDDestructibleComponent::ApplyDestructionDamage(float Amount)
{
    if (!GetOwner() || !GetOwner()->HasAuthority() || bBroken || Health <= 0 || !FMath::IsFinite(Amount) || Amount <= 0)
        return false;
    Health = FMath::Max(0.f,Health-Amount);
    GetOwner()->ForceNetUpdate();
    OnRep_Health();
    if (auto* Wall = Cast<ASDWall>(GetOwner()))
    {
        ++Wall->StructureRevision;
        Wall->Checkpoint();
    }
    return true;
}

void USDDestructibleComponent::OnRep_Health()
{
    if (bBroken) return;
    bBroken = Health <= 0;
    const bool JustBroken = bBroken;
    if (JustBroken)
    {
        if (auto* Wall = Cast<ASDWall>(GetOwner()))
        {
            if (Wall->HasAuthority()) Wall->Collapse();
        }
        else if (bHideOnBreak)
        {
            GetOwner()->SetActorEnableCollision(false);
            GetOwner()->SetActorHiddenInGame(true);
        }
    }
    OnHealthChanged.Broadcast(Health);
    if (JustBroken) OnBroken.Broadcast();
}
