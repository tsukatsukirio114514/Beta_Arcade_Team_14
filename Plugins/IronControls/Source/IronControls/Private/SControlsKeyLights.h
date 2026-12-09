#pragma once

#include "Widgets/SLeafWidget.h"
#include "InputCoreTypes.h"
#include "Styling/SlateBrush.h"

class UMaterialInterface;

class SControlsKeyLights final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SControlsKeyLights) : _Material(nullptr), _Controller(false) {}
        SLATE_ARGUMENT(UMaterialInterface*, Material)
        SLATE_ARGUMENT(bool, Controller)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    void SetKey(FKey Key, bool bDown);
    bool SetAxis(FKey Axis, float Value);
    bool HasHeldInput() const;
    void PulseWheel();
    void Clear();
    virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1920, 1080); }
    virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullRect,
        FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override;

private:
    struct FKeyCap
    {
        FIntRect Rect;
        FSlateBrush Brush;
        bool bHeld = false;
        bool bAxisHeld = false;
        double FadeEnd = 0;
    };
    void StartFade(FKeyCap& Cap);
    EActiveTimerReturnType Animate(double Time, float Delta);
    void OnActivation(bool bActive);
    void AddControllerCaps();
    TMap<FKey, FKeyCap> Caps;
    bool bController = false;
    bool bAnimating = false;
};
