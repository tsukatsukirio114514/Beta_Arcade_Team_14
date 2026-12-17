#include "FractureFloor.h"

#include "Animation/AnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

void RampageRubble(AActor* Owner, FVector GroundPoint, bool bWall);

namespace Fracture
{
    constexpr int32 MaxHoles = 6;
    constexpr double CellSize = 225.0;
    constexpr double DeckZ = 24.0;
    constexpr double MinWarning = 0.45;
    const FQuat RoomRot = FRotator(0,45,0).Quaternion();

    // These two maps share the same rotated 4500 cm deck. Keep the central
    // spawn, chest and portal route, walkable edges and both L-wall legs solid.
    bool Protected(const FVector& Local, const TArray<FVector>& Grates)
    {
        const double X = FMath::Abs(Local.X), Y = FMath::Abs(Local.Y);
        if (X > 1780 || Y > 1780 || (X < 230 && Y < 860)) return true;
        if ((FMath::Abs(X - 774) < 205 && Y > 212 && Y < 980) ||
            (FMath::Abs(Y - 774) < 205 && X > 212 && X < 980)) return true;
        for (const FVector& G : Grates)
        {
            if (FMath::Abs(Local.X - G.X) < 214 && FMath::Abs(Local.Y - G.Y) < 214)
                return true;
        }
        return false;
    }

    template<typename T>
    T* MakeVisual(UStaticMeshComponent* Bed, UMaterialInterface* Material)
    {
        T* Part = NewObject<T>(Bed->GetOwner(), NAME_None, RF_Transient);
        Part->SetMobility(EComponentMobility::Movable);
        Part->SetGenerateOverlapEvents(false);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetCanEverAffectNavigation(false);
        Part->SetCastShadow(false);
        Part->SetStaticMesh(Bed->GetStaticMesh());
        Part->SetMaterial(0, Material);
        return Part;
    }

    // Use the normal health component's final damage path, which clamps
    // damage to current HP and broadcasts OnHealthChanged and OnDeath.
    UActorComponent* HealthFor(ACharacter* Player)
    {
        TInlineComponentArray<UActorComponent*> Components(Player);
        for (UActorComponent* C : Components)
        {
            if (C && C->FindFunction(TEXT("ApplyFinalDamage")) &&
                FindFProperty<FBoolProperty>(C->GetClass(), TEXT("IsDead")))
                return C;
        }
        return nullptr;
    }

    bool Alive(UActorComponent* Health)
    {
        if (!IsValid(Health)) return false;
        const FBoolProperty* Dead = FindFProperty<FBoolProperty>(Health->GetClass(), TEXT("IsDead"));
        return Dead && !Dead->GetPropertyValue_InContainer(Health);
    }

    void LethalFall(UActorComponent* Health)
    {
        if (!Alive(Health)) return;
        UFunction* Fn = Health->FindFunction(TEXT("ApplyFinalDamage"));
        if (!Fn) return;
        const FDoubleProperty* Damage = FindFProperty<FDoubleProperty>(Fn, TEXT("DamageAmount"));
        if (!ensure(Damage)) return;
        FStructOnScope Params(Fn);
        Damage->SetPropertyValue_InContainer(Params.GetStructMemory(), 1.e9);
        Health->ProcessEvent(Fn, Params.GetStructMemory());
    }
}

void FFractureFloor::Init(ACharacter* Boss, UMaterialInterface* Glow)
{
    Cleanup();
    if (!IsValid(Boss)) return;
    UWorld* World = Boss->GetWorld();
    const FString Map = UGameplayStatics::GetCurrentLevelName(World, true);
    if (Map != TEXT("L_BossRoomTest") && Map != TEXT("L_ChapterBoss")) return;
    Owner = Boss;
    CrackMaterial = Glow;
    TArray<FVector> Grates;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        if (It->GetClass()->GetFName() == TEXT("BP_FloorTrap_C"))
            Grates.Add(Fracture::RoomRot.UnrotateVector(It->GetActorLocation()));
        TInlineComponentArray<UStaticMeshComponent*> Parts(*It);
        for (UStaticMeshComponent* Part : Parts)
        {
            if (!Part || !Part->GetStaticMesh()) continue;
            const FName Mesh = Part->GetStaticMesh()->GetFName();
            const FVector Pos = Part->GetComponentLocation();
            if (Mesh == TEXT("Cube") && Pos.SizeSquared2D() < 4.0 &&
                FMath::IsNearlyEqual(Part->GetComponentScale().X,45.0,0.1))
            {
                if (FMath::Abs(Pos.Z + 26.0) < 0.5) Slab = Part;
                if (FMath::Abs(Pos.Z + 24.0) < 0.5) Mortar = Part;
            }
            if (Mesh != TEXT("Center") || FMath::Abs(Pos.Z) > 2 || !Part->IsVisible()) continue;
            const FVector Local = Fracture::RoomRot.UnrotateVector(Pos);
            const FIntPoint Cell(FMath::FloorToInt(Local.X / Fracture::CellSize) + 10,
                                 FMath::FloorToInt(Local.Y / Fracture::CellSize) + 10);
            Tiles.Add(FTile{Cell,FVector(Pos.X, Pos.Y, Fracture::DeckZ), Part});
        }
    }
    Tiles.RemoveAll([&](const FTile& T) {
        return Fracture::Protected(Fracture::RoomRot.UnrotateVector(T.Ground), Grates);
    });
    UE_LOG(LogTemp, Display, TEXT("Fracture floor: %d candidates, %d grates, slab=%d mortar=%d"),
        Tiles.Num(), Grates.Num(), Slab.IsValid()?1:0, Mortar.IsValid()?1:0);
}

bool FFractureFloor::IsAvailable(const FTile& T) const
{
    if (!Owner.IsValid() || !T.Stone.IsValid() || !T.Stone->IsVisible()) return false;
    if (FVector::DistSquared2D(T.Ground, Owner->GetActorLocation()) < 335.0*335.0) return false;
    auto NextTo = [&T](const FTile& B) {
        return FMath::Abs(T.Cell.X - B.Cell.X) <= 1 && FMath::Abs(T.Cell.Y - B.Cell.Y) <= 1;
    };
    return !Holes.ContainsByPredicate(NextTo);
}

bool FFractureFloor::CanBreak() const
{
    return Owner.IsValid() && Slab.IsValid() && Mortar.IsValid() && CrackMaterial.IsValid() && !IsFalling() &&
        Holes.Num() < Fracture::MaxHoles && !Tiles.IsEmpty();
}

void FFractureFloor::Warn()
{
    ClearWarning();
    if (!CanBreak()) return;
    const FVector Origin = Owner->GetActorLocation();
    TArray<FTile> Choices;
    for (const FTile& T : Tiles)
    {
        if (IsAvailable(T) && FVector::DistSquared2D(T.Ground, Origin) < 950.0*950.0)
            Choices.Add(T);
    }
    const int32 Count = FMath::Min(FMath::RandRange(1,2), Fracture::MaxHoles - Holes.Num());
    while (Warnings.Num() < Count && !Choices.IsEmpty())
    {
        const FTile Pick = Choices[FMath::RandRange(0,Choices.Num()-1)];
        Warnings.Add(Pick);
        Choices.RemoveAll([&Pick](const FTile& B) {
            return FMath::Abs(Pick.Cell.X - B.Cell.X) <= 1 && FMath::Abs(Pick.Cell.Y - B.Cell.Y) <= 1;
        });
    }
    if (Warnings.IsEmpty()) return;
    if (!DrawWarning()) { ClearWarning(); return; }
    WarningStart = Owner->GetWorld()->GetTimeSeconds();
}

// Both instanced layers use the same unlit material. Raise them just above
// the stone relief and pulse the hot core independently of the dark joints.
bool FFractureFloor::DrawWarning()
{
    UMaterialInterface* Paint = CrackMaterial.Get();
    if (!Paint || !Mortar.IsValid()) return false;
    auto* Soot = UMaterialInstanceDynamic::Create(Paint, Mortar->GetOwner());
    auto* Hot = UMaterialInstanceDynamic::Create(Paint, Mortar->GetOwner());
    Soot->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.005f,0.002f,0.001f));
    Hot->SetVectorParameterValue(TEXT("Color"), FLinearColor(3.75f,0.49f,0.01f));
    EmberColor = Hot;
    Cracks = Fracture::MakeVisual<UInstancedStaticMeshComponent>(Mortar.Get(), Soot);
    Embers = Fracture::MakeVisual<UInstancedStaticMeshComponent>(Mortar.Get(), Hot);
    TArray<FTransform> Black, Light;
    for (const FTile& Tile : Warnings)
    {
        auto Line = [&](FVector A, FVector B, double Width) {
            const FQuat Rot = Fracture::RoomRot * (B - A).Rotation().Quaternion();
            const FVector P = Tile.Ground + Fracture::RoomRot.RotateVector((A + B)*0.5);
            const double Len = (B-A).Size();
            Black.Emplace(Rot, P + FVector(0,0,4.5), FVector(Len+Width, Width*2.2, 1.2)/100.);
            Light.Emplace(Rot, P + FVector(0,0,6.0), FVector(Len+Width*0.4, Width, 1.0)/100.);
        };
        for (int32 I=0; I<4; ++I)
        {
            const FQuat Quarter = FRotator(0,I*90,0).Quaternion();
            auto Turn = [&Quarter](double X,double Y) { return Quarter.RotateVector(FVector(X,Y,0)); };
            Line(Turn(-105,105),Turn(105,105),5);
            FVector Previous(0,0,0);
            const double Angle = FMath::FRandRange(-55.f,55.f);
            for (int32 J = 1; J <= 4; ++J)
            {
                const FVector Next = Turn(26*J, Angle*J/4 + FMath::FRandRange(-15.f,15.f));
                Line(Previous,Next,10-J*1.5);
                if (J==2) Line(Next,Turn(80,Angle*0.5+37),3.5);
                Previous = Next;
            }
        }
    }
    Cracks->AddInstances(Black,false,false,false);
    Embers->AddInstances(Light,false,false,false);
    Cracks->RegisterComponent();
    Embers->RegisterComponent();
    return Cracks->IsRegistered() && Embers->IsRegistered();
}

void FFractureFloor::ClearWarning()
{
    Warnings.Reset();
    if (Cracks.IsValid()) Cracks->DestroyComponent();
    if (Embers.IsValid()) Embers->DestroyComponent();
    Cracks.Reset();
    Embers.Reset();
    EmberColor.Reset();
}

// Cut the *visible* mortar bed around holes, not the underlying navigation
// slab. A rectangular split adds at most three pieces per hole. The unchanged
// slab remains walkable for the large boss and avoids runtime navmesh rebuilds.
void FFractureFloor::RebuildBed()
{
    for (auto& P : BedPieces) if (P.IsValid()) P->DestroyComponent();
    BedPieces.Reset();
    if (!Mortar.IsValid()) return;
    Mortar->SetVisibility(Holes.IsEmpty());
    if (Holes.IsEmpty()) return;
    TArray<FIntRect> Rects;
    Rects.Emplace(0,0,20,20);
    for (const FTile& T : Holes)
    {
        const int32 X=T.Cell.X, Y=T.Cell.Y;
        const int32 K=Rects.IndexOfByPredicate([&T](const FIntRect& R) { return R.Contains(T.Cell); });
        if (K==INDEX_NONE) continue;
        const FIntRect R=Rects[K];
        Rects.RemoveAtSwap(K);
        if (Y>R.Min.Y) Rects.Emplace(R.Min.X,R.Min.Y,R.Max.X,Y);
        if (Y+1<R.Max.Y) Rects.Emplace(R.Min.X,Y+1,R.Max.X,R.Max.Y);
        if (X>R.Min.X) Rects.Emplace(R.Min.X,Y,X,Y+1);
        if (X+1<R.Max.X) Rects.Emplace(X+1,Y,R.Max.X,Y+1);
    }
    for (const FIntRect& R : Rects)
    {
        const FVector Local((R.Min.X+R.Max.X-20)*112.5,(R.Min.Y+R.Max.Y-20)*112.5,-24);
        auto* P = Fracture::MakeVisual<UStaticMeshComponent>(Mortar.Get(),Mortar->GetMaterial(0));
        P->SetWorldTransform(FTransform(Fracture::RoomRot,Fracture::RoomRot.RotateVector(Local),
            FVector(R.Width()*2.25,R.Height()*2.25,0.51)));
        P->RegisterComponent();
        BedPieces.Add(P);
    }
}

void FFractureFloor::Collapse()
{
    if (!CanBreak() || Warnings.IsEmpty() || !Cracks.IsValid() || !Embers.IsValid() ||
        Owner->GetWorld()->GetTimeSeconds() - WarningStart < Fracture::MinWarning)
    {
        ClearWarning();
        return;
    }
    const int32 OldCount=Holes.Num();
    for (const FTile& T : Warnings)
    {
        if (!IsAvailable(T)) continue;
        T.Stone->SetVisibility(false);
        Holes.Add(T);
        UE_LOG(LogTemp, Display, TEXT("Fracture hole %d X=%.2f Y=%.2f Z=%.2f"),
            Holes.Num(), T.Ground.X, T.Ground.Y, T.Ground.Z);
        RampageRubble(Owner.Get(), T.Ground, false);
    }
    ClearWarning();
    if (Holes.Num()!=OldCount) RebuildBed();
    UE_LOG(LogTemp, Display, TEXT("Fracture collapse: opened %d, total %d"),Holes.Num()-OldCount,Holes.Num());
}

void FFractureFloor::GetHoles(TArray<FVector>& Out) const
{
    Out.Reset();
    for (const FTile& T : Holes) Out.Add(T.Ground);
}

bool FFractureFloor::IsHole(const FVector& WorldLocation) const
{
    // Small edge allowance: merely brushing the rim should not be lethal.
    for (const FTile& T : Holes)
    {
        const FVector Local=Fracture::RoomRot.UnrotateVector(WorldLocation-T.Ground);
        if (FMath::Abs(Local.X)<105 && FMath::Abs(Local.Y)<105) return true;
    }
    return false;
}

void FFractureFloor::Tick(float Delta)
{
    if (EmberColor.IsValid() && Owner.IsValid())
    {
        const float Wave = 0.5f + 0.5f * FMath::Sin(
            float(Owner->GetWorld()->GetTimeSeconds()-WarningStart)*18.f);
        EmberColor->SetVectorParameterValue(TEXT("Color"),
            FLinearColor(2.5f+Wave*2.5f, 0.18f+Wave*0.62f, 0.01f));
    }
    if (ACharacter* Falling = FallingPlayer.Get())
    {
        if (!Fracture::Alive(FallingHealth.Get())) { FinishFall(); return; }
        FallTime += FMath::Max(0.f,Delta);
        // Keep roll root motion, hit knockback and flat movement constraints
        // from ejecting a falling pawn back onto the deck. Move the capsule,
        // not only the character mesh. Use a fixed acceleration in game time.
        const double Drop = 80.0*FallTime + 1090.0*FallTime*FallTime;
        Falling->SetActorLocation(FallStart - FVector(0,0,FMath::Min(Drop,336.0)), false,
            nullptr, ETeleportType::TeleportPhysics);
        if (Drop>=336.0) FinishFall();
        return;
    }

    if (Holes.IsEmpty() || !Owner.IsValid() || !Slab.IsValid()) return;
    ACharacter* Player = UGameplayStatics::GetPlayerCharacter(Owner.Get(),0);
    if (!IsValid(Player) || !IsHole(Player->GetActorLocation())) return;
    UCapsuleComponent* Capsule = Player->GetCapsuleComponent();
    const double Feet = Player->GetActorLocation().Z - Capsule->GetScaledCapsuleHalfHeight();
    if (Feet>Fracture::DeckZ+24.0) return;
    UActorComponent* Health=Fracture::HealthFor(Player);
    if (!Fracture::Alive(Health)) return;
    FallingPlayer=Player;
    FallingHealth=Health;
    FallStart=Player->GetActorLocation();
    FallTime=0;
    // The gameplay camera uses spring follow. Freeze that rig at its current
    // view through the fall and game-over screen, leaving test cameras alone.
    if (APlayerController* PC = Cast<APlayerController>(Player->GetController()))
    {
        AActor* View = PC->GetViewTarget();
        if (IsValid(View) && View->GetClass()->GetFName()==TEXT("BP_ActiveCamera_C"))
            View->SetActorTickEnabled(false);
        Player->DisableInput(PC);
    }
    if (UAnimInstance* Anim = Player->GetMesh()->GetAnimInstance()) Anim->Montage_Stop(.04f);
    Player->SetBase(nullptr);
    UCharacterMovementComponent* Movement=Player->GetCharacterMovement();
    Movement->StopMovementImmediately();
    // The shared navigation slab is still present. MOVE_Falling would land
    // on it, and a roll completion callback can switch movement back on.
    // This is a lethal fall, so keep the death state for this pawn.
    Movement->DisableMovement();
    Movement->SetComponentTickEnabled(false);
    Player->SetActorEnableCollision(false);
    UE_LOG(LogTemp, Display, TEXT("Fracture fall started Z=%.1f"),FallStart.Z);
}

void FFractureFloor::FinishFall()
{
    ACharacter* Player=FallingPlayer.Get();
    UActorComponent* Health=FallingHealth.Get();
    FallingPlayer.Reset();
    FallingHealth.Reset();
    if (Player && Player->GetWorld() && !Player->GetWorld()->bIsTearingDown &&
        Fracture::Alive(Health))
    {
        UE_LOG(LogTemp, Display, TEXT("Fracture fall landed Z=%.1f, applying lethal damage"),
            Player->GetActorLocation().Z);
        Fracture::LethalFall(Health);
        UE_LOG(LogTemp, Display, TEXT("Fracture fall complete IsDead=%d"),
            IsValid(Health) && !Fracture::Alive(Health) ? 1 : 0);
    }
}

void FFractureFloor::Cleanup()
{
    ClearWarning();
    if (IsFalling()) FinishFall();
    for (const FTile& T : Holes) if (T.Stone.IsValid()) T.Stone->SetVisibility(true);
    Holes.Reset();
    RebuildBed();
    Tiles.Reset();
    CrackMaterial.Reset();
    Mortar.Reset();
    Slab.Reset();
    Owner.Reset();
}

