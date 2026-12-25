#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "RHIResources.h"
#include "ForestMode.generated.h"

class UStaticMesh;
class USkeletalMesh;
class USkeleton;

class ACameraActor;
class UPrimitiveComponent;

UCLASS()
class AForestMode final : public AGameModeBase
{
    GENERATED_BODY()
public:
    AForestMode();
    void StartPlay() override;
    void Tick(float DeltaSeconds) override;
#if WITH_EDITOR
    UFUNCTION(BlueprintCallable, Category="Forest")
    static bool PrepareSourceTree(UStaticMesh* Mesh);
    // Bones in parent-first order. Pivots are in mesh space, without rotation.
    UFUNCTION(BlueprintCallable, Category="Forest")
    static USkeleton* MakeSkeleton(const FString& Path, const TArray<FName>& Names, const TArray<int32>& Parents, const TArray<FVector>& Pivots);
    // Waits for the plugin's bake, which runs in the background.
    UFUNCTION(BlueprintCallable, Category="Forest")
    static bool FinishWind(USkeletalMesh* Mesh);
#endif
private:
    struct FPose { FVector Eye; FVector Target; FString Label; };
    TArray<FPose> Views;
    TArray<FPose> Track;
    UPROPERTY() TObjectPtr<ACameraActor> ViewCamera;
    UPROPERTY() TObjectPtr<UPrimitiveComponent> Forest;
    FString Output;
    struct FGpuSample { int32 ViewIndex; int32 Arrival; uint64 Cycles; bool Disjoint; };
    TArray<FGpuSample> GpuSamples;
    FGPUFenceRHIRef PriorFrame;
    int32 View = 0;
    int32 Frame = 0;
    bool CheckOnly = true;
    bool EveryFrame = false;
    bool Done = false;
    double WarmUntil = 0;
    TArray<double> Starts[6];
    void SetPose(const FPose& Pose, bool Cut);
    void PlantStatic(const TArray<FTransform>& Transforms);
    void PlantSwaying(const TArray<FTransform>& Transforms);
};
