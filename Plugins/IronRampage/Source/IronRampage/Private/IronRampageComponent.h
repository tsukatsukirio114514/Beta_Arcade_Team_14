#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "BreachWalls.h"
#include "FractureFloor.h"
#include "IronRampageComponent.generated.h"

class URampageCamera;
class UDecalComponent;
class UAnimSequence;
class UAnimMontage;
class UAudioComponent;
class USoundBase;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UBrainComponent;
class UInstancedStaticMeshComponent;
class UMeshComponent;

UCLASS(Transient, NotBlueprintable)
class UIronRampageComponent final : public UActorComponent
{
    GENERATED_BODY()
public:
    UIronRampageComponent();
    UFUNCTION(BlueprintCallable, Category="Boss|Feedback")
    static void BeginEncounter(ACharacter* Boss, UMaterialInterface* Glow);
    UFUNCTION(BlueprintCallable, Category="Boss|Feedback")
    static bool PlayGroundImpact(ACharacter* Boss, bool WallCrash);
    UFUNCTION(BlueprintCallable, Category="Boss|Feedback")
    static float TuneShellFlash(UMeshComponent* Mesh, bool Finisher, float Duration);
    UFUNCTION(BlueprintCallable, Category="Boss|Feedback")
    static void NotifyBattleHit(AActor* Receiver, AActor* Source, AActor* Causer, double Amount);

    UFUNCTION(BlueprintCallable, Category="Boss|Enrage")
    static void StartRampage(ACharacter* Boss, UAnimSequence* Jump, UMaterialInterface* FractureGlow);
    virtual void TickComponent(float Delta, ELevelTick TickType, FActorComponentTickFunction* ThisTick) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    enum class EAct : uint8 { Waiting, Roar, Depart, Outside, Return, Stunned, Open, Quake, Finished };
    EAct Act = EAct::Waiting;
    double RoarStarted = 0;
    bool bRoarTail = false;
    int32 LastRamPhase = 0;
    UPROPERTY(Transient) TObjectPtr<USoundBase> RoarTail;
    struct FClash
    {
        TWeakObjectPtr<UInstancedStaticMeshComponent> Sparks;
        FVector Point = FVector::ZeroVector;
        FVector Normal = FVector::ForwardVector;
        float Seconds = 0;
    };
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> ShellFlash[2];
    FClash IncomingHit;
    void EnsureView();
    void ShowPlayerImpact(ACharacter* Target, const FVector& Direction);
    void AnimateContact(FClash& Hit, float Delta);
    void TrackCharge();
    FBreachWalls Walls;
    FFractureFloor Floor;
    UPROPERTY(Transient) TObjectPtr<UAnimSequence> JumpClip;
    UPROPERTY(Transient) TObjectPtr<UAnimSequence> SprintClip;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> WarningMaterial;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> FloorGlow;
    UPROPERTY(Transient) TObjectPtr<USoundBase> RushSound;
    UPROPERTY(Transient) TObjectPtr<USoundBase> ImpactSound;
    UPROPERTY(Transient) TObjectPtr<USoundBase> TremorSound;
    UPROPERTY(Transient) TObjectPtr<USoundBase> StonesSound;
    UPROPERTY(Transient) TObjectPtr<USoundBase> WarningSound;
    TWeakObjectPtr<ACharacter> Beast, Player;
    TWeakObjectPtr<UBrainComponent> PausedBrain;
    TWeakObjectPtr<URampageCamera> Camera;
    TWeakObjectPtr<UDecalComponent> Lane;
    TWeakObjectPtr<UMaterialInstanceDynamic> Ink;
    TWeakObjectPtr<UAnimMontage> Montage;
    TWeakObjectPtr<UAudioComponent> Audio;
    float Age = 0, Radius = 0, Distance = 0, Span = 0;
    double NextJump = 0;
    FVector Heading, Origin, Stop, Exit, Entry, EntryNormal;
    int32 Impacts = 0;
    bool bRotateBack = false, bPassed = false, bGuard = false, bScript = false;
    bool bWaitingForSpace = false;
    ECollisionResponse OriginalPawnResponse = ECR_Block;
    void RestorePawnBlock();
    void TakeControl();
    void GiveControl();
    void RestoreLock();
    void LeaveGuard();
    void StopFX();
    void Shutdown(bool bPlaying);
    void SetLane(FVector From, FVector To);
    void HideLane();
    void Launch(bool bBack);
    void MoveRush(float Delta);
    void PickEntrance();
    void AimReturn();
    void HitWall(int32 Broken);
    void StartQuake();
    void Land();
};
