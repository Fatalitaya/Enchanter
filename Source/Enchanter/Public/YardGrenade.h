#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "YardGrenade.generated.h"

class UInstancedStaticMeshComponent;
class UPointLightComponent;
class UProjectileMovementComponent;
class USDImpactComponent;
class USoundBase;
class USphereComponent;

UCLASS(Blueprintable)
class ENCHANTER_API AYardGrenade : public AActor
{
    GENERATED_BODY()
public:
    AYardGrenade();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Yard")
    TObjectPtr<USphereComponent> Shell;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Yard")
    TObjectPtr<UProjectileMovementComponent> Flight;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Yard")
    TObjectPtr<USDImpactComponent> GroundBrush;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Yard", meta=(ClampMin="0.2", ClampMax="10"))
    float FuseSeconds = 1.65f;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Yard", meta=(ClampMin="1",ClampMax="1000"))
    float DamageRadiusCm = 360.f;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Yard", meta=(ClampMin="0"))
    float PeakDamage = 185.f;
    UPROPERTY(EditDefaultsOnly, Category="Yard|Effects")
    TObjectPtr<USoundBase> BlastSound;
    UPROPERTY(EditDefaultsOnly, Category="Yard|Effects")
    TObjectPtr<UMaterialInterface> GlowMaterial;
    UPROPERTY(EditDefaultsOnly, Category="Yard|Effects")
    TObjectPtr<UMaterialInterface> DustMaterial;

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Yard")
    void Detonate();
    UFUNCTION(BlueprintImplementableEvent, Category="Yard")
    void OnExplosion(FVector Location);

    bool HasExploded() const { return bSpent; }
private:
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Body;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Band;
    UPROPERTY() TObjectPtr<UPointLightComponent> Light;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Sparks;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Dust;
    UFUNCTION(NetMulticast, Reliable) void ShowExplosion(FVector Location);
    FTimerHandle Fuse;
    bool bSpent = false;
    float Age = 0;
};

// Place once in the test map. Does not change the input bindings of other maps.
UCLASS(Blueprintable)
class ENCHANTER_API AYardThrower : public AActor
{
    GENERATED_BODY()
public:
    AYardThrower();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Yard")
    TSubclassOf<AYardGrenade> GrenadeClass;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Yard", meta=(ClampMin="100",ClampMax="4000"))
    float SpeedCmPerSec = 1260.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Yard", meta=(ClampMin="0.1"))
    float Cooldown = 0.55f;
    UFUNCTION(BlueprintCallable, Category="Yard") void BeginAim();
    UFUNCTION(BlueprintCallable, Category="Yard") void ReleaseThrow();
    UFUNCTION(BlueprintPure, Category="Yard") bool IsAiming() const { return bAiming; }
private:
    bool ComputeLaunch(FVector& Start, FVector& Velocity) const;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Arc;
    TWeakObjectPtr<APlayerController> LocalPlayer;
    double ReadyAt = 0;
    bool bAiming = false;
};