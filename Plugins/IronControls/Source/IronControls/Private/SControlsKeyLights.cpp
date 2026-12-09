#include "SControlsKeyLights.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "Materials/MaterialInterface.h"
#include "Rendering/DrawElements.h"

namespace { constexpr double ReleaseSeconds = 0.08; }

void SControlsKeyLights::Construct(const FArguments& Args)
{
    FSlateApplication::Get().OnApplicationActivationStateChanged().AddSP(this, &SControlsKeyLights::OnActivation);
    bController = Args._Controller;
    if (bController)
    {
        AddControllerCaps();
        return;
    }
    // Pixel bounds in the approved 1920 x 1080 keyboard illustration.
    auto Add = [&](FKey Key, FIntRect Rect)
    {
        FKeyCap& Cap = Caps.Add(Key);
        Cap.Rect = Rect;
        Cap.Brush.SetResourceObject(Args._Material);
        Cap.Brush.DrawAs = ESlateBrushDrawType::Image;
        Cap.Brush.SetUVRegion(FBox2f(FVector2f(Rect.Min.X / 1920.f, Rect.Min.Y / 1080.f),
                                    FVector2f(Rect.Max.X / 1920.f, Rect.Max.Y / 1080.f)));
    };
    Add(EKeys::Two,       {237,324,283,356});
    Add(EKeys::Tab,       {145,362,211,394});
    Add(EKeys::Q,         {213,362,257,394});
    Add(EKeys::W,         {259,362,303,394});
    Add(EKeys::E,         {305,362,349,394});
    Add(EKeys::A,         {221,400,265,432});
    Add(EKeys::S,         {267,400,311,432});
    Add(EKeys::D,         {313,400,357,432});
    Add(EKeys::LeftShift, {145,438,241,470});
    Add(EKeys::SpaceBar,  {269,478,461,504});
    Add(EKeys::LeftMouseButton,   {605,328,657,416});
    Add(EKeys::MiddleMouseButton, {656,341,671,383});
}

void SControlsKeyLights::AddControllerCaps()
{
    // Positions in T_Controls_Controller. A translucent fill keeps the original button letters visible.
    const FLinearColor Fill = FLinearColor::FromSRGBColor(FColor(245, 189, 100, 145));
    const FLinearColor Edge = FLinearColor::FromSRGBColor(FColor(255, 226, 164));
    auto Add = [&](FKey Key, FIntRect Rect, float Radius = 2.f)
    {
        FKeyCap& Cap = Caps.Add(Key);
        Cap.Rect = Rect;
        Cap.Brush = FSlateRoundedBoxBrush(Fill, Radius, Edge, 2.f);
    };
    Add(EKeys::Gamepad_FaceButton_Top,    {565,322,591,349}, 13);
    Add(EKeys::Gamepad_FaceButton_Bottom, {565,374,591,401}, 13);
    Add(EKeys::Gamepad_FaceButton_Left,   {539,348,565,375}, 13);
    Add(EKeys::Gamepad_FaceButton_Right,  {591,348,617,375}, 13);
    Add(EKeys::Gamepad_LeftTrigger,       {325,277,398,296}, 6);
    Add(EKeys::Gamepad_RightTrigger,      {519,278,592,295}, 6);
    Add(EKeys::Gamepad_LeftShoulder,      {334,297,413,306}, 4);
    Add(EKeys::Gamepad_RightShoulder,     {510,295,589,305}, 4);
    Add(EKeys::Gamepad_Special_Left,      {430,352,449,364}, 4);
    Add(EKeys::Gamepad_Special_Right,     {477,352,496,364}, 4);
    Add(EKeys::Gamepad_DPad_Up,           {396,396,412,416});
    Add(EKeys::Gamepad_DPad_Down,         {396,431,412,450});
    Add(EKeys::Gamepad_DPad_Left,         {377,414,396,432});
    Add(EKeys::Gamepad_DPad_Right,        {412,414,431,432});
    // Stick clicks light the centre. Deflection lights the corresponding rim, including diagonals.
    Add(EKeys::Gamepad_LeftThumbstick,    {338,342,374,378}, 18);
    Add(EKeys::Gamepad_LeftStick_Up,      {346,330,366,336}, 3);
    Add(EKeys::Gamepad_LeftStick_Down,    {346,385,366,391}, 3);
    Add(EKeys::Gamepad_LeftStick_Left,    {326,350,332,371}, 3);
    Add(EKeys::Gamepad_LeftStick_Right,   {380,350,386,371}, 3);
    Add(EKeys::Gamepad_RightThumbstick,   {488,401,524,437}, 18);
    Add(EKeys::Gamepad_RightStick_Up,     {496,389,516,395}, 3);
    Add(EKeys::Gamepad_RightStick_Down,   {496,444,516,450}, 3);
    Add(EKeys::Gamepad_RightStick_Left,   {476,409,482,430}, 3);
    Add(EKeys::Gamepad_RightStick_Right,  {530,409,536,430}, 3);
}

bool SControlsKeyLights::SetAxis(FKey Axis, float Value)
{
    bool bNewPress = false;
    auto Update = [&](FKey Key, float Amount, float Threshold)
    {
        FKeyCap& Cap = Caps.FindChecked(Key);
        const bool bHeld = Amount > Threshold;
        if (Cap.bAxisHeld == bHeld) return;
        Cap.bAxisHeld = bHeld;
        bNewPress |= bHeld;
        Invalidate(EInvalidateWidgetReason::Paint);
    };
    auto Stick = [&](FKey Positive, FKey Negative)
    {
        Update(Positive, Value, .35f);
        Update(Negative, -Value, .35f);
    };
    if (Axis == EKeys::Gamepad_LeftX)        Stick(EKeys::Gamepad_LeftStick_Right, EKeys::Gamepad_LeftStick_Left);
    else if (Axis == EKeys::Gamepad_LeftY)   Stick(EKeys::Gamepad_LeftStick_Up, EKeys::Gamepad_LeftStick_Down);
    else if (Axis == EKeys::Gamepad_RightX)  Stick(EKeys::Gamepad_RightStick_Right, EKeys::Gamepad_RightStick_Left);
    else if (Axis == EKeys::Gamepad_RightY)  Stick(EKeys::Gamepad_RightStick_Up, EKeys::Gamepad_RightStick_Down);
    else if (Axis == EKeys::Gamepad_LeftTriggerAxis)  Update(EKeys::Gamepad_LeftTrigger, Value, .12f);
    else if (Axis == EKeys::Gamepad_RightTriggerAxis) Update(EKeys::Gamepad_RightTrigger, Value, .12f);
    return bNewPress;
}

bool SControlsKeyLights::HasHeldInput() const
{
    for (const auto& Entry : Caps)
        if (Entry.Value.bHeld || Entry.Value.bAxisHeld) return true;
    return false;
}

void SControlsKeyLights::SetKey(FKey Key, bool bDown)
{
    FKeyCap* Cap = Caps.Find(Key);
    if (!Cap || Cap->bHeld == bDown) return;
    Cap->bHeld = bDown;
    if (bDown) Cap->FadeEnd = 0;
    else if (!bController) StartFade(*Cap);
    Invalidate(EInvalidateWidgetReason::Paint);
}

void SControlsKeyLights::PulseWheel()
{
    FKeyCap& Wheel = Caps.FindChecked(EKeys::MiddleMouseButton);
    if (!Wheel.bHeld) StartFade(Wheel);
}

void SControlsKeyLights::StartFade(FKeyCap& Cap)
{
    Cap.FadeEnd = FPlatformTime::Seconds() + ReleaseSeconds;
    if (!bAnimating)
    {
        bAnimating = true;
        RegisterActiveTimer(0, FWidgetActiveTimerDelegate::CreateSP(this, &SControlsKeyLights::Animate));
    }
    Invalidate(EInvalidateWidgetReason::Paint);
}

EActiveTimerReturnType SControlsKeyLights::Animate(double, float)
{
    Invalidate(EInvalidateWidgetReason::Paint);
    const double Now = FPlatformTime::Seconds();
    for (const auto& Entry : Caps)
        if (Entry.Value.FadeEnd > Now) return EActiveTimerReturnType::Continue;
    bAnimating = false;
    return EActiveTimerReturnType::Stop;
}

void SControlsKeyLights::OnActivation(bool bActive)
{
    if (!bActive) Clear();
}

void SControlsKeyLights::Clear()
{
    for (auto& Entry : Caps)
    {
        Entry.Value.bHeld = false;
        Entry.Value.bAxisHeld = false;
        Entry.Value.FadeEnd = 0;
    }
    Invalidate(EInvalidateWidgetReason::Paint);
}

int32 SControlsKeyLights::OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
    FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, bool) const
{
    const double Now = FPlatformTime::Seconds();
    for (const auto& Entry : Caps)
    {
        const FKeyCap& Cap = Entry.Value;
        const float Alpha = Cap.bHeld || Cap.bAxisHeld ? 1.f : FMath::Clamp((Cap.FadeEnd - Now) / ReleaseSeconds, 0., 1.);
        if (Alpha <= 0.f) continue;
        FLinearColor Tint = Style.GetColorAndOpacityTint() * Cap.Brush.GetTint(Style);
        Tint.A *= Alpha;
        const auto Box = Geometry.ToPaintGeometry(FVector2f(Cap.Rect.Size()), FSlateLayoutTransform(FVector2f(Cap.Rect.Min)));
        FSlateDrawElement::MakeBox(Elements, Layer, Box, &Cap.Brush, ESlateDrawEffect::None, Tint);
    }
    return Layer;
}
