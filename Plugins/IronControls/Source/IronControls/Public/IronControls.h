#pragma once
#include "Blueprint/UserWidget.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "IronControls.generated.h"

class IInputProcessor;
class SControlsKeyLights;
class UMaterialInterface;
class UButton;
class UFont;
class UTexture2D;
class UIronPauseMenu;

class UIronControlsPage;

// One local guide at a time. Device history survives travel from the title screen.
UCLASS()
class IRONCONTROLS_API UIronControlsSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    void NoteInput(bool bGamepad);
    void Open(APlayerController* Owner, UIronPauseMenu* Pause);
    void Close(UIronControlsPage* Page);
    bool IsGamepad() const { return bLastGamepad; }
    UIronControlsPage* GetActivePage() const { return ActivePage.Get(); }
private:
    void AfterWorldTick(UWorld* World, ELevelTick Tick, float Delta);
    void RemoveSpawnCover();
    FDelegateHandle SpawnCheck;
    TSharedPtr<IInputProcessor> InputObserver;
    TWeakObjectPtr<UIronControlsPage> ActivePage;
    TWeakObjectPtr<UUserWidget> SpawnCover;
    TWeakObjectPtr<UIronPauseMenu> ReturnMenu;
    TWeakObjectPtr<UWorld> CheckedWorld;
    bool bSpawnGuidePending = false;
    bool bLastGamepad = false;
    bool bPreviousCursor = false;
};

UCLASS()
class IRONCONTROLS_API UIronControlsPage : public UUserWidget
{
    GENERATED_BODY()
public:
    UIronControlsPage(const FObjectInitializer& Initializer);
    void DeviceChanged(bool bPad);
    void SetGuideKey(FKey Key, bool bDown);
    void PulseWheel();
    UPROPERTY(BlueprintReadOnly, Category="Controls") bool bControllerPage = false;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void ReleaseSlateResources(bool bReleaseChildren) override;
    virtual void NativeOnRemovedFromFocusPath(const FFocusEvent& Event) override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
    virtual FReply NativeOnKeyUp(const FGeometry& Geometry, const FKeyEvent& Key) override;
    virtual FReply NativeOnAnalogValueChanged(const FGeometry& Geometry, const FAnalogInputEvent& Event) override;
private:
    void ClearFeedback();
    FReply Select(bool bPad);
    FReply Back();
    UPROPERTY() TObjectPtr<UTexture2D> KeyboardArt;
    UPROPERTY() TObjectPtr<UTexture2D> ControllerArt;
    UPROPERTY() TObjectPtr<UFont> PixelFont;
    UPROPERTY() TObjectPtr<UMaterialInterface> KeyPressedMaterial;
    TSharedPtr<SControlsKeyLights> KeyLights;
    TSharedPtr<SControlsKeyLights> PadLights;
    FSlateBrush KeyboardBrush;
    FSlateBrush ControllerBrush;
    bool bManual = false;
    FKey BackKey;
    FKey PadNavigationKey;
};

UCLASS()
class IRONCONTROLS_API UIronPauseMenu : public UUserWidget
{
    GENERATED_BODY()
public:
    void RestoreFocus();
protected:
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
private:
    UFUNCTION() void OpenControls();
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UButton> ControlsButton;
    bool bCursorBeforePause = false;
};
