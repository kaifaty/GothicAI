#include "ForestMode.h"

#if WITH_EDITOR
#include "AssetCompilingManager.h"
#endif

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "PrimitiveSceneProxy.h"
#include "GPUProfiler.h"
#include "RenderCommandFence.h"
#include "RHICommandList.h"
#include "RenderingThread.h"
#include "UnrealClient.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, Forest59, "Forest59");

namespace
{
    FVector ReadPosition(const TArray<TSharedPtr<FJsonValue>>& V)
    {
        if (V.Num() != 3)
            UE_LOG(LogTemp, Fatal, TEXT("Invalid forest position"));
        return FVector(V[0]->AsNumber(), V[1]->AsNumber(), V[2]->AsNumber());
    }

    template<class T>
    T* SceneComponent(UWorld* World)
    {
        AActor* Owner = World->SpawnActor<AActor>();
        T* Component = NewObject<T>(Owner);
        Component->SetMobility(EComponentMobility::Movable);
        Owner->SetRootComponent(Component);
        Owner->AddInstanceComponent(Component);
        return Component;
    }

    UStaticMesh* LoadForestMesh(const TCHAR* Path)
    {
        UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Path);
        if (!Mesh)
            UE_LOG(LogTemp, Fatal, TEXT("Import required for %s"), Path);
        return Mesh;
    }
}

#if WITH_EDITOR
bool AForestMode::PrepareSourceTree(UStaticMesh* Mesh)
{
    if (!Mesh || Mesh->GetNumSourceModels() != 1 || Mesh->IsNaniteAssembly())
        return false;
    // The assembly has no Lumen, DFAO, or distance-field shadows in this probe.
    Mesh->Modify();
    auto& Settings = Mesh->GetSourceModel(0).BuildSettings;
    Settings.MaxLumenMeshCards = 0;
    Settings.DistanceFieldResolutionScale = 0.0f;
    Mesh->bGenerateMeshDistanceField = false;
    Mesh->PostEditChange();
    UE_LOG(LogTemp, Display, TEXT("Forest source tree: Lumen mesh cards=0 distance field scale=0"));
    return true;
}
#endif

AForestMode::AForestMode()
{
    DefaultPawnClass = nullptr;
    HUDClass = nullptr;
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = true;
    PrimaryActorTick.TickGroup = TG_PrePhysics;
}

void AForestMode::StartPlay()
{
    Super::StartPlay();
    if (!FParse::Param(FCommandLine::Get(), TEXT("ForestProbe")) ||
        GetWorld()->WorldType != EWorldType::Game)
    {
        SetActorTickEnabled(false);
        return;
    }
    CheckOnly = !FParse::Param(FCommandLine::Get(), TEXT("ForestTiming"));
    const bool Empty = FParse::Param(FCommandLine::Get(), TEXT("ForestEmpty"));
    FString Json;
    TSharedPtr<FJsonObject> Data;
    if (!FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Bench/forest.json"))) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Data) || !Data.IsValid())
        UE_LOG(LogTemp, Fatal, TEXT("Missing or invalid scene input"));

    const auto& Trees = Data->GetArrayField(TEXT("trees"));
    for (const auto& Entry : Data->GetArrayField(TEXT("static_views")))
    {
        const auto& V = Entry->AsObject();
        Views.Add(FPose{ReadPosition(V->GetArrayField(TEXT("eye"))),
                        ReadPosition(V->GetArrayField(TEXT("target"))), V->GetStringField(TEXT("name"))});
    }
    for (const auto& Entry : Data->GetArrayField(TEXT("run")))
    {
        const auto& V = Entry->AsObject();
        Track.Add(FPose{ReadPosition(V->GetArrayField(TEXT("eye"))),
                        ReadPosition(V->GetArrayField(TEXT("target"))), TEXT("pass")});
    }
    if (Views.Num() != 5 || Track.Num() != 121 || Trees.Num() != 1024)
        UE_LOG(LogTemp, Fatal, TEXT("Unexpected camera or tree count"));
    UWorld* World = GetWorld();
    auto* Floor = SceneComponent<UStaticMeshComponent>(World);
    Floor->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Floor->SetStaticMesh(LoadForestMesh(TEXT("/Game/Forest/Ground.Ground")));
    Floor->RegisterComponent();
    if (!Empty)
    {
        Forest = SceneComponent<UInstancedStaticMeshComponent>(World);
        Forest->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Forest->SetCanEverAffectNavigation(false);
        UStaticMesh* TreeMesh = LoadForestMesh(TEXT("/Game/Forest/Spruce.Spruce"));
#if WITH_EDITOR
        // The assembly dependencies and material shaders must be ready before we register the ISM.
        FAssetCompilingManager::Get().FinishAllCompilation();
#endif
#if WITH_EDITORONLY_DATA
        const auto& Settings = TreeMesh->GetNaniteSettings();
        const auto& Assembly = Settings.NaniteAssemblyData;
        if (!TreeMesh->IsNaniteEnabled() || !TreeMesh->IsNaniteAssembly() ||
            Settings.ShapePreservation != ENaniteShapePreservation::Voxelize ||
            Assembly.Parts.Num() != 15 || Assembly.Nodes.Num() != 7175)
            UE_LOG(LogTemp, Fatal, TEXT("Invalid Nanite assembly: %d parts, %d nodes"),
                   Assembly.Parts.Num(), Assembly.Nodes.Num());
        UE_LOG(LogTemp, Display, TEXT("Verified 15 assembly parts and 7175 nodes with Voxelize"));
#endif
        Forest->SetStaticMesh(TreeMesh);
        TArray<FTransform> Transforms;
        Transforms.Reserve(Trees.Num());
        for (const auto& Entry : Trees)
        {
            const auto& Tree = Entry->AsArray();
            Transforms.Emplace(FRotator(0.0, Tree[2]->AsNumber(), 0.0), ReadPosition(Tree[1]->AsArray()));
        }
        Forest->AddInstances(Transforms, false, false, false);
        Forest->RegisterComponent();
        if (Forest->GetInstanceCount() != 1024)
            UE_LOG(LogTemp, Fatal, TEXT("Failed to instantiate forest"));
    }

    // Noon in OpenGothic sky.cpp. Convert incoming sunlight from (X,Y,Z) to (X,-Z,Y).
    auto* Sun = SceneComponent<UDirectionalLightComponent>(World);
    Sun->SetWorldRotation(FVector(0.56, 0.0, -435.0 / 504.0).Rotation());
    Sun->SetIntensity(128000.0f);
    Sun->SetAtmosphereSunLight(true);
    Sun->SetCastShadows(true);
    Sun->RegisterComponent();
    SceneComponent<USkyAtmosphereComponent>(World)->RegisterComponent();
    auto* Sky = SceneComponent<USkyLightComponent>(World);
    Sky->bLowerHemisphereIsBlack = false;
    Sky->SetIntensity(4.7f);
    Sky->SetLightColor(FLinearColor(1.0f, 0.84f, 0.575f));
    Sky->RegisterComponent();
    Sky->RecaptureSky();

    ViewCamera = World->SpawnActor<ACameraActor>();
    auto* Camera = ViewCamera->GetCameraComponent();
    Camera->SetAspectRatio(16.0f / 9.0f);
    Camera->SetFieldOfView(float(Data->GetNumberField(TEXT("horizontal_fov"))));
    Camera->SetConstraintAspectRatio(false);
    auto& Post = Camera->PostProcessSettings;
    Post.bOverride_AutoExposureMethod = true;
    Post.AutoExposureMethod = AEM_Manual;
    Post.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
    Post.AutoExposureApplyPhysicalCameraExposure = false;
    Post.bOverride_AutoExposureBias = true;
    Post.AutoExposureBias = -15.05f;
    Post.bOverride_VignetteIntensity = true;
    Post.VignetteIntensity = 0.0f;
    APlayerController* PC = World->GetFirstPlayerController();
    if (!PC || !PC->PlayerCameraManager)
        UE_LOG(LogTemp, Fatal, TEXT("A local game viewport is required"));
    PC->SetViewTarget(ViewCamera);
    SetPose(Views[0], true);
    const FString Tag = FString(Empty ? TEXT("empty-") : TEXT("forest-")) +
                        (CheckOnly ? TEXT("check-") : TEXT("run-")) + FGuid::NewGuid().ToString();
    Output = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Probe") / Tag);
    if (!IFileManager::Get().MakeDirectory(*Output, true))
        UE_LOG(LogTemp, Fatal, TEXT("Cannot create %s"), *Output);
    if (!CheckOnly)
        GpuSamples.Reserve(1200);
    for (auto& Samples : Starts)
        Samples.Reserve(180);
    UE_LOG(LogTemp, Display, TEXT("Forest input %s trees=%d FOV=%f output=%s"),
        *Data->GetStringField(TEXT("instance_sha256")), Empty ? 0 : Trees.Num(),
        Camera->FieldOfView, *Output);
}

void AForestMode::SetPose(const FPose& Pose, bool Cut)
{
    ViewCamera->SetActorLocationAndRotation(Pose.Eye, (Pose.Target - Pose.Eye).Rotation());
    if (Cut)
        GetWorld()->GetFirstPlayerController()->PlayerCameraManager->SetGameCameraCutThisFrame();
}

void AForestMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!ViewCamera || Done)
        return;
    if (View == Views.Num() + 1)
    {
        if (++Frame < 5 || FScreenshotRequest::IsScreenshotRequested())
            return;
        FString Cadence = TEXT("view,frame,elapsed_ms\n");
        for (int32 J = 0; J <= Views.Num(); ++J)
        {
            const auto& Samples = Starts[J];
            const auto& Label = J == Views.Num() ? Track[0].Label : Views[J].Label;
            if (Samples.Num() != (J == Views.Num() ? Track.Num() : (CheckOnly ? 6 : 180)))
                UE_LOG(LogTemp, Fatal, TEXT("Incomplete timestamps for %s"), *Label);
            for (int32 K = 0; K < Samples.Num(); ++K)
                Cadence += FString::Printf(TEXT("%s,%d,%.6f\n"), *Label, K, (Samples[K] - Samples[0]) * 1000.0);
        }
        if (!FFileHelper::SaveStringToFile(Cadence, *(Output / TEXT("cadence.csv")),
                FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
            UE_LOG(LogTemp, Fatal, TEXT("Cannot save cadence file"));
        if (!CheckOnly)
        {
            FString Gpu = TEXT("view,receipt_frame,busy_ms,disjoint\n");
            for (const FGpuSample& Sample : GpuSamples)
            {
                const auto& Label = Sample.ViewIndex == Views.Num() ? Track[0].Label : Views[Sample.ViewIndex].Label;
                Gpu += FString::Printf(TEXT("%s,%d,%.6f,%d\n"), *Label, Sample.Arrival,
                    FPlatformTime::ToSeconds64(Sample.Cycles) * 1000.0, int32(Sample.Disjoint));
            }
            if (!FFileHelper::SaveStringToFile(Gpu, *(Output / TEXT("gpu.csv")),
                    FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
                UE_LOG(LogTemp, Fatal, TEXT("Cannot save GPU timestamps"));
            UE_LOG(LogTemp, Display, TEXT("GPU history: %d samples"), GpuSamples.Num());
        }
        Done = true;
        UE_LOG(LogTemp, Display, TEXT("Forest complete %s"), *Output);
        FPlatformMisc::RequestExit(false);
        return;
    }
    const bool Moving = View == Views.Num();
    const int32 Warm = View == 0 ? 95 : (CheckOnly ? 30 : 64);
    const int32 Count = Moving ? Track.Num() : (CheckOnly ? 6 : 180);
    if (!CheckOnly && View == 0 && Frame == 0)
        WarmUntil = FPlatformTime::Seconds() + 12.0;
    const int32 I = Frame - Warm;
    const FPose& Pose = Moving ? Track[FMath::Max(0, I)] : Views[View];
    // Completed GPU work arrives asynchronously. Keep arrival indices distinct from camera poses.
    if (!CheckOnly)
    {
        static FRHIGPUFrameTimeHistory::FState History;
        uint64 Cycles = 0;
        using EStatus = FRHIGPUFrameTimeHistory::EResult;
        for (;;)
        {
            const EStatus Status = History.PopFrameCycles(Cycles);
            if (Status == EStatus::Empty)
                break;
            if (I >= 0)
                GpuSamples.Add(FGpuSample{View, I, Cycles, Status == EStatus::Disjoint});
        }
    }
    if (I == 0)
    {
        if (Forest)
        {
            const auto* Proxy = Forest->GetSceneProxy();
            if (!Forest->HasValidNaniteData() || !Proxy || !Proxy->IsNaniteMesh())
                UE_LOG(LogTemp, Fatal, TEXT("Expected Nanite rendering for %s (data=%d proxy=%d nanite=%d)"),
                       *Pose.Label, int(Forest->HasValidNaniteData()), int(Proxy != nullptr), int(Proxy && Proxy->IsNaniteMesh()));
            UE_LOG(LogTemp, Display, TEXT("Nanite proxy confirmed: %s"), *Pose.Label);
        }
        UGameViewportClient* Client = GetWorld()->GetGameViewport();
        if (!Client || !Client->Viewport || Client->Viewport->GetSizeXY() != FIntPoint(2560, 1440))
            UE_LOG(LogTemp, Fatal, TEXT("Expected 2560 x 1440 viewport"));
        for (const TCHAR* Name : { TEXT("r.Nanite"), TEXT("r.Nanite.Foliage"), TEXT("r.Shadow.Virtual.Enable"), TEXT("r.ScreenPercentage") })
        {
            const IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name);
            if (!Var || Var->GetInt() != (FCString::Strcmp(Name, TEXT("r.ScreenPercentage")) == 0 ? 100 : 1))
                UE_LOG(LogTemp, Fatal, TEXT("Unexpected setting %s"), Name);
        }
    }
    if (!CheckOnly && I == 0)
    {
        const FDateTime Now = FDateTime::UtcNow();
        const int64 UnixMs = Now.ToUnixTimestamp() * 1000 + Now.GetMillisecond();
        UE_LOG(LogTemp, Display, TEXT("View %s start_ms=%lld"), *Pose.Label, static_cast<long long>(UnixMs));
    }
    if (I >= 0)
        Starts[View].Add(FPlatformTime::Seconds());
    // Offscreen D3D12 has no swapchain pacing. Submit frame N-1, then wait
    // for N-2 before starting N, matching OpenGothic's two frame slots.
    FGPUFenceRHIRef Latest = RHICreateGPUFence(TEXT("Forest frame"));
    ENQUEUE_RENDER_COMMAND(EndForestFrame)(
        [Latest, Older = MoveTemp(PriorFrame)](FRHICommandListImmediate& Cmd) {
            Cmd.WriteGPUFence(Latest.GetReference());
            Cmd.ImmediateFlush(EImmediateFlushType::DispatchToRHIThread);
            if (Older.IsValid())
                Older->Wait(Cmd, FRHIGPUMask::GPU0());
        });
    PriorFrame = MoveTemp(Latest);
    FRenderCommandFence Submitted;
    Submitted.BeginFence();
    Submitted.Wait();
    SetPose(Pose, Frame == 0);
    if (!CheckOnly && View == 0 && Frame + 1 == Warm && FPlatformTime::Seconds() < WarmUntil)
        return;
    if (CheckOnly && (I + 1 == Count || (Moving && (I == 0 || I == 60))))
    {
        const FString Name = I + 1 == Count ? Pose.Label : Pose.Label + FString::FromInt(I);
        FScreenshotRequest::RequestScreenshot(Output / (Name + TEXT(".png")), false, false);
    }
    if (++Frame == Warm + Count)
    {
        ++View;
        Frame = 0;
    }
}
