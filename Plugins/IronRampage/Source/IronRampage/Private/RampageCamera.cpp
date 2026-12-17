#include "RampageCamera.h"

#include "Camera/CameraTypes.h"
#include "Math/UnrealMathUtility.h"

void URampageCamera::Punch(float Strength)
{
    if (Strength <= 0.f)
    {
        return;
    }

    // Several wall pieces can break on the same frame. Retain only the
    // unspent part of the previous kick and limit the combined amplitude.
    const float Remaining = 1.f - KickAge / KickDuration;
    KickStrength = FMath::Min(1.3f, Strength + KickStrength * Remaining * Remaining);
    KickAge = 0.f;
}

void URampageCamera::Contact(FVector Direction, bool OnHero)
{
    // A sharp horizontal strike is separate from the slower vertical ground kick.
    // A second hit can redirect the view but cannot stack an unlimited offset.
    Recoil = Direction * (OnHero ? 16.0 : 10.5);
    ContactAge = 0.f;
}

bool URampageCamera::ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV)
{
    if (Super::ModifyCamera(DeltaTime, InOutPOV))
    {
        return true;
    }

    const float Dt = FMath::Max(DeltaTime, 0.f);
    RumbleWeight = FMath::FInterpConstantTo(RumbleWeight, FMath::Clamp(Rumble, 0.f, 1.f), Dt, 12.f);
    if (RumbleWeight <= 0.f && KickAge >= KickDuration && ContactAge >= ContactDuration)
    {
        return false;
    }

    // Multiples of 0.1 Hz keep the ten-second wrap seamless at any frame rate.
    Clock = FMath::Fmod(Clock + Dt, 10.f);
    const float T = Clock * UE_TWO_PI;
    const float Side = 6.9f * FMath::Sin(8.3f * T) + 3.5f * FMath::Sin(11.7f * T);
    const float Up = 10.6f * FMath::Sin(9.4f * T) + 5.5f * FMath::Cos(6.1f * T);

    // Sample age zero first so a landing always gets its initial downstroke.
    const float K = KickAge * UE_TWO_PI;
    const float Kick = KickStrength * FMath::Square(1.f - KickAge / KickDuration);
    KickAge = FMath::Min(KickDuration, KickAge + Dt);
    const float X = Side * RumbleWeight + 8.f * Kick * FMath::Sin(9.f * K);
    const float Y = Up * RumbleWeight - 24.f * Kick * FMath::Cos(6.2f * K);

    // Camera-plane translation in cm, with a shared cap for rumble and impacts.
    FVector Offset(0.f, X, Y);
    if (ContactAge < ContactDuration)
    {
        const FVector Local = InOutPOV.Rotation.UnrotateVector(Recoil);
        const float Phase = ContactAge / ContactDuration;
        const float Snap = FMath::Square(1.f - Phase) * FMath::Cos(Phase * UE_TWO_PI * 1.45f);
        Offset += FVector(0.0, Local.Y, Local.Z) * Snap;
        ContactAge = FMath::Min(ContactAge + Dt, ContactDuration);
    }
    InOutPOV.Location += InOutPOV.Rotation.RotateVector(Offset.GetClampedToMaxSize(31.0)) * Alpha;
    return false;
}
