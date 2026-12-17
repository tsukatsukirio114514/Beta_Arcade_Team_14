#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "TimerManager.h"
#include "UObject/UObjectGlobals.h"

void RampageRubble(AActor* Owner, FVector GroundPoint, bool bWall)
{
    UWorld* World = IsValid(Owner) ? Owner->GetWorld() : nullptr;
    if (!World || World->bIsTearingDown || World->GetNetMode() == NM_DedicatedServer)
    {
        return;
    }

    // These are already dependencies of BOSS.CrashStones and BP_SeismicDebris.
    // The mesh is a whole cloud of fragments. Its UVs encode each stone's
    // trajectory and spin. The crash shaders localize it to a single impact.
    UStaticMesh* Debris = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/Characters/Enemies/InsectBeasts/Seismic/SM_SeismicDebris.SM_SeismicDebris"));
    UMaterialInterface* Stone = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Assets/Characters/Enemies/InsectBeasts/Charge/M_CrashStone.M_CrashStone"));
    UMaterialInterface* Dust = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Assets/Characters/Enemies/InsectBeasts/Charge/M_CrashDust.M_CrashDust"));
    if (!Debris || !Stone || !Dust)
    {
        return;
    }

    // GroundPoint is already on the walkable plane. Stone trajectories start
    // 92 cm above their origin. Lift the burst for walls; sink it for holes.
    const FVector Start = GroundPoint + FVector::UpVector * (bWall ? 70.0 : -32.0);
    const FVector Drift = bWall ? Owner->GetActorForwardVector().GetSafeNormal2D() * 128.0 : FVector::ZeroVector;
    FActorSpawnParameters Params;
    Params.ObjectFlags |= RF_Transient;
    Params.OverrideLevel = Owner->GetLevel();
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AActor* Burst = World->SpawnActor<AActor>(AActor::StaticClass(), Start, FRotator::ZeroRotator, Params);
    if (!Burst)
    {
        return;
    }
    Burst->SetCanBeDamaged(false);
    Burst->SetActorEnableCollision(false);

    UStaticMeshComponent* Cloud = NewObject<UStaticMeshComponent>(Burst, NAME_None, RF_Transient);
    Burst->SetRootComponent(Cloud);
    Cloud->SetMobility(EComponentMobility::Movable);
    Cloud->SetCanEverAffectNavigation(false);
    Cloud->SetGenerateOverlapEvents(false);
    Cloud->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Cloud->SetCastShadow(false);
    Cloud->SetStaticMesh(Debris);
    Cloud->SetMaterial(0, Stone);
    for (int32 Slot = 1; Slot < Cloud->GetNumMaterials(); ++Slot)
    {
        Cloud->SetMaterial(Slot, Dust);
    }
    // The shader removes the original ring offset assuming this exact scale
    // and identity orientation, even for a wall angled across the map.
    Cloud->SetWorldTransform(FTransform(FQuat::Identity, Start, FVector(0.235)));
    Cloud->SetBoundsScale(2.0f);
    Cloud->SetCustomPrimitiveDataFloat(0, 20.0f);
    Cloud->RegisterComponent();

    const float Duration = bWall ? 0.72f : 0.53f;
    const double Born = World->GetTimeSeconds();
    const TWeakObjectPtr<UStaticMeshComponent> WeakCloud(Cloud);
    // A weak delegate tied to the transient actor is cleared when it ends play,
    // including early arena unload. Do not retain the boss or its world.
    const FTimerDelegate Advance = FTimerDelegate::CreateWeakLambda(Burst,
        [WeakCloud, Born, Start, Drift, Duration, bWall]()
        {
            UStaticMeshComponent* Fx = WeakCloud.Get();
            if (!Fx || !Fx->IsRegistered() || !Fx->GetWorld())
            {
                return;
            }
            const double T = FMath::Clamp((Fx->GetWorld()->GetTimeSeconds() - Born) / Duration, 0.0, 1.0);
            // Front reaches the last fragment's fade-out at 50 + 720 + 265.
            Fx->SetCustomPrimitiveDataFloat(0, static_cast<float>(20.0 + 1020.0 * T));
            Fx->SetWorldLocation(Start + Drift * (T * (2.0 - T)) - FVector::UpVector * ((bWall ? 70.0 : 82.0) * T * T));
        });
    FTimerHandle Update;
    FTimerManagerTimerParameters Timing;
    Timing.bLoop = true;
    Timing.bMaxOncePerFrame = true;
    World->GetTimerManager().SetTimer(Update, Advance, 1.0f / 60.0f, Timing);
    Burst->SetLifeSpan(Duration + 0.05f);
}

