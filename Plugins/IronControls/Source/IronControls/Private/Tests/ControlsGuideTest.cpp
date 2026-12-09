#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "IronControls.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/Widget.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Layout/WidgetPath.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/FileManager.h"
#include "UnrealClient.h"
#include "UObject/UnrealType.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"

namespace
{
void SendKey(FKey Key, bool bDown)
{
    FKeyEvent Event(Key,FModifierKeysState(),0,false,0,0);
    if (bDown) FSlateApplication::Get().ProcessKeyDownEvent(Event);
    else FSlateApplication::Get().ProcessKeyUpEvent(Event);
}

void ClickAt(UWidget* Widget, FVector2D Fraction)
{
    auto& Slate = FSlateApplication::Get();
    auto Window = Slate.FindWidgetWindow(Widget->TakeWidget());
    if (!Window) return;
    const FGeometry& Geo = Widget->GetCachedGeometry();
    FVector2D Pos = Geo.LocalToAbsolute(Geo.GetLocalSize() * Fraction);
    auto Path = Slate.LocateWindowUnderMouse(Pos, {Window.ToSharedRef()}, true);
    if (!Path.IsValid()) return;
    UE_LOG(LogTemp,Display,TEXT("Controls pointer path: %s"),*Path.ToString());
    TSet<FKey> Buttons;
    Slate.RoutePointerMoveEvent(Path,FPointerEvent(0,Pos,Pos-FVector2D(4,2),Buttons,EKeys::Invalid,0,FModifierKeysState()),false);
    Buttons.Add(EKeys::LeftMouseButton);
    Slate.RoutePointerDownEvent(Path,FPointerEvent(0,Pos,Pos,Buttons,EKeys::LeftMouseButton,0,FModifierKeysState()));
    Buttons.Empty();
    Slate.RoutePointerUpEvent(Path,FPointerEvent(0,Pos,Pos,Buttons,EKeys::LeftMouseButton,0,FModifierKeysState()));
}

template<class T> T* FindPage(UWorld* W)
{
    TArray<UUserWidget*> Widgets;
    UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W,Widgets,T::StaticClass(),true);
    return Widgets.Num() ? Cast<T>(Widgets[0]) : nullptr;
}

// Run in a separate -game instance with an isolated test profile.
class FControlsJourney : public IAutomationLatentCommand
{
public:
    FControlsJourney(FAutomationTestBase& InTest,bool InPad):Test(InTest),Pad(InPad) {}
    bool Update() override
    {
        const double Now = FPlatformTime::Seconds();
        if (Now < Due) return false;
        auto* W = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto* PC = W ? W->GetFirstPlayerController() : nullptr;
        if (!PC || !W->HasBegunPlay()) return Wait(Now);
        auto* Guide = FindPage<UIronControlsPage>(W);
        auto* Pause = FindPage<UIronPauseMenu>(W);
        const FKey Accept = Pad ? EKeys::Gamepad_FaceButton_Bottom : EKeys::Enter;
        const FKey Back = Pad ? EKeys::Gamepad_FaceButton_Right : EKeys::Escape;
        const FKey Menu = Pad ? EKeys::Gamepad_Special_Right : EKeys::P;
        const FString Map=UGameplayStatics::GetCurrentLevelName(W,true);
        auto Step = [&](FString What)
        {
            Test.AddInfo(What);
            UE_LOG(LogTemp,Display,TEXT("Controls journey %d: %s"),Stage,*What);
            ++Stage; Due=Now+0.18; Deadline=Now+30.0; return false;
        };
        switch (Stage)
        {
        case 0:
        {
            if (Map!=TEXT("L_MenuLevel")) {Test.AddError(TEXT("Start this test in L_MenuLevel")); return true;}
            Test.TestNull(TEXT("Title screen has no guide"),Guide);
            FString TestProfile;
            if (!FParse::Value(FCommandLine::Get(), TEXT("UserDir="), TestProfile) || TestProfile.IsEmpty())
            {Test.AddError(TEXT("Use an isolated -UserDir for the controls test."));return true;}
            if (!Pad)
            {
                TArray<UUserWidget*> Widgets;
                UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W,Widgets,UUserWidget::StaticClass(),true);
                for (UUserWidget* Widget : Widgets)
                {
                    UWidget* Button = Widget->GetWidgetFromName(bStartSelected ? TEXT("BeginRun") : TEXT("StartGame"));
                    if (!Button || Button->GetCachedGeometry().GetLocalSize().IsNearlyZero()) continue;
                    ClickAt(Button,FVector2D(.5,.5));
                    if (bStartSelected) return Step(TEXT("Clicked Begin Run on the training menu"));
                    bStartSelected = true;
                    Due=Now+0.4;
                    return false;
                }
                return Wait(Now);
            }
            FSlateApplication::Get().SetAllUserFocusToGameViewport();
            const FKey Input=Pad?EKeys::Gamepad_LeftThumbstick:EKeys::LeftControl;
            SendKey(Input,true);SendKey(Input,false);
            Test.TestEqual(TEXT("Last input before travel"),W->GetGameInstance()->GetSubsystem<UIronControlsSubsystem>()->IsGamepad(),Pad);
            UGameplayStatics::OpenLevel(W,TEXT("/Game/Levels/L_Map1_2"),true,TEXT("RunEntrance"));
            return Step(TEXT("Entered Chapter I from the title map"));
        }
        case 1:
            if (!PC->GetPawn() || Map!=TEXT("L_Map1_2")) return Wait(Now);
            if (!Guide)
            {
                const auto* CoverProperty = FindFProperty<FObjectPropertyBase>(PC->GetClass(),TEXT("RunArrivalCover"));
                auto* ArrivalCover = CoverProperty ? Cast<UUserWidget>(CoverProperty->GetObjectPropertyValue_InContainer(PC)) : nullptr;
                if (ArrivalCover && ArrivalCover->GetRenderOpacity() < 0.01f)
                {
                    if (!CheckRoomVisible(false)) return true;
                    ++CoveredFrames;
                }
                return Wait(Now);
            }
            Test.TestTrue(TEXT("Sampled blackout during the arrival camera shake"),CoveredFrames > 0);
            Test.AddInfo(FString::Printf(TEXT("Verified %d covered arrival frames"),CoveredFrames));
            Test.TestEqual(TEXT("First guide uses last input device"),Guide->bControllerPage,Pad);
            Test.TestTrue(TEXT("Spawn guide pauses gameplay"),W->IsPaused());
            IFileManager::Get().MakeDirectory(*(FPaths::ProjectSavedDir()/TEXT("ControlGuideWork")),true);
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("ControlGuideWork")/(Pad?TEXT("Controller-InGame.png"):TEXT("Keyboard-InGame.png")),true,false);
            Step(TEXT("First spawn guide visible"));
            Due=Now+1.0;
            return false;
        case 2:
            if (!Guide) return Failure(TEXT("Lost first-run guide"));
            if (!HeldStage) Test.TestTrue(TEXT("Guide owns focus after arrival sequence"),Guide->HasUserFocus(PC));
            if (!(Pad ? CheckHeldPad(Guide,Now) : CheckHeldKeys(Guide,Now))) return false;
            if (Pad) {SendKey(EKeys::Gamepad_LeftShoulder,true);SendKey(EKeys::Gamepad_LeftShoulder,false);}
            else ClickAt(Guide,FVector2D(1665./1920.,129./1080.));
            return Step(TEXT("Selected the other device tab"));
        case 3:
            if (!Guide) return Failure(TEXT("Lost guide during page selection"));
            Test.TestEqual(TEXT("Manual page selection"),Guide->bControllerPage,!Pad);
            SendKey(Pad?EKeys::Gamepad_LeftThumbstick:EKeys::LeftShift,true);
            SendKey(Pad?EKeys::Gamepad_LeftThumbstick:EKeys::LeftShift,false);
            Test.TestEqual(TEXT("Input does not undo manual selection"),Guide->bControllerPage,!Pad);
            if (Pad) {SendKey(EKeys::Gamepad_RightShoulder,true);SendKey(EKeys::Gamepad_RightShoulder,false);}
            else {SendKey(EKeys::Left,true);SendKey(EKeys::Left,false);}
            Test.TestEqual(TEXT("Return to original tab"),Guide->bControllerPage,Pad);
            SendKey(Back,true);SendKey(Back,false);
            return Step(TEXT("Dismissed first guide"));
        case 4:
            if (Guide || W->IsPaused()) return Wait(Now);
            if (!Test.TestTrue(TEXT("Returns to game input"), !PC->IsMoveInputIgnored())) return true;
            if (!CheckRoomVisible(true)) return true;
            SendKey(Menu,true);
            return Step(TEXT("Pressed the gameplay pause key"));
        case 5:
            SendKey(Menu,false);
            if (!Pause) return Wait(Now);
            if (Pad) {SendKey(EKeys::Gamepad_DPad_Down,true);SendKey(EKeys::Gamepad_DPad_Down,false);}
            else if (UWidget* Button=Pause->GetWidgetFromName(TEXT("ControlsButton"))) ClickAt(Button,FVector2D(.5,.5));
            return Step(TEXT("Navigated to Controls on the pause menu"));
        case 6:
            HeldStage=0;
            if (Pad)
            {
                if (!Pause) return Failure(TEXT("Pause disappeared before selecting Controls"));
                Test.TestTrue(TEXT("D-pad selects Controls"),Pause->GetWidgetFromName(TEXT("ControlsButton"))->HasUserFocus(PC));
                auto Focus = FSlateApplication::Get().GetUserFocusedWidget(0);
                UE_LOG(LogTemp, Display,TEXT("Controls pause focus: %s"),Focus?*Focus->ToString():TEXT("None"));
                SendKey(Accept,true);SendKey(Accept,false);
            }
            return Step(TEXT("Opened Controls from pause"));
        case 7:
            if (!Guide || !Pause) return Wait(Now);
            Test.TestEqual(TEXT("Reopened guide defaults to current device"),Guide->bControllerPage,Pad);
            if (!(Pad ? CheckHeldPad(Guide,Now) : CheckHeldKeys(Guide,Now))) return false;
            if (Pad) {SendKey(Back,true);SendKey(Back,false);}
            else ClickAt(Guide,FVector2D(149./1920.,1025./1080.));
            return Step(TEXT("Closed the guide to return to pause"));
        case 8:
            if (Guide || !Pause) return Wait(Now);
            Test.TestTrue(TEXT("Pause is still active"),W->IsPaused());
            Test.TestTrue(TEXT("Controls button regains focus"),Pause->GetWidgetFromName(TEXT("ControlsButton"))->HasUserFocus(PC));
            SendKey(Menu,true);SendKey(Menu,false);
            return Step(TEXT("Resumed gameplay"));
        case 9:
            if (Pause || Guide || W->IsPaused()) return Wait(Now);
            BeforeTravel=W;
            UGameplayStatics::OpenLevel(W,TEXT("/Game/Levels/L_Map1_2"));
            return Step(TEXT("Re-entered the chapter"));
        case 10:
            if (BeforeTravel.Get()==W || !PC->GetPawn() || !Guide) return Wait(Now);
            Test.TestTrue(TEXT("Second chapter-one spawn also pauses for controls"),W->IsPaused());
            SendKey(Back,true);SendKey(Back,false);
            return Step(TEXT("Dismissed the guide on a second visit"));
        case 11:
            if (Guide || W->IsPaused()) return Wait(Now);
            UGameplayStatics::OpenLevel(W,TEXT("/Game/Levels/Chapter2/L_Chapter2_Gameplay"));
            return Step(TEXT("Entered Chapter II"));
        default:
            if (Map!=TEXT("L_Chapter2_Gameplay") || !PC->GetPawn() || !PC->GetPawn()->HasActorBegunPlay()) return Wait(Now);
            Test.TestNull(TEXT("Chapter II has no automatic controls guide"),Guide);
            Test.TestFalse(TEXT("Chapter II starts unpaused"),W->IsPaused());
            return true;
        }
    }
private:
    bool CheckRoomVisible(bool bExpectedVisible)
    {
        TArray<FColor> Pixels;
        FIntVector Size = FIntVector::ZeroValue;
        auto Viewport = GEngine->GameViewport->GetGameViewportWidget();
        if (!Viewport || !FSlateApplication::Get().TakeScreenshot(Viewport.ToSharedRef(),Pixels,Size)
            || Size.X < 16 || Size.Y < 16 || Pixels.Num() != Size.X * Size.Y)
        {
            Test.AddError(TEXT("Could not sample the rendered chapter entrance"));
            return false;
        }
        int32 Bright = 0, Count = 0;
        for (int32 Y = Size.Y / 5; Y < 4 * Size.Y / 5; Y += 8)
        {
            for (int32 X = Size.X / 5; X < 4 * Size.X / 5; X += 8)
            {
                const FColor Color = Pixels[Y * Size.X + X];
                if (FMath::Max3(Color.R,Color.G,Color.B) > 12) ++Bright;
                ++Count;
            }
        }
        return Test.TestEqual(TEXT("Room visible through chapter entrance UI"),Bright > Count / 100,bExpectedVisible);
    }
    bool CheckHeldPad(UIronControlsPage* Guide, double Now)
    {
        auto& Slate = FSlateApplication::Get();
        auto Axis = [&](FKey Key, float Value)
        {
            Slate.ProcessAnalogInputEvent(FAnalogInputEvent(Key,FModifierKeysState(),0,false,0,0,Value));
        };
        const FKey& LB = EKeys::Gamepad_LeftShoulder;
        const FKey& RB = EKeys::Gamepad_RightShoulder;
        const FKey& LT = EKeys::Gamepad_LeftTrigger;
        const FKey& RT = EKeys::Gamepad_RightTrigger;
        const FKey& A = EKeys::Gamepad_FaceButton_Bottom;
        const FKey& B = EKeys::Gamepad_FaceButton_Right;
        const FKey& Y = EKeys::Gamepad_FaceButton_Top;
        const FKey& R3 = EKeys::Gamepad_RightThumbstick;
        const FKey& Up = EKeys::Gamepad_DPad_Up;
        const FKey& StickUp = EKeys::Gamepad_LeftStick_Up;
        const FKey& StickLeft = EKeys::Gamepad_LeftStick_Left;
        const TMap<FKey,FIntPoint> Probes = {
            {LB,{366,301}}, {RB,{540,299}}, {LT,{360,287}}, {RT,{556,286}},
            {A,{576,393}}, {B,{603,362}}, {Y,{577,335}}, {R3,{507,415}},
            {Up,{404,407}}, {StickUp,{355,333}}, {StickLeft,{329,359}}
        };
        auto Rendered = [&](const TArray<FKey>& Lit)
        {
            TArray<FColor> Pixels;
            FIntVector Size = FIntVector::ZeroValue;
            if (!Test.TestTrue(TEXT("Render controller diagram"),Slate.TakeScreenshot(Guide->TakeWidget(),Pixels,Size))) return;
            for (const auto& Probe : Probes)
            {
                const int32 Index = (Probe.Value.Y*Size.Y/1080)*Size.X+Probe.Value.X*Size.X/1920;
                if (!Pixels.IsValidIndex(Index)) { Test.AddError(TEXT("Invalid controller screenshot size")); return; }
                const FColor Color = Pixels[Index];
                if (HeldStage == 0) { PadIdle.Add(Probe.Key,Color); continue; }
                const FColor* Idle = PadIdle.Find(Probe.Key);
                if (!Idle) { Test.AddError(TEXT("Missing controller idle sample")); return; }
                const int32 Delta = FMath::Abs(int(Color.R)-Idle->R)+FMath::Abs(int(Color.G)-Idle->G)+FMath::Abs(int(Color.B)-Idle->B);
                Test.TestEqual(FString::Printf(TEXT("Controller stage %d %s highlight"),HeldStage,*Probe.Key.ToString()),Delta > 30,Lit.Contains(Probe.Key));
            }
        };
        Due=Now+.25;
        switch (HeldStage)
        {
        case 0:
            Rendered({});
            SendKey(LB,true); SendKey(Y,true); SendKey(R3,true); SendKey(LT,true);
            Axis(EKeys::Gamepad_LeftTriggerAxis,.9f);
            Axis(EKeys::Gamepad_LeftX,-.7f); Axis(EKeys::Gamepad_LeftY,.8f);
            Due=Now+1.0;
            break;
        case 1:
            Rendered({LB,Y,R3,LT,StickLeft,StickUp});
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("ControlGuideWork/Held-Controller-Combo.png"),true,false);
            break;
        case 2:
            SendKey(LB,false); SendKey(LT,false);
            Axis(EKeys::Gamepad_LeftX,0.f); Axis(EKeys::Gamepad_LeftY,0.f);
            break;
        case 3:
            Rendered({Y,R3,LT});
            SendKey(Y,false); SendKey(R3,false); Axis(EKeys::Gamepad_LeftTriggerAxis,0.f);
            break;
        case 4:
            Rendered({});
            SendKey(B,true); Axis(EKeys::Gamepad_RightTriggerAxis,.8f);
            SendKey(A,true); SendKey(Up,true); SendKey(RB,true);
            break;
        case 5:
            Rendered({B,RT,A,Up,RB});
            SendKey(B,false); SendKey(RB,false); SendKey(Up,false); SendKey(A,false);
            Axis(EKeys::Gamepad_RightTriggerAxis,0.f);
            break;
        default:
            Rendered({});
            Test.TestTrue(TEXT("Button chords keep controller diagram open"),Guide->bControllerPage);
            return true;
        }
        ++HeldStage;
        return false;
    }
    bool CheckHeldKeys(UIronControlsPage* Guide, double Now)
    {
        auto& Slate = FSlateApplication::Get();
        auto Mouse = [&](FKey Key, bool Down)
        {
            auto Window = Slate.FindWidgetWindow(Guide->TakeWidget());
            const FGeometry& Geometry = Guide->GetCachedGeometry();
            const FVector2D Pos = Geometry.LocalToAbsolute(Geometry.GetLocalSize()*FVector2D(.32,.42));
            TSet<FKey> Buttons;
            if (Down) Buttons.Add(Key);
            FPointerEvent Event(0,Pos,Pos,Buttons,Key,0,FModifierKeysState());
            if (Down) Slate.ProcessMouseButtonDownEvent(Window->GetNativeWindow(),Event);
            else Slate.ProcessMouseButtonUpEvent(Event);
        };
        auto Rendered = [&](bool W, bool Shift, bool Tab, bool Middle)
        {
            TArray<FColor> Pixels;
            FIntVector Size;
            if (!Test.TestTrue(TEXT("Rendered guide can be sampled"),Slate.TakeScreenshot(Guide->TakeWidget(),Pixels,Size))) return;
            // Tap the lettering-free interior of each key in the 16:9 test viewport.
            auto Check = [&](FString Name, int X, int Y, uint8 RedThreshold, bool Expected)
            {
                int32 Index = (Y*Size.Y/1080)*Size.X+X*Size.X/1920;
                if (!Pixels.IsValidIndex(Index)) { Test.AddError(TEXT("Invalid guide screenshot size")); return; }
                const auto Color = Pixels[Index];
                UE_LOG(LogTemp,Display,TEXT("Guide feedback %d %s: %s"),HeldStage,*Name,*Color.ToString());
                Test.TestEqual(FString::Printf(TEXT("Step %d %s visible highlight"),HeldStage,*Name),Color.R > RedThreshold,Expected);
            };
            Check(TEXT("W"),268,385,145,W);
            Check(TEXT("Left Shift"),154,463,145,Shift);
            Check(TEXT("Tab"),156,385,145,Tab);
            Check(TEXT("Middle mouse"),663,347,233,Middle);
        };
        auto Shot = [](const TCHAR* Name)
        {
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("ControlGuideWork")/Name,true,false);
        };
        Due=Now+0.3;
        switch (HeldStage++)
        {
        case 0:
            Rendered(false,false,false,false);
            ClickAt(Guide,FVector2D(.36,.43));
            SendKey(EKeys::W,true);
            SendKey(EKeys::LeftShift,true);
            Due=Now+1.0;
            break;
        case 1:
            Rendered(true,true,false,false);
            Shot(TEXT("Held-W-Shift.png"));
            break;
        case 2:
            SendKey(EKeys::LeftShift,false);
            break;
        case 3:
            Rendered(true,false,false,false);
            Shot(TEXT("Held-W-Only.png"));
            break;
        case 4:
            SendKey(EKeys::W,false);
            Mouse(EKeys::MiddleMouseButton,true);
            Due=Now+1.3;
            break;
        case 5:
            Rendered(false,false,false,true);
            Shot(TEXT("Held-Middle.png"));
            break;
        case 6:
            Mouse(EKeys::MiddleMouseButton,false);
            SendKey(EKeys::Tab,true);
            break;
        case 7:
            Test.TestFalse(TEXT("Tab stays on keyboard guide"),Guide->bControllerPage);
            Rendered(false,false,true,false);
            Shot(TEXT("Held-Tab.png"));
            break;
        case 8:
            SendKey(EKeys::Tab,false);
            break;
        default:
            Rendered(false,false,false,false);
            return true;
        }
        return false;
    }
    bool Wait(double Now){return Now>Deadline?Failure(TEXT("Timed out waiting for game UI")):false;}
    bool Failure(const TCHAR* Why){Test.AddError(FString::Printf(TEXT("%s at step %d"),Why,Stage));return true;}
    FAutomationTestBase& Test;
    bool Pad;
    bool bStartSelected=false;
    int32 Stage=0;
    int32 HeldStage=0;
    TMap<FKey,FColor> PadIdle;
    int32 CoveredFrames=0;
    double Due=0, Deadline=FPlatformTime::Seconds()+45;
    TWeakObjectPtr<UWorld> BeforeTravel;
};
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FIronControlsJourney,"IronTithe.UI.Controls",EAutomationTestFlags::ClientContext|EAutomationTestFlags::ProductFilter)
void FIronControlsJourney::GetTests(TArray<FString>& Names,TArray<FString>& Args) const
{
    Names.Add(TEXT("KeyboardMouse"));Args.Add(TEXT("KeyboardMouse"));
    Names.Add(TEXT("Controller"));Args.Add(TEXT("Controller"));
}
bool FIronControlsJourney::RunTest(const FString& Param)
{
    ADD_LATENT_AUTOMATION_COMMAND(FControlsJourney(*this,Param==TEXT("Controller")));
    return true;
}
#endif
