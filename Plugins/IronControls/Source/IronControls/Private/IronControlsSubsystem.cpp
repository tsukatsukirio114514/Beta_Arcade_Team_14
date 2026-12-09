#include "IronControls.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Modules/ModuleManager.h"
#include "Widgets/SViewport.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, IronControls)

namespace
{
class FGuideInputObserver final : public IInputProcessor
{
public:
    explicit FGuideInputObserver(UIronControlsSubsystem* InGuide) : Guide(InGuide) {}
    virtual void Tick(float, FSlateApplication&, TSharedRef<ICursor>) override {}
    virtual bool HandleKeyDownEvent(FSlateApplication&, const FKeyEvent& E) override
    {
        if (E.GetKey() != EKeys::Tab || !Guide.IsValid() || !Guide->GetActivePage())
            Note(E.GetKey().IsGamepadKey());
        return false;
    }
    virtual bool HandleAnalogInputEvent(FSlateApplication&, const FAnalogInputEvent& E) override
    {
        if (E.GetKey().IsGamepadKey() && FMath::Abs(E.GetAnalogValue()) > 0.35f) Note(true);
        return false;
    }
    virtual bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent& E) override { return PointerButton(E, true); }
    virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication&, const FPointerEvent& E) override { return PointerButton(E, true); }
    virtual bool HandleMouseButtonUpEvent(FSlateApplication&, const FPointerEvent& E) override { return PointerButton(E, false); }
    virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication&, const FPointerEvent& E, const FPointerEvent*) override
    {
        if (UIronControlsPage* Page = Note(false); Page && E.GetWheelDelta() != 0.f) Page->PulseWheel();
        return false;
    }
    virtual bool HandleMouseMoveEvent(FSlateApplication&, const FPointerEvent& E) override
    {
        if (E.GetCursorDelta().SizeSquared() > 9) Note(false);
        return false;
    }
private:
    TWeakObjectPtr<UIronControlsSubsystem> Guide;
    bool PointerButton(const FPointerEvent& E, bool bDown)
    {
        if (UIronControlsPage* Page = Note(false)) Page->SetGuideKey(E.GetEffectingButton(), bDown);
        return false;
    }
    UIronControlsPage* Note(bool bPad)
    {
        UIronControlsSubsystem* G = Guide.Get();
        if (!G) return nullptr;
#if WITH_EDITOR
        UGameViewportClient* V = G->GetGameInstance()->GetGameViewportClient();
        if (!V || !V->GetGameViewportWidget().IsValid() || !V->GetGameViewportWidget()->HasAnyUserFocusOrFocusedDescendants()) return nullptr;
#endif
        G->NoteInput(bPad);
        return G->GetActivePage();
    }
};
}

void UIronControlsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    if (IsRunningDedicatedServer() || IsRunningCommandlet()) return;
    SpawnCheck = FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &ThisClass::AfterWorldTick);
    if (FSlateApplication::IsInitialized())
    {
        InputObserver = MakeShared<FGuideInputObserver>(this);
        FSlateApplication::Get().RegisterInputPreProcessor(InputObserver);
    }
}

void UIronControlsSubsystem::Deinitialize()
{
    FWorldDelegates::OnWorldPostActorTick.Remove(SpawnCheck);
    if (InputObserver && FSlateApplication::IsInitialized())
        FSlateApplication::Get().UnregisterInputPreProcessor(InputObserver);
    InputObserver.Reset();
    RemoveSpawnCover();
    Super::Deinitialize();
}

void UIronControlsSubsystem::RemoveSpawnCover()
{
    if (UUserWidget* Cover = SpawnCover.Get()) Cover->RemoveFromParent();
    SpawnCover.Reset();
}

void UIronControlsSubsystem::NoteInput(bool bPad)
{
    if (bLastGamepad != bPad)
    {
        bLastGamepad = bPad;
        if (UIronControlsPage* Page = ActivePage.Get()) Page->DeviceChanged(bPad);
    }
}

void UIronControlsSubsystem::AfterWorldTick(UWorld* World, ELevelTick, float)
{
    if (World != GetWorld() || !World->HasBegunPlay() || World->GetNetMode() == NM_DedicatedServer) return;
    if (World != CheckedWorld.Get())
    {
        RemoveSpawnCover();
        CheckedWorld = World;
        bSpawnGuidePending = UGameplayStatics::GetCurrentLevelName(World, true) == TEXT("L_Map1_2");
        if (bSpawnGuidePending && World->URL.HasOption(TEXT("RunEntrance")))
        {
            // The controller reveals the room before releasing input. Keep it covered
            // until the guide can take focus, without intercepting any entrance input.
            auto* CoverClass = LoadClass<UUserWidget>(nullptr, TEXT("/Game/Blueprints/UI/RunTransition/WBP_RunBlackout.WBP_RunBlackout_C"));
            if (UUserWidget* Cover = CoverClass ? CreateWidget<UUserWidget>(World, CoverClass) : nullptr)
            {
                Cover->SetVisibility(ESlateVisibility::HitTestInvisible);
                Cover->AddToViewport(1999);
                SpawnCover = Cover;
            }
        }
    }
    if (!bSpawnGuidePending || ActivePage.IsValid() || World->IsPaused()) return;
    APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController(World);
    // RunEntrance releases its movement lock and restores game input when the arrival cover ends.
    // Give the guide focus after that handoff so it owns the keyboard until dismissed.
    if (PC && PC->GetPawn() && PC->GetPawn()->HasActorBegunPlay() && !PC->IsMoveInputIgnored())
        Open(PC, nullptr);
}

void UIronControlsSubsystem::Open(APlayerController* PC, UIronPauseMenu* Pause)
{
    if (ActivePage.IsValid() || !PC || !PC->IsLocalController()) return;
    UIronControlsPage* Page = CreateWidget<UIronControlsPage>(PC, UIronControlsPage::StaticClass());
    if (!Page || (!Pause && !PC->SetPause(true))) return;
    bPreviousCursor = PC->bShowMouseCursor;
    if (!Pause) bSpawnGuidePending = false;
    ReturnMenu = Pause;
    ActivePage = Page;
    Page->DeviceChanged(bLastGamepad);
    Page->AddToViewport(2000);
    PC->SetShowMouseCursor(true);
    UWidgetBlueprintLibrary::SetInputMode_UIOnlyEx(PC, Page, EMouseLockMode::DoNotLock, true);
    Page->SetUserFocus(PC);
    if (!Pause) RemoveSpawnCover();
}

void UIronControlsSubsystem::Close(UIronControlsPage* Page)
{
    if (!Page || Page != ActivePage.Get()) return;
    APlayerController* PC = Page->GetOwningPlayer();
    Page->RemoveFromParent();
    ActivePage.Reset();
    if (!PC) return;
    PC->SetShowMouseCursor(bPreviousCursor);
    if (UIronPauseMenu* Pause = ReturnMenu.Get())
    {
        ReturnMenu.Reset();
        Pause->RestoreFocus();
    }
    else
    {
        PC->SetPause(false);
        UWidgetBlueprintLibrary::SetInputMode_GameOnly(PC, true);
    }
}
