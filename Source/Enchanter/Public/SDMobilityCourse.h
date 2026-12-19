#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SDMobilityCourse.generated.h"

class UStaticMeshComponent;
class ACharacter;
class ASDRegionHost;

/** Place at the centre of a 32 m deformable tile group with dynamic Recast bounds. */
UCLASS(Blueprintable)
class ENCHANTER_API ASDMobilityCourse : public AActor
{
    GENERATED_BODY()
public:
    ASDMobilityCourse();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Strata|Course")
    bool StartCrossing();
    UFUNCTION(BlueprintCallable, Category="Strata|Course")
    void ToggleView();
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Strata|Course", meta=(ClampMin="100",ClampMax="500"))
    float CruiseSpeed = 300;
    UPROPERTY(BlueprintReadOnly, Category="Strata|Course")
    bool bVehiclePassed = false;
    UPROPERTY(BlueprintReadOnly, Category="Strata|Course")
    bool bAgentPassed = false;
    UPROPERTY(BlueprintReadOnly, Category="Strata|Course")
    float MaxWheelErrorCm = 0;
private:
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Chassis;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Wheels;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Gate;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Debris;
    UPROPERTY() TObjectPtr<ACharacter> Walker;
    UPROPERTY() TObjectPtr<ASDRegionHost> Terrain;
    UPROPERTY() TObjectPtr<AActor> PreviousView;
    bool bTesting = false;
    bool bRunning = false;
    bool bPathStarted = false;
    bool bCrossedGap = false;
    bool bManual = false;
    bool bHasCrater = false;
    int32 DownhillContacts = 0;
    double Launched = 0;
    double BeginTime = 0;
    double LastPath = 0;
    void Drive();
    void Navigate();
};
