#pragma once

#include "CoreMinimal.h"

class ACharacter;
class ANavModifierVolume;
class UStaticMeshComponent;

// Per-encounter geometry cache. Never stores hard references to a PIE world.
class FBreachWalls
{
public:
    bool Init(ACharacter* Boss);
    int32 BreakAlong(FVector From, FVector To, float Radius, bool bPerimeterOnly);
    bool TraceWall(FVector From, FVector To, float Radius, FVector& StopPoint, bool& bPerimeter) const;
    void Cleanup();

private:
    struct FPiece
    {
        TWeakObjectPtr<UStaticMeshComponent> Mesh;
        FVector Center;
        FQuat Rotation;
        FVector2D HalfSize;
    };

    // One independently breakable facade segment or one complete L-shaped cover.
    struct FSection
    {
        TArray<FPiece> Pieces;
        TArray<TWeakObjectPtr<ANavModifierVolume>> Clearance;
        bool bOuter = false;

        bool Sweep(const FVector& From, const FVector& Delta, double Radius, double& Time, FVector& Impact) const;
    };

    TWeakObjectPtr<ACharacter> Source;
    TArray<FSection> Sections;
};

