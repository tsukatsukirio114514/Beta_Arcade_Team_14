#pragma once

#include "CoreMinimal.h"

class ACharacter;
class UActorComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;

// Runtime state of the two 20x20 modular boss arenas. All components are
// transient and owned by map actors. No shared mesh asset is modified.
class FFractureFloor
{
public:
    void Init(ACharacter* Boss, UMaterialInterface* Glow);
    void Tick(float Delta);
    void Warn();
    void Collapse();
    void ClearWarning();
    void Cleanup();
    bool CanBreak() const;
    bool IsHole(const FVector& WorldLocation) const;
    void GetHoles(TArray<FVector>& Out) const;
    bool IsFalling() const { return FallingPlayer.IsValid(); }

private:
    struct FTile
    {
        FIntPoint Cell;
        FVector Ground;
        TWeakObjectPtr<UStaticMeshComponent> Stone;
    };

    TWeakObjectPtr<ACharacter> Owner;
    TWeakObjectPtr<UStaticMeshComponent> Slab;
    TWeakObjectPtr<UStaticMeshComponent> Mortar;
    TArray<FTile> Tiles;
    TArray<FTile> Warnings;
    TArray<FTile> Holes;
    TArray<TWeakObjectPtr<UStaticMeshComponent>> BedPieces;
    TWeakObjectPtr<UInstancedStaticMeshComponent> Cracks;
    TWeakObjectPtr<UInstancedStaticMeshComponent> Embers;
    TWeakObjectPtr<UMaterialInterface> CrackMaterial;
    TWeakObjectPtr<UMaterialInstanceDynamic> EmberColor;
    double WarningStart = 0;

    TWeakObjectPtr<ACharacter> FallingPlayer;
    TWeakObjectPtr<UActorComponent> FallingHealth;
    FVector FallStart = FVector::ZeroVector;
    float FallTime = 0;
    bool IsAvailable(const FTile& Tile) const;
    bool DrawWarning();
    void RebuildBed();
    void FinishFall();
};

