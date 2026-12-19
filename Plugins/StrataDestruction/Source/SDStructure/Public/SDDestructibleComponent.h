#pragma once

#include "Components/ActorComponent.h"
#include "SDDestructibleComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSDHealthEvent, float, HealthRemaining);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSDBrokenEvent);

/** Server damage receiver. Replication requires a replicated owner. */
UCLASS(BlueprintType, Blueprintable, ClassGroup=(Strata), meta=(BlueprintSpawnableComponent))
class SDSTRUCTURE_API USDDestructibleComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    USDDestructibleComponent();
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata|Damage", meta=(ClampMin=1))
    float MaxHealth = 100;
    UPROPERTY(ReplicatedUsing=OnRep_Health, BlueprintReadOnly, Category="Strata|Damage")
    float Health = 100;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata|Damage")
    bool bListenForEngineDamage = true;
    // Non-wall actors can opt out and provide a custom OnBroken response.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata|Damage")
    bool bHideOnBreak = true;
    UPROPERTY(BlueprintAssignable, Category="Strata|Damage") FSDHealthEvent OnHealthChanged;
    UPROPERTY(BlueprintAssignable, Category="Strata|Damage") FSDBrokenEvent OnBroken;

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Strata|Damage")
    bool ApplyDestructionDamage(float Amount);

    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
private:
    UFUNCTION() void ReceiveDamage(AActor* Damaged, float Amount, const UDamageType* Type,
        AController* InstigatorController, AActor* Causer);
    UFUNCTION() void OnRep_Health();
    bool bBroken = false;
};