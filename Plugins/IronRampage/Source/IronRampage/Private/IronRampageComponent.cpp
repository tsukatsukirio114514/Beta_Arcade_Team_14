#include "IronRampageComponent.h"
#include "RampageCamera.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "AIController.h"
#include "BrainComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Modules/ModuleManager.h"
#include "Sound/SoundBase.h"
#include "UObject/UnrealType.h"
#include "UObject/StructOnScope.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, IronRampage)
DEFINE_LOG_CATEGORY_STATIC(LogRampage, Log, All);

namespace Rampage
{
    constexpr float Speed = 2000.f;
    constexpr float Roar = 3.5f;
    constexpr float Absence = 2.72f;
    constexpr float CueTime = .5f;
    constexpr float Wall = 2208.f;
    const FName Guard(TEXT("Iron.RoarGuard"));
    const FName Script(TEXT("Iron.Scripted"));
    const FQuat Room = FRotator(0,45,0).Quaternion();

    // Only the existing boss BP owns combat state. In particular its normal hit,
    // stagger, roll immunity and stun routines are shared by both charge types.
    template<class T> T* Field(UObject* Obj, FName Name)
    {
        return Obj ? FindFProperty<T>(Obj->GetClass(), Name) : nullptr;
    }
    bool Flag(UObject* Obj, FName Name)
    {
        auto* Prop=Field<FBoolProperty>(Obj,Name);
        return Prop && Prop->GetPropertyValue_InContainer(Obj);
    }
    void SetFlag(UObject* Obj,FName Name,bool Value)
    {
        if (auto* Prop=Field<FBoolProperty>(Obj,Name)) Prop->SetPropertyValue_InContainer(Obj,Value);
    }
    UObject* Ref(UObject* Obj,FName Name)
    {
        auto* Prop=Field<FObjectPropertyBase>(Obj,Name);
        return Prop ? Prop->GetObjectPropertyValue_InContainer(Obj) : nullptr;
    }
    double Read(UObject* Obj,FName Name)
    {
        if (auto* P=Field<FDoubleProperty>(Obj,Name)) return P->GetPropertyValue_InContainer(Obj);
        if (auto* P=Field<FFloatProperty>(Obj,Name)) return P->GetPropertyValue_InContainer(Obj);
        if (auto* P=Field<FIntProperty>(Obj,Name)) return P->GetPropertyValue_InContainer(Obj);
        return 0;
    }
    void Write(UObject* Obj,FName Name,double Value)
    {
        if (auto* P=Field<FDoubleProperty>(Obj,Name)) P->SetPropertyValue_InContainer(Obj,Value);
        if (auto* P=Field<FFloatProperty>(Obj,Name)) P->SetPropertyValue_InContainer(Obj,Value);
    }
    bool Dead(ACharacter* Who)
    {
        if (!IsValid(Who)) return true;
        return Flag(Ref(Who,TEXT("BP_HealthComponent")),TEXT("IsDead"));
    }
    void Invoke(AActor* Actor,FName Name)
    {
        UFunction* F=Actor->FindFunction(Name);
        if (ensure(F && !F->ParmsSize)) Actor->ProcessEvent(F,nullptr);
    }
    void Stun(AActor* Actor)
    {
        UFunction* F=Actor->FindFunction(TEXT("EndRush"));
        if (!F) return;
        auto* P=FindFProperty<FBoolProperty>(F,TEXT("Crashed"));
        if (!ensure(P && P->HasAnyPropertyFlags(CPF_Parm))) return;
        FStructOnScope Params(F);
        P->SetPropertyValue_InContainer(Params.GetStructMemory(),true);
        Actor->ProcessEvent(F,Params.GetStructMemory());
    }
    FVector Rim(FVector From,FVector Dir,double Half=Wall)
    {
        const FVector P=Room.UnrotateVector(From), V=Room.UnrotateVector(Dir);
        const auto Edge=[Half](double X,double D) {return FMath::Abs(D)<1.e-6 ? 1.e7 : ((D>0 ? Half : -Half)-X)/D;};
        return From+Dir*FMath::Max(0.,FMath::Min(Edge(P.X,V.X),Edge(P.Y,V.Y)));
    }
    // A grazing entry may need to travel much farther than a capsule diameter
    // before it clears both sides of a corner. Trace from the safe inner box.
    bool IntoArena(FVector Edge,FVector Dir,float Radius,FVector& Inside)
    {
        const double Half=Wall-Radius-110.;
        const FVector A=Room.UnrotateVector(Edge), D=Room.UnrotateVector(Dir);
        double Enter=0.;
        for (int I=0;I<2;++I)
        {
            if (FMath::Abs(A[I])<=Half) continue;
            const double Sign=FMath::Sign(A[I]);
            if (D[I]*Sign>-.04) return false;
            Enter=FMath::Max(Enter,(Sign*Half-A[I])/D[I]);
        }
        Inside=Edge+Dir*Enter;
        return Enter<780. && FMath::Max(FMath::Abs(A.X+D.X*Enter),FMath::Abs(A.Y+D.Y*Enter))<=Half+1.;
    }
    FVector Feet(ACharacter* B)
    {
        return B->GetActorLocation()-FVector(0,0,B->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
    }
    void Sound(ACharacter* B,USoundBase* Clip,FVector At,float Volume=1.f,float Pitch=1.f)
    {
        if (Clip) UGameplayStatics::PlaySoundAtLocation(B,Clip,At,Volume,Pitch);
    }
    template<class T> T* Asset(const TCHAR* Path)
    {
        return LoadObject<T>(nullptr,*(FString(TEXT("/Game/Assets/Characters/Enemies/InsectBeasts/")) + Path));
    }
}
using namespace Rampage;

UIronRampageComponent::UIronRampageComponent()
{
    PrimaryComponentTick.bCanEverTick=true;
    PrimaryComponentTick.TickGroup=TG_PrePhysics;
}

void UIronRampageComponent::BeginEncounter(ACharacter* Boss, UMaterialInterface* Glow)
{
    if (!IsValid(Boss) || Boss->FindComponentByClass<UIronRampageComponent>()) return;
    auto* C=NewObject<UIronRampageComponent>(Boss,NAME_None,RF_Transient);
    C->Beast=Boss;
    C->FloorGlow=Glow;
    C->RegisterComponent();
    C->EnsureView();
}

void UIronRampageComponent::EnsureView()
{
    if (!Player.IsValid()) Player=UGameplayStatics::GetPlayerCharacter(this,0);
    if (!Camera.IsValid())
    {
        if (auto* PCM=UGameplayStatics::GetPlayerCameraManager(this,0))
        {
            auto* Mod=PCM->FindCameraModifierByClass(URampageCamera::StaticClass());
            Camera=Cast<URampageCamera>(Mod ? Mod : PCM->AddNewCameraModifier(URampageCamera::StaticClass()));
        }
    }
}

bool UIronRampageComponent::PlayGroundImpact(ACharacter* Boss, bool WallCrash)
{
    auto* C=IsValid(Boss) ? Boss->FindComponentByClass<UIronRampageComponent>() : nullptr;
    if (!C || !C->Camera.IsValid() || !C->Player.IsValid()) return false;
    // Fall off across the arena, independently of the height of the overhead camera.
    const float Range=FVector::Dist2D(Boss->GetActorLocation(),C->Player->GetActorLocation());
    const float Near=1.f-FMath::Clamp((Range-340.f)/1450.f,0.f,1.f);
    const float Force=WallCrash ? .65f+.57f*Near : .42f+.51f*Near;
    C->Camera->Punch(Force);
    UE_LOG(LogRampage,Verbose,TEXT("Ground impact wall=%d range=%.0f strength=%.2f"),WallCrash,Range,Force);
    return true;
}

void UIronRampageComponent::TrackCharge()
{
    const int32 Phase=int32(Read(Beast.Get(),TEXT("RamPhase")));
    if (Camera.IsValid())
    {
        if (Phase==2 && LastRamPhase!=2) Camera->Punch(.45f);
        Camera->Rumble=Phase==2 ? .42f : (Phase==1 ? .13f : 0.f);
    }
    LastRamPhase=Phase;
}

float UIronRampageComponent::TuneShellFlash(UMeshComponent* Mesh, bool Finisher, float Duration)
{
    auto* Owner=IsValid(Mesh) ? Mesh->GetOwner() : nullptr;
    auto* C=IsValid(Owner) ? Owner->FindComponentByClass<UIronRampageComponent>() : nullptr;
    if (!C || !Mesh->GetOverlayMaterial()) return Duration;
    // ShowHitFlash has already remembered the old overlay and selected the
    // correct strike material. Only adjust its opacity on this particular boss.
    auto& Flash=C->ShellFlash[Finisher ? 1 : 0];
    if (!Flash)
    {
        Flash=UMaterialInstanceDynamic::Create(Mesh->GetOverlayMaterial(),C);
        if (!Flash) return Duration;
        Flash->SetScalarParameterValue(TEXT("FlashAmount"),Finisher ? .155f : .09f);
    }
    Mesh->SetOverlayMaterial(Flash.Get());
    return Finisher ? .115f : .085f;
}

void UIronRampageComponent::NotifyBattleHit(AActor* Receiver, AActor* Source, AActor* Causer, double Amount)
{
    if (!(Amount>0.) || !IsValid(Receiver) || !IsValid(Source) || Source!=Causer || Source==Receiver) return;
    auto* C=Receiver->FindComponentByClass<UIronRampageComponent>();
    const bool OnHero=!C;
    if (!C) C=Source->FindComponentByClass<UIronRampageComponent>();
    if (!C || !C->Player.IsValid() || (OnHero ? Receiver : Source)!=C->Player.Get() ||
        C->Act==EAct::Finished) return;
    FVector Dir=(Receiver->GetActorLocation()-Source->GetActorLocation()).GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir=Source->GetActorForwardVector().GetSafeNormal2D();
    if (C->Camera.IsValid()) C->Camera->Contact(Dir,OnHero);
    // Outgoing sword hits keep their camera recoil, without an extra spark burst.
    if (OnHero) C->ShowPlayerImpact(C->Player.Get(),Dir);
    UE_LOG(LogRampage,Verbose,TEXT("Hit onHero=%d damage=%.2f t=%.3f"),OnHero,Amount,C->GetWorld()->GetTimeSeconds());
}

void UIronRampageComponent::ShowPlayerImpact(ACharacter* Target,const FVector& Direction)
{
    if (!FloorGlow || GetWorld()->GetNetMode()==NM_DedicatedServer) return;
    FClash& Hit=IncomingHit;
    if (!Hit.Sparks.IsValid())
    {
        // Reuse one small batch, with no collision, shadows or navigation.
        UStaticMesh* Shape=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
        if (!Shape) return;
        auto* Batch=NewObject<UInstancedStaticMeshComponent>(GetOwner(),NAME_None,RF_Transient);
        Batch->SetMobility(EComponentMobility::Movable);
        Batch->SetCanEverAffectNavigation(false);
        Batch->SetGenerateOverlapEvents(false);
        Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Batch->SetCastShadow(false);
        Batch->SetStaticMesh(Shape);
        Batch->SetMaterial(0,FloorGlow);
        if (auto* Mat=Batch->CreateDynamicMaterialInstance(0))
            Mat->SetVectorParameterValue(TEXT("Color"),FLinearColor(13,.68f,.13f));
        Batch->RegisterComponent();
        Hit.Sparks=Batch;
    }
    const auto* Body=Target->GetCapsuleComponent();
    const float Reach=Body->GetScaledCapsuleRadius();
    Hit.Point=Feet(Target)+FVector::UpVector*115.-Direction*Reach;
    Hit.Normal=-Direction;
    Hit.Seconds=.18f;
    Hit.Sparks->SetVisibility(true);
    AnimateContact(Hit,0.f);
}

void UIronRampageComponent::AnimateContact(FClash& Hit,float Delta)
{
    if (Hit.Seconds<=0.f || !Hit.Sparks.IsValid()) return;
    auto* Batch=Hit.Sparks.Get();
    Hit.Seconds-=Delta;
    if (Hit.Seconds<=0.f) { Batch->SetVisibility(false); return; }
    const float Life=Hit.Seconds/.18f;
    const float Age01=1.f-Life;
    const FVector Across=FVector::CrossProduct(FVector::UpVector,Hit.Normal);
    constexpr int32 Count=10;
    for (int32 I=0; I<Count; ++I)
    {
        const float Theta=I*2.4f;
        const FVector Ray=(Across*FMath::Sin(Theta)+FVector::UpVector*FMath::Cos(Theta)+Hit.Normal*(.35+.14*(I%4))).GetSafeNormal();
        const float Travel=(60.f+(I*17)%66)*(1.f-Life*Life);
        FVector Pos=Hit.Point+Ray*(18.f+Travel);
        Pos.Z+=Age01*(21.f-43.f*Age01);
        FTransform Xform(Ray.Rotation(),Pos,FVector(.48+.11*(I%3),.047,.047)*Life);
        if (Batch->GetInstanceCount()<=I) Batch->AddInstance(Xform,true);
        else Batch->UpdateInstanceTransform(I,Xform,true,I==Count-1,true);
    }
}

void UIronRampageComponent::StartRampage(ACharacter* Boss,UAnimSequence* Jump,UMaterialInterface* FractureGlow)
{
    if (!IsValid(Boss) || !Jump) return;
    ACharacter* Hero=UGameplayStatics::GetPlayerCharacter(Boss,0);
    if (!IsValid(Hero)) return;
    const FString Map=UGameplayStatics::GetCurrentLevelName(Boss,true);
    if (Map!=TEXT("L_BossRoomTest") && Map!=TEXT("L_ChapterBoss")) return;
    BeginEncounter(Boss,FractureGlow);
    auto* C=Boss->FindComponentByClass<UIronRampageComponent>();
    if (!C || C->Act!=EAct::Waiting) return;
    C->Player=Hero;
    C->RoarTail=Asset<USoundBase>(TEXT("Seismic/Audio/S_Seismic_Gather.S_Seismic_Gather"));
    C->JumpClip=Jump;
    C->SprintClip=Asset<UAnimSequence>(TEXT("Animations/InsectBeast_Run_anim.InsectBeast_Run_anim"));
    C->WarningMaterial=Asset<UMaterialInterface>(TEXT("Charge/M_ChargeLane.M_ChargeLane"));
    C->RushSound=Asset<USoundBase>(TEXT("Charge/Audio/S_Charge_Rush.S_Charge_Rush"));
    C->ImpactSound=Asset<USoundBase>(TEXT("Charge/Audio/S_Charge_Crash.S_Charge_Crash"));
    C->WarningSound=Asset<USoundBase>(TEXT("Charge/Audio/S_Charge_Windup.S_Charge_Windup"));
    C->TremorSound=Asset<USoundBase>(TEXT("Seismic/Audio/S_Seismic_Slam.S_Seismic_Slam"));
    C->StonesSound=Asset<USoundBase>(TEXT("Seismic/Audio/S_Seismic_Rubble.S_Seismic_Rubble"));
    C->Radius=Boss->GetCapsuleComponent()->GetScaledCapsuleRadius();
    if (!C->Walls.Init(Boss)) return;
    C->Act=EAct::Roar;
    C->RoarStarted=Boss->GetWorld()->GetTimeSeconds();
    C->Age=0;
    C->FloorGlow=FractureGlow;
    C->Floor.Init(Boss,FractureGlow);
    C->EnsureView();
    if (C->Camera.IsValid()) C->Camera->Punch(.70f);
    C->bGuard=true;
    Boss->Tags.AddUnique(Guard);
    C->TakeControl();
    UE_LOG(LogRampage,Display,TEXT("Roar start t=%.3f arena=%s radius=%.1f jump=%.3f"),Boss->GetWorld()->GetTimeSeconds(),*Map,C->Radius,Jump->GetPlayLength());
}

void UIronRampageComponent::TakeControl()
{
    ACharacter* B=Beast.Get();
    bScript=true;
    B->Tags.AddUnique(Script);
    if (auto* AI=Cast<AAIController>(B->GetController()))
    {
        AI->StopMovement();
        if (auto* Brain=AI->GetBrainComponent(); Brain && Brain->IsRunning() && !Brain->IsPaused())
        {
            Brain->PauseLogic(TEXT("Boss scripted attack"));
            PausedBrain=Brain;
        }
    }
    B->GetCharacterMovement()->StopMovementImmediately();
    B->GetCharacterMovement()->DisableMovement();
    Write(B,TEXT("RecoveryEnds"),GetWorld()->GetTimeSeconds()+12.);
}

void UIronRampageComponent::GiveControl()
{
    ACharacter* B=Beast.Get();
    if (!bScript || !B) return;
    bScript=false;
    B->Tags.Remove(Script);
    if (!Dead(B))
    {
        UCharacterMovementComponent* Move=B->GetCharacterMovement();
        Move->ClearAccumulatedForces();
        Move->StopMovementImmediately();
        Move->SetMovementMode(MOVE_Walking);
        Move->StopMovementImmediately();
        Move->bJustTeleported=true;
        Write(B,TEXT("RecoveryEnds"),GetWorld()->GetTimeSeconds()+.35);
        if (PausedBrain.IsValid()) PausedBrain->ResumeLogic(TEXT("Boss attack complete"));
    }
    PausedBrain.Reset();
}

void UIronRampageComponent::RestoreLock()
{
    if (bRotateBack && !Dead(Player.Get()) && Flag(Player.Get(),TEXT("LockEngaged?")) &&
        Ref(Player.Get(),TEXT("TargetActor"))==Beast.Get())
        SetFlag(Player.Get(),TEXT("Should Rotate"),true);
    bRotateBack=false;
}

void UIronRampageComponent::LeaveGuard()
{
    if (bGuard && Beast.IsValid()) Beast->Tags.Remove(Guard);
    bGuard=false;
}

void UIronRampageComponent::StopFX()
{
    if (Audio.IsValid()) Audio->FadeOut(.09f,0);
    Audio.Reset();
    if (Montage.IsValid() && Beast.IsValid())
        if (UAnimInstance* Anim=Beast->GetMesh()->GetAnimInstance()) Anim->Montage_Stop(.055f,Montage.Get());
    Montage.Reset();
}

void UIronRampageComponent::HideLane()
{
    if (Lane.IsValid()) Lane->DestroyComponent();
    Lane.Reset();
    Ink.Reset();
}

void UIronRampageComponent::SetLane(FVector From,FVector To)
{
    if (!WarningMaterial) return;
    const double Length=FVector::Dist2D(From,To);
    const FRotator Rot(-90,(To-From).Rotation().Yaw,0);
    FVector Pos=(To+From)*.5;
    Pos.Z=24;
    if (!Lane.IsValid())
    {
        Lane=UGameplayStatics::SpawnDecalAtLocation(this,WarningMaterial,FVector(48,275,620),Pos,Rot,6);
        if (!Lane.IsValid()) return;
        Ink=Lane->CreateDynamicMaterialInstance();
    }
    Lane->SetWorldLocationAndRotation(Pos,Rot);
    Lane->SetWorldScale3D(FVector(1,1,Length/1240.));
    if (Ink.IsValid())
    {
        Ink->SetScalarParameterValue(TEXT("WallLimit"),Length/1240.);
        Ink->SetScalarParameterValue(TEXT("Front"),.85f);
    }
}

void UIronRampageComponent::HitWall(int32 Broken)
{
    if (Broken<=0) return;
    ACharacter* B=Beast.Get();
    if (Camera.IsValid()) Camera->Punch(1.05f);
    Sound(B,ImpactSound,B->GetActorLocation(),.88f,.89f);
    UE_LOG(LogRampage,Display,TEXT("Breach %d sections t=%.3f position=%s"),Broken,GetWorld()->GetTimeSeconds(),*B->GetActorLocation().ToCompactString());
}

// Test from outside in. The first wall must be intact, the inward lane must be
// clear, and the last point must be safely on the playing surface even if the
// opposite wall has already been destroyed.
void UIronRampageComponent::PickEntrance()
{
    const FVector Target=Player->GetActorLocation();
    const float Z=Beast->GetActorLocation().Z;
    const float StartAngle=FMath::FRandRange(0.f,360.f);
    double Best=-1.e8;
    for (int32 I=0;I<88;++I)
    {
        const FVector Dir=FRotator(0,StartAngle+137.508*I,0).Vector();
        FVector Start=Rim(FVector(0,0,Z),Dir);
        if (FVector::Dist2D(Start,Exit)<620) continue;
        const FVector D=(Target-Start).GetSafeNormal2D();
        if (FVector::DotProduct(D,Dir)>-.48) continue;
        FVector Contact,Hit;
        bool Outer=false;
        if (!Walls.TraceWall(Start-D*560,Start+D*80,Radius,Contact,Outer) || !Outer) continue;
        FVector Inside;
        if (!IntoArena(Start,D,Radius,Inside)) continue;
        const FVector Limit=Rim(Inside,D,Wall-75-Radius);
        if (FVector::Dist2D(Limit,Inside)<480.) continue;
        const bool Solid=Walls.TraceWall(Inside,Limit+D*80,Radius,Hit,Outer);
        if (Solid && FVector::Dist2D(Hit,Inside)<420.) continue;
        const double Front=FVector::DotProduct((Solid ? Hit : Limit)-Target,D);
        const double Score=(Solid ? 1600. : 0.)+FMath::Min(Front,100.)+FMath::Min(FVector::Dist2D(Start,Target)-850.,100.);
        if (Score>Best) { Best=Score; Entry=Start; EntryNormal=D; }
        if (Score>1730) break;
    }
    if (Best< -1.e7)
    {
        Entry=Rim(FVector(0,0,Z),-Exit.GetSafeNormal2D());
        EntryNormal=(-Entry).GetSafeNormal2D();
    }
    Sound(Beast.Get(),WarningSound,Entry,.96f,.71f);
    UE_LOG(LogRampage,Display,TEXT("Offscreen t=%.3f entry=%s"),GetWorld()->GetTimeSeconds(),*Entry.ToCompactString());
}

void UIronRampageComponent::AimReturn()
{
    const FVector Target=Player->GetActorLocation();
    Heading=(Target-Entry).GetSafeNormal2D();
    if ((Target-Entry).Size2D()<400. || FVector::DotProduct(Heading,EntryNormal)<.78) Heading=EntryNormal;
    for (int Try=0; Try<2; ++Try)
    {
        FVector Inside;
        if (!IntoArena(Entry,Heading,Radius,Inside)) { Heading=EntryNormal; continue; }
        const FVector Limit=Rim(Inside,Heading,Wall-90-Radius);
        bool Outer=false;
        FVector Hit;
        const bool Solid=Walls.TraceWall(Inside,Limit+Heading*120,Radius,Hit,Outer);
        Stop=Solid ? Hit-Heading*10 : Limit;
        if (!Try && (!Solid || FVector::Dist2D(Inside,Stop)<420 ||
            FVector::DotProduct(Stop-Target,Heading)<-Radius))
        {
            Heading=EntryNormal;
            continue;
        }
        break;
    }
    Stop.Z=Entry.Z;
    SetLane(Entry,Stop);
}

void UIronRampageComponent::Launch(bool bBack)
{
    ACharacter* B=Beast.Get();
    Act=bBack ? EAct::Return : EAct::Depart;
    Age=0;
    bPassed=false;
    SetFlag(B,TEXT("ReturnRush"),bBack);
    Write(B,TEXT("RamProgress"),0);
    if (bBack)
    {
        Origin=Entry-Heading*80;
        B->SetActorLocationAndRotation(Origin,Heading.Rotation(),false,nullptr,ETeleportType::TeleportPhysics);
        FVector Inside=Entry;
        IntoArena(Entry,Heading,Radius,Inside);
        HitWall(Walls.BreakAlong(Entry-Heading*440,Inside,Radius+65,true));
        B->SetActorHiddenInGame(false);
        RestoreLock();
    }
    else Origin=B->GetActorLocation();
    B->SetActorRotation(Heading.Rotation());
    Span=FVector::Dist2D(Origin,Stop);
    Distance=0;
    if (Camera.IsValid())
    {
        Camera->Rumble=.43f;
        if (!bBack) Camera->Punch(.78f);
    }
    if (Ink.IsValid()) Ink->SetScalarParameterValue(TEXT("Front"),1.f);
    if (auto* Anim=B->GetMesh()->GetAnimInstance(); Anim && !Montage.IsValid())
        Montage=Anim->PlaySlotAnimationAsDynamicMontage(SprintClip,TEXT("DefaultSlot"),.055f,.08f,1.53f,16);
    Audio=UGameplayStatics::SpawnSoundAttached(RushSound,B->GetRootComponent());
    Invoke(B,TEXT("ShowRushAir"));
    Invoke(B,TEXT("ShowRushWake"));
    UE_LOG(LogRampage,Display,TEXT("Launch back=%d t=%.3f length=%.0f heading=%.1f"),bBack,GetWorld()->GetTimeSeconds(),Span,Heading.Rotation().Yaw);
}

void UIronRampageComponent::MoveRush(float Delta)
{
    ACharacter* B=Beast.Get();
    ACharacter* P=Player.Get();
    const bool Back=Act==EAct::Return;
    const FVector Old=B->GetActorLocation();
    Distance=FMath::Min(Distance+Speed*Delta,Span);
    const FVector New=Origin+Heading*Distance;
    if (!Back) HitWall(Walls.BreakAlong(Old,New,Radius+52,false));
    B->SetActorLocationAndRotation(New,Heading.Rotation(),false,nullptr,ETeleportType::TeleportPhysics);
    Write(B,TEXT("RamProgress"),Age);
    Invoke(B,TEXT("MoveRushVisuals"));
    if (Ink.IsValid()) Ink->SetScalarParameterValue(TEXT("Front"),1.f+Distance/1450.f);
    const FVector PlayerPos=P->GetActorLocation();
    const FVector Near=FMath::ClosestPointOnSegment(PlayerPos,Old,New);
    if (!bPassed && !Floor.IsFalling() && FVector::Dist2D(Near,PlayerPos)<=Radius+P->GetCapsuleComponent()->GetScaledCapsuleRadius())
    {
        bPassed=true;
        Invoke(B,TEXT("ChargeContact"));
        if (Dead(P) || Dead(B)) { Shutdown(true); return; }
        UE_LOG(LogRampage,Display,TEXT("Player contact back=%d t=%.3f"),Back,GetWorld()->GetTimeSeconds());
    }
    if (Back)
    {
        if (Distance<Span-.01f) return;
        HideLane();
        StopFX();
        if (Camera.IsValid()) Camera->Rumble=0;
        // Hand the animation and stars back to TickCharge, but don't let
        // depenetration or a pending launch turn the stun into a second dash.
        Act=EAct::Stunned;
        Age=0;
        OriginalPawnResponse=B->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn);
        bWaitingForSpace=OriginalPawnResponse==ECR_Block;
        if (bWaitingForSpace) B->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);
        Stun(B);
        B->Tags.Remove(Script);
        Write(B,TEXT("RecoveryEnds"),GetWorld()->GetTimeSeconds());
        B->GetCharacterMovement()->ClearAccumulatedForces();
        B->GetCharacterMovement()->DisableMovement();
        B->GetCharacterMovement()->StopMovementImmediately();
        B->SetActorLocation(Stop,false,nullptr,ETeleportType::TeleportPhysics);
        NextJump=GetWorld()->GetTimeSeconds()+5.5;
        UE_LOG(LogRampage,Display,TEXT("Stun t=%.3f phase=%.0f"),GetWorld()->GetTimeSeconds(),Read(B,TEXT("RamPhase")));
    }
    else
    {
        if (Distance<FVector::Dist2D(Origin,Exit)+480) return;
        if (Distance<Span-.01f)
        {
            auto* PC=UGameplayStatics::GetPlayerController(this,0);
            int32 W=0,H=0;
            FVector2D Pixel;
            if (PC)
            {
                PC->GetViewportSize(W,H);
                if (PC->ProjectWorldLocationToScreen(New,Pixel) && Pixel.X>-W*.2 && Pixel.X<W*1.2 &&
                    Pixel.Y>-H*.35 && Pixel.Y<H*1.35) return;
            }
        }
        if (Flag(P,TEXT("LockEngaged?")) && Ref(P,TEXT("TargetActor"))==B && Flag(P,TEXT("Should Rotate")))
        {
            bRotateBack=true;
            SetFlag(P,TEXT("Should Rotate"),false);
        }
        B->SetActorHiddenInGame(true);
        Invoke(B,TEXT("ReleaseChargeContact"));
        Invoke(B,TEXT("StopRushAir"));
        StopFX();
        HideLane();
        Act=EAct::Outside;
        Age=0;
        PickEntrance();
    }
}

void UIronRampageComponent::StartQuake()
{
    ACharacter* B=Beast.Get();
    Invoke(B,TEXT("FinishContinuousTurn"));
    Act=EAct::Quake;
    Age=0;
    Impacts=0;
    TakeControl();
    if (auto* Anim=B->GetMesh()->GetAnimInstance())
        Montage=Anim->PlaySlotAnimationAsDynamicMontage(JumpClip,TEXT("DefaultSlot"),.075f,.09f,1,3);
    Sound(B,StonesSound,Feet(B),.47f,1.16f);
    UE_LOG(LogRampage,Display,TEXT("Quake start t=%.3f"),GetWorld()->GetTimeSeconds());
}

void UIronRampageComponent::Land()
{
    ACharacter* B=Beast.Get();
    ++Impacts;
    if (Camera.IsValid()) Camera->Punch(.25f+.28f*Impacts);
    Sound(B,TremorSound,Feet(B),.35f+.18f*Impacts,1.21f-.11f*Impacts);
    Invoke(B,TEXT("CrashStones"));
    if (Impacts==2) Floor.Warn();
    if (Impacts==3)
    {
        Floor.Collapse();
        if (!Floor.IsFalling() && FVector::Dist2D(Player->GetActorLocation(),B->GetActorLocation())<Radius+170)
        {
            Invoke(B,TEXT("ChargeContact"));
            Invoke(B,TEXT("ReleaseChargeContact"));
        }
    }
    UE_LOG(LogRampage,Display,TEXT("Landing %d t=%.3f"),Impacts,GetWorld()->GetTimeSeconds());
}

void UIronRampageComponent::TickComponent(float Delta,ELevelTick TickType,FActorComponentTickFunction* ThisTick)
{
    Super::TickComponent(Delta,TickType,ThisTick);
    AnimateContact(IncomingHit,Delta);
    if (Act==EAct::Waiting)
    {
        if (Dead(Beast.Get())) { Shutdown(true); return; }
        EnsureView();
        if (Player.IsValid() && Dead(Player.Get())) { Shutdown(true); return; }
        TrackCharge();
        return;
    }
    if (Act==EAct::Open) TrackCharge();
    ACharacter* B=Beast.Get();
    ACharacter* P=Player.Get();
    if (Dead(B) || Dead(P)) { Shutdown(true); return; }
    if (bWaitingForSpace && FVector::Dist2D(P->GetActorLocation(),B->GetActorLocation())>
        Radius+P->GetCapsuleComponent()->GetScaledCapsuleRadius()+6.) RestorePawnBlock();
    Floor.Tick(Delta);
    if (Dead(P)) { Shutdown(true); return; }
    Age+=Delta;
    switch (Act)
    {
    case EAct::Roar:
        Age=GetWorld()->GetTimeSeconds()-RoarStarted;
        if (Camera.IsValid()) Camera->Rumble=.68f+.32f*FMath::Min(Age/(Roar-CueTime),1.f);
        if (!bRoarTail && Age>=1.65f)
        {
            bRoarTail=true;
            Sound(B,RoarTail,B->GetActorLocation(),.94f,.63f);
        }
        if (Age>=Roar-CueTime && !Lane.IsValid())
        {
            Heading=(P->GetActorLocation()-B->GetActorLocation()).GetSafeNormal2D();
            if (Heading.IsNearlyZero()) Heading=B->GetActorForwardVector().GetSafeNormal2D();
            B->SetActorRotation(Heading.Rotation());
            Exit=Rim(B->GetActorLocation(),Heading);
            Stop=Exit+Heading*3100;
            SetLane(B->GetActorLocation(),Exit);
        }
        if (Age>=Roar) { LeaveGuard(); Launch(false); }
        break;
    case EAct::Depart:
    case EAct::Return:
        MoveRush(Delta);
        break;
    case EAct::Outside:
        if (Camera.IsValid()) Camera->Rumble=.17f+.83f*FMath::Square(Age/Absence);
        if (Age>=Absence-.7f && !Lane.IsValid())
        {
            AimReturn();
            Sound(B,StonesSound,Entry,.72f,1.15f);
        }
        if (Age>=Absence-.22f && Lane.IsValid())
        {
            // Re-emerge just beyond the incoming wall, already moving at full speed.
            const FVector Approach=Entry-Heading*(80+Speed*FMath::Max(0.f,Absence-Age));
            B->SetActorLocationAndRotation(Approach,Heading.Rotation(),false,nullptr,ETeleportType::TeleportPhysics);
            if (B->IsHidden())
            {
                B->SetActorHiddenInGame(false);
                UE_LOG(LogRampage,Display,TEXT("Reappeared t=%.3f"),GetWorld()->GetTimeSeconds());
                if (auto* Anim=B->GetMesh()->GetAnimInstance())
                    Montage=Anim->PlaySlotAnimationAsDynamicMontage(SprintClip,TEXT("DefaultSlot"),.05f,.08f,1.53f,16);
            }
        }
        if (Age>=Absence) Launch(true);
        break;
    case EAct::Stunned:
        B->GetCharacterMovement()->StopMovementImmediately();
        if (!B->GetActorLocation().Equals(Stop,.1))
            B->SetActorLocation(Stop,false,nullptr,ETeleportType::TeleportPhysics);
        if (Read(B,TEXT("RamPhase"))!=4 || Age>2.5f)
        {
            if (Read(B,TEXT("RamPhase"))==4) Invoke(B,TEXT("RecoverRush"));
            Act=EAct::Open;
            GiveControl();
            UE_LOG(LogRampage,Display,TEXT("Stun released t=%.3f position=%s"),GetWorld()->GetTimeSeconds(),*Stop.ToCompactString());
        }
        break;
    case EAct::Open:
        if (GetWorld()->GetTimeSeconds()>=NextJump && !Floor.IsFalling() &&
            !Read(B,TEXT("RamPhase")) && !Read(B,TEXT("SlamPhase")) && !Flag(B,TEXT("TurningForRush")) &&
            !IsValid(Ref(B,TEXT("ActiveStrike"))) && !Flag(Ref(B,TEXT("HitReaction")),TEXT("Staggered")) &&
            GetWorld()->GetTimeSeconds()>=Read(B,TEXT("RecoveryEnds")) && Floor.CanBreak() &&
            FVector::Dist2D(P->GetActorLocation(),B->GetActorLocation())<1550.) StartQuake();
        break;
    case EAct::Quake:
        if (Impacts<3 && (!Montage.IsValid() || !B->GetMesh()->GetAnimInstance() ||
            !B->GetMesh()->GetAnimInstance()->Montage_IsPlaying(Montage.Get()) ||
            Flag(Ref(B,TEXT("HitReaction")),TEXT("Staggered"))))
        {
            Floor.ClearWarning();
            StopFX();
            NextJump=GetWorld()->GetTimeSeconds()+4.;
            Act=EAct::Open;
            GiveControl();
            UE_LOG(LogRampage,Display,TEXT("Interrupted quake"));
            return;
        }
        while (Impacts<3 && Age>=JumpClip->GetPlayLength()*Impacts+.70f)
        {
            Land();
            if (Dead(P) || Dead(B)) { Shutdown(true); return; }
        }
        if (Age>=3*JumpClip->GetPlayLength())
        {
            NextJump=GetWorld()->GetTimeSeconds()+18.;
            Act=EAct::Open;
            GiveControl();
        }
        break;
    default: break;
    }
}

void UIronRampageComponent::RestorePawnBlock()
{
    if (!bWaitingForSpace) return;
    bWaitingForSpace=false;
    if (Beast.IsValid() && !Dead(Beast.Get()))
        Beast->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn,OriginalPawnResponse);
}

void UIronRampageComponent::Shutdown(bool bPlaying)
{
    if (Act==EAct::Finished) return;
    const bool InRush=Act==EAct::Depart || Act==EAct::Return;
    Act=EAct::Finished;
    if (auto* Batch=IncomingHit.Sparks.Get()) Batch->DestroyComponent();
    SetComponentTickEnabled(false);
    LeaveGuard();
    StopFX();
    RestoreLock();
    RestorePawnBlock();
    HideLane();
    if (auto* Mod=Camera.Get())
        if (auto* PCM=UGameplayStatics::GetPlayerCameraManager(this,0)) PCM->RemoveCameraModifier(Mod);
    Camera.Reset();
    if (auto* B=Beast.Get())
    {
        if (bPlaying && InRush)
        {
            Invoke(B,TEXT("ReleaseChargeContact"));
            Invoke(B,TEXT("StopRushAir"));
        }
        if (bPlaying && bScript) B->SetActorHiddenInGame(false);
        B->Tags.Remove(Script);
    }
    if (!bPlaying || Dead(Beast.Get())) Floor.Cleanup();
    Walls.Cleanup();
    UE_LOG(LogRampage,Display,TEXT("Encounter closed"));
}

void UIronRampageComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    if (Act!=EAct::Finished) Shutdown(false);
    else Floor.Cleanup();
    Super::EndPlay(Reason);
}
