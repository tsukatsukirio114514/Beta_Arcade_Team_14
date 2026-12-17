#pragma once

#include "Camera/CameraModifier.h"
#include "RampageCamera.generated.h"

// A local view offset only. Never changes the pawn, controller or camera rig.
UCLASS(Transient, NotBlueprintable)
class URampageCamera final : public UCameraModifier
{
    GENERATED_BODY()

public:
    // Set each phase's sustained strength in [0, 1]. Set to zero to fade out.
    float Rumble = 0.f;
    void Punch(float Strength);
    void Contact(FVector Direction, bool OnHero);
    virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV) override;

private:
    static constexpr float KickDuration = 0.30f;
    static constexpr float ContactDuration = .155f;
    float ContactAge = ContactDuration;
    FVector Recoil = FVector::ZeroVector;
    float KickAge = KickDuration;
    float KickStrength = 0.f;
    float RumbleWeight = 0.f;
    float Clock = 0.f;
};
