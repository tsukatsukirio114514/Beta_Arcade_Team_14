#include "BreachWalls.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "NavAreas/NavArea_Obstacle.h"
#include "NavModifierVolume.h"

void RampageRubble(AActor* Owner, FVector GroundPoint, bool bWall);

namespace
{
    FVector2D ClosestWallPoint(const FVector2D& P, const FVector2D& Half)
    {
        return FVector2D(FMath::Clamp(P.X, -Half.X, Half.X), FMath::Clamp(P.Y, -Half.Y, Half.Y));
    }

    // Exact 2D swept disc against a local rectangle. Distinguish the four rounded
    // corners from the flat faces so a diagonal near-miss does not break a wall.
    // 2 is beyond the end of the segment, including for a stationary sweep.
    double SweepWallRect(FVector2D P, FVector2D D, FVector2D Half, double Radius)
    {
        const double RadiusSq = Radius * Radius;
        if ((P - ClosestWallPoint(P, Half)).SizeSquared() <= RadiusSq)
        {
            return 0.0;
        }

        const double LengthSq = D.SizeSquared();
        if (LengthSq <= UE_DOUBLE_SMALL_NUMBER)
        {
            return 2.0;
        }

        double Best = 2.0;
        for (int32 Axis = 0; Axis < 2; ++Axis)
        {
            if (FMath::Abs(D[Axis]) <= UE_DOUBLE_SMALL_NUMBER)
            {
                continue;
            }
            const double Face = D[Axis] > 0.0 ? -Half[Axis] - Radius : Half[Axis] + Radius;
            const double T = (Face - P[Axis]) / D[Axis];
            const int32 Other = 1 - Axis;
            if (T >= 0.0 && T <= 1.0 && T < Best &&
                FMath::Abs(P[Other] + D[Other] * T) <= Half[Other])
            {
                Best = T;
            }
        }

        for (double X : {-Half.X, Half.X})
        {
            for (double Y : {-Half.Y, Half.Y})
            {
                const FVector2D Diff = P - FVector2D(X, Y);
                const double B = FVector2D::DotProduct(Diff, D);
                const double Disc = B * B - LengthSq * (Diff.SizeSquared() - RadiusSq);
                if (B < 0.0 && Disc >= 0.0)
                {
                    const double T = (-B - FMath::Sqrt(Disc)) / LengthSq;
                    if (T >= 0.0 && T <= 1.0 && T < Best)
                    {
                        Best = T;
                    }
                }
            }
        }
        return Best;
    }
}

bool FBreachWalls::Init(ACharacter* Boss)
{
    Cleanup();
    if (!IsValid(Boss) || !Boss->GetWorld())
    {
        return false;
    }

    Source = Boss;
    UWorld* World = Boss->GetWorld();
    int32 OuterCount = 0;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        AActor* Actor = *It;
        TInlineComponentArray<UStaticMeshComponent*> Components(Actor);
        if (Components.Num() < 5)
        {
            continue;
        }

        // The two arena maps group mesh components by side (10 panels + 5 piers)
        // and by cover (2 panels + 3 piers). No editor labels or world yaw assumed.
        TArray<FPiece> Parts;
        int32 Panels = 0;
        int32 Piers = 0;
        for (UStaticMeshComponent* Mesh : Components)
        {
            UStaticMesh* Asset = Mesh->GetStaticMesh();
            if (!Asset)
            {
                continue;
            }

            const FString Path = Asset->GetPathName();
            if (Path == TEXT("/Game/Assets/STRUCTURE/MESH/Wall_Straight_2G.Wall_Straight_2G"))
            {
                ++Panels;
            }
            else if (Path == TEXT("/Game/Assets/STRUCTURE/MESH/Pillar_A.Pillar_A"))
            {
                ++Piers;
            }
            else
            {
                continue;
            }

            const FBox LocalBox = Asset->GetBoundingBox();
            const FTransform& Xf = Mesh->GetComponentTransform();
            const FVector Extent = LocalBox.GetExtent() * Xf.GetScale3D().GetAbs();
            FVector Center = Xf.TransformPosition(LocalBox.GetCenter());
            // Both room meshes begin at Z=9; the walkable slab ends at Z=24.
            Center.Z += 15.0 - Extent.Z;
            Parts.Add(FPiece{Mesh, Center, Xf.GetRotation(), FVector2D(Extent.X, Extent.Y)});
        }

        if (Panels == 2 && Piers == 3)
        {
            FSection& Cover = Sections.AddDefaulted_GetRef();
            Cover.Pieces = MoveTemp(Parts);
            TArray<AActor*> Children;
            Actor->GetAttachedActors(Children);
            for (AActor* Child : Children)
            {
                ANavModifierVolume* Pad = Cast<ANavModifierVolume>(Child);
                if (Pad && Pad->GetAreaClass() == UNavArea_Obstacle::StaticClass())
                {
                    Cover.Clearance.Add(Pad);
                }
            }
        }
        else if (Panels >= 4 && Piers >= 3)
        {
            for (const FPiece& Part : Parts)
            {
                FSection& Fence = Sections.AddDefaulted_GetRef();
                Fence.bOuter = true;
                Fence.Pieces.Add(Part);
                ++OuterCount;
            }
        }
    }

    return OuterCount > 0;
}

bool FBreachWalls::FSection::Sweep(const FVector& From, const FVector& Delta, double Radius,
                                  double& Time, FVector& Impact) const
{
    Time = 2.0;
    for (const FPiece& Part : Pieces)
    {
        const UStaticMeshComponent* Mesh = Part.Mesh.Get();
        if (!Mesh || Mesh->bHiddenInGame || !Mesh->IsVisible() || Mesh->GetOwner()->IsHidden())
        {
            continue;
        }
        const FVector2D P(Part.Rotation.UnrotateVector(From - Part.Center));
        const FVector2D D(Part.Rotation.UnrotateVector(Delta));
        const double T = SweepWallRect(P, D, Part.HalfSize, FMath::Max(Radius, 0.0));
        if (T < Time)
        {
            Time = T;
            const FVector2D Hit = ClosestWallPoint(P + D * Time, Part.HalfSize);
            Impact = Part.Center + Part.Rotation.RotateVector(FVector(Hit.X, Hit.Y, 0.0));
        }
    }
    return Time <= 1.0;
}

bool FBreachWalls::TraceWall(FVector From, FVector To, float Radius, FVector& StopPoint, bool& bPerimeter) const
{
    To.Z = From.Z;
    StopPoint = To;
    bPerimeter = false;
    double First = 2.0;
    for (const FSection& Section : Sections)
    {
        double Time;
        FVector Impact;
        if (Section.Sweep(From, To - From, Radius, Time, Impact) && Time < First)
        {
            First = Time;
            bPerimeter = Section.bOuter;
            StopPoint = From + (To - From) * First;
        }
    }
    return First <= 1.0;
}

int32 FBreachWalls::BreakAlong(FVector From, FVector To, float Radius, bool bPerimeterOnly)
{
    ACharacter* Boss = Source.Get();
    if (!Boss)
    {
        return 0;
    }
    To.Z = From.Z;
    int32 Count = 0;
    for (FSection& Section : Sections)
    {
        if (Section.Pieces.IsEmpty() || (bPerimeterOnly && !Section.bOuter))
        {
            continue;
        }
        double Time;
        FVector Impact;
        if (!Section.Sweep(From, To - From, Radius, Time, Impact))
        {
            continue;
        }

        for (const FPiece& Part : Section.Pieces)
        {
            if (UStaticMeshComponent* Mesh = Part.Mesh.Get())
            {
                Mesh->SetHiddenInGame(true);
                // Keep the original physical perimeter for the player, AI and
                // ordinary charges. Only the scripted breach crosses this line.
                if (!Section.bOuter)
                {
                    Mesh->SetCanEverAffectNavigation(false);
                    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                }
            }
        }
        // Removing the area class updates the navigation octree. The arena uses
        // dynamic Recast, so no full rebuild or stale high-cost pads are needed.
        for (const auto& Pad : Section.Clearance)
        {
            if (ANavModifierVolume* Volume = Pad.Get())
            {
                Volume->SetAreaClass(nullptr);
            }
        }
        Section.Pieces.Reset();
        Section.Clearance.Reset();
        ++Count;
        RampageRubble(Boss, Impact, true);
    }
    return Count;
}

void FBreachWalls::Cleanup()
{
    Source.Reset();
    Sections.Reset();
}

