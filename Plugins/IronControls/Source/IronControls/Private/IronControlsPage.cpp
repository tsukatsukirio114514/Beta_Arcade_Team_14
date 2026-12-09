#include "IronControls.h"
#include "SControlsKeyLights.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/Button.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Materials/MaterialInterface.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Text/STextBlock.h"
#include "UObject/ConstructorHelpers.h"

UIronControlsPage::UIronControlsPage(const FObjectInitializer& Init) : Super(Init)
{
    SetIsFocusable(true);
    static ConstructorHelpers::FObjectFinder<UTexture2D> Keyboard(TEXT("/Game/Assets/UI/Controls/T_Controls_KeyboardMouse"));
    static ConstructorHelpers::FObjectFinder<UTexture2D> Pad(TEXT("/Game/Assets/UI/Controls/T_Controls_Controller"));
    static ConstructorHelpers::FObjectFinder<UFont> Font(TEXT("/Game/Assets/UI/Fonts/F_HUDPixel_Font"));
    KeyboardArt = Keyboard.Object;
    ControllerArt = Pad.Object;
    PixelFont = Font.Object;
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Pressed(TEXT("/Game/Assets/UI/Controls/M_ControlsKeyPressed"));
    KeyPressedMaterial = Pressed.Object;
}

TSharedRef<SWidget> UIronControlsPage::RebuildWidget()
{
    KeyboardBrush.SetResourceObject(KeyboardArt);
    ControllerBrush.SetResourceObject(ControllerArt);
    TSharedRef<SConstraintCanvas> Canvas = SNew(SConstraintCanvas);
    auto Place = [&](float X, float Y, float W, float H, TSharedRef<SWidget> Item)
    {
        Canvas->AddSlot().Anchors(FAnchors(0, 0)).Alignment(FVector2D::ZeroVector).Offset(FMargin(X, Y, W, H))[Item];
    };
    Place(0, 0, 1920, 1080, SNew(SImage).Image_Lambda([this]() -> const FSlateBrush*
    {
        return bControllerPage ? &ControllerBrush : &KeyboardBrush;
    }));
    Place(0, 0, 1920, 1080, SAssignNew(KeyLights, SControlsKeyLights).Material(KeyPressedMaterial)
        .Visibility_Lambda([this]() { return bControllerPage ? EVisibility::Collapsed : EVisibility::HitTestInvisible; }));
    Place(0, 0, 1920, 1080, SAssignNew(PadLights, SControlsKeyLights).Controller(true)
        .Visibility_Lambda([this]() { return bControllerPage ? EVisibility::HitTestInvisible : EVisibility::Collapsed; }));
    auto Hotspot = [](const FText& Name, FOnClicked Action)
    {
        return SNew(SButton).ButtonStyle(FCoreStyle::Get(), "NoBorder").ContentPadding(0)
            .IsFocusable(false).ToolTipText(Name).Cursor(EMouseCursor::Hand).OnClicked(Action);
    };
    Place(1118, 101, 392, 58, Hotspot(NSLOCTEXT("IronControls", "Keyboard", "Keyboard / Mouse"), FOnClicked::CreateUObject(this, &ThisClass::Select, false)));
    Place(1524, 101, 300, 58, Hotspot(NSLOCTEXT("IronControls", "Controller", "Controller"), FOnClicked::CreateUObject(this, &ThisClass::Select, true)));
    Place(76, 995, 185, 75, Hotspot(NSLOCTEXT("IronControls", "Back", "Back"), FOnClicked::CreateUObject(this, &ThisClass::Back)));
    Place(550, 1011, 1274, 50, SNew(STextBlock)
        .Font(FSlateFontInfo(PixelFont, 16)).Justification(ETextJustify::Right)
        .ColorAndOpacity(FLinearColor::FromSRGBColor(FColor(190,192,180)))
        .Text_Lambda([this]()
        {
            const auto* Guide = UGameInstance::GetSubsystem<UIronControlsSubsystem>(GetGameInstance());
            return Guide && Guide->IsGamepad() ? NSLOCTEXT("IronControls", "PadHint", "LB / RB   SWITCH PAGE      B   BACK")
                : NSLOCTEXT("IronControls", "KeysHint", "LEFT / RIGHT   SWITCH PAGE      ESC   BACK");
        }));
    return SNew(SBorder).Padding(0).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(.008f,.011f,.017f))
        [SNew(SScaleBox).Stretch(EStretch::ScaleToFit).HAlign(HAlign_Center).VAlign(VAlign_Center)
            [SNew(SBox).WidthOverride(1920).HeightOverride(1080)[Canvas]]];
}

void UIronControlsPage::DeviceChanged(bool bPad)
{
    if (!bManual && bControllerPage != bPad)
    {
        ClearFeedback();
        bControllerPage = bPad;
    }
}

FReply UIronControlsPage::Select(bool bPad)
{
    bManual = true;
    if (bControllerPage != bPad) ClearFeedback();
    bControllerPage = bPad;
    return FReply::Handled().SetUserFocus(TakeWidget(), EFocusCause::SetDirectly);
}

FReply UIronControlsPage::NativeOnMouseButtonDown(const FGeometry&, const FPointerEvent&)
{
    // Buttons handle their own clicks. A click on the diagram stays inside this modal.
    return FReply::Handled().SetUserFocus(TakeWidget(), EFocusCause::Mouse);
}

FReply UIronControlsPage::Back()
{
    GetGameInstance()->GetSubsystem<UIronControlsSubsystem>()->Close(this);
    return FReply::Handled();
}

FReply UIronControlsPage::NativeOnKeyDown(const FGeometry&, const FKeyEvent& E)
{
    FKey Key = E.GetKey();
    if (E.IsRepeat()) return FReply::Handled();
    if (Key.IsGamepadKey() && PadLights)
    {
        // Let the player try a navigation button in a chord. Only a solo release navigates.
        const bool bNavigation = Key == EKeys::Gamepad_LeftShoulder || Key == EKeys::Gamepad_RightShoulder
            || Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_DPad_Right
            || Key == EKeys::Gamepad_FaceButton_Right || Key == EKeys::Gamepad_Special_Right;
        PadNavigationKey = bNavigation && !PadLights->HasHeldInput() ? Key : FKey();
        PadLights->SetKey(Key, true);
        return FReply::Handled();
    }
    SetGuideKey(Key, true);
    if (Key == EKeys::Left) return Select(false);
    if (Key == EKeys::Right) return Select(true);
    if (Key == EKeys::Escape || Key == EKeys::P)
        BackKey = Key;
    return FReply::Handled();
}

FReply UIronControlsPage::NativeOnKeyUp(const FGeometry&, const FKeyEvent& E)
{
    const FKey Key = E.GetKey();
    if (Key.IsGamepadKey() && PadLights)
    {
        const bool bNavigate = Key == PadNavigationKey && PadLights->HasHeldInput();
        PadLights->SetKey(Key, false);
        if (!bNavigate) return FReply::Handled();
        PadNavigationKey = FKey();
        if (Key == EKeys::Gamepad_LeftShoulder || Key == EKeys::Gamepad_DPad_Left) return Select(false);
        if (Key == EKeys::Gamepad_RightShoulder || Key == EKeys::Gamepad_DPad_Right) return Select(true);
        return Back();
    }
    SetGuideKey(E.GetKey(), false);
    if (BackKey.IsValid() && E.GetKey() == BackKey)
    {
        BackKey = FKey();
        return Back();
    }
    return FReply::Handled();
}

FReply UIronControlsPage::NativeOnAnalogValueChanged(const FGeometry& Geometry, const FAnalogInputEvent& Event)
{
    if (!Event.GetKey().IsGamepadKey()) return Super::NativeOnAnalogValueChanged(Geometry, Event);
    if (PadLights && PadLights->SetAxis(Event.GetKey(), Event.GetAnalogValue()))
        PadNavigationKey = FKey();
    return FReply::Handled();
}

void UIronControlsPage::SetGuideKey(FKey Key, bool bDown)
{
    if (KeyLights && !bControllerPage) KeyLights->SetKey(Key, bDown);
}

void UIronControlsPage::PulseWheel()
{
    if (KeyLights && !bControllerPage) KeyLights->PulseWheel();
}

void UIronControlsPage::NativeOnRemovedFromFocusPath(const FFocusEvent& Event)
{
    ClearFeedback();
    Super::NativeOnRemovedFromFocusPath(Event);
}

void UIronControlsPage::ClearFeedback()
{
    if (KeyLights) KeyLights->Clear();
    if (PadLights) PadLights->Clear();
    BackKey = FKey();
    PadNavigationKey = FKey();
}

void UIronControlsPage::ReleaseSlateResources(bool bReleaseChildren)
{
    Super::ReleaseSlateResources(bReleaseChildren);
    KeyLights.Reset();
    PadLights.Reset();
}

void UIronPauseMenu::NativeConstruct()
{
    APlayerController* PC = GetOwningPlayer();
    if (PC) bCursorBeforePause = PC->bShowMouseCursor;
    Super::NativeConstruct();
    if (PC) PC->SetShowMouseCursor(true);
    if (ControlsButton)
    {
        ControlsButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenControls);
        if (UWidget* Resume = GetWidgetFromName(TEXT("ResumeButton")))
        {
            Resume->SetNavigationRuleExplicit(EUINavigation::Down, ControlsButton);
            ControlsButton->SetNavigationRuleExplicit(EUINavigation::Up, Resume);
            if (PC) Resume->SetUserFocus(PC);
        }
    }
}

void UIronPauseMenu::NativeDestruct()
{
    if (APlayerController* PC = GetOwningPlayer()) PC->SetShowMouseCursor(bCursorBeforePause);
    Super::NativeDestruct();
}

void UIronPauseMenu::OpenControls()
{
    GetGameInstance()->GetSubsystem<UIronControlsSubsystem>()->Open(GetOwningPlayer(), this);
}

void UIronPauseMenu::RestoreFocus()
{
    UWidgetBlueprintLibrary::SetInputMode_UIOnlyEx(GetOwningPlayer(), ControlsButton, EMouseLockMode::DoNotLock, true);
    ControlsButton->SetUserFocus(GetOwningPlayer());
}

FReply UIronPauseMenu::NativeOnPreviewKeyDown(const FGeometry& G, const FKeyEvent& E)
{
    if (!E.IsRepeat() && (E.GetKey() == EKeys::Escape || E.GetKey() == EKeys::P))
    {
        if (UFunction* Resume = FindFunction(TEXT("ResumePlay"))) ProcessEvent(Resume, nullptr);
        return FReply::Handled();
    }
    return Super::NativeOnPreviewKeyDown(G, E);
}
