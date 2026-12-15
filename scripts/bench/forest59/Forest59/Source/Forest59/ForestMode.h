#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "RHIResources.h"
#include "ForestMode.generated.h"

class UStaticMesh;

class ACameraActor;
class UInstancedStaticMeshComponent;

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
#endif
private:
    struct FPose { FVector Eye; FVector Target; FString Label; };
    TArray<FPose> Views;
    TArray<FPose> Track;
    UPROPERTY() TObjectPtr<ACameraActor> ViewCamera;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Forest;
    FString Output;
    struct FGpuSample { int32 ViewIndex; int32 Arrival; uint64 Cycles; bool Disjoint; };
    TArray<FGpuSample> GpuSamples;
    FGPUFenceRHIRef PriorFrame;
    int32 View = 0;
    int32 Frame = 0;
    bool CheckOnly = true;
    bool Done = false;
    double WarmUntil = 0;
    TArray<double> Starts[6];
    void SetPose(const FPose& Pose, bool Cut);
};
