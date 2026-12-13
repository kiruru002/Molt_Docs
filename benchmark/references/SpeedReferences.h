#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SpeedReferences.generated.h"

// Keep the reflected signatures identical to the two script implementations.
UCLASS()
class ANativeSpeedProbe : public AActor
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable)
    int32 BenchCall(int32 Seed);

    UFUNCTION(BlueprintCallable)
    int32 BenchMath(int32 Seed);

    UFUNCTION(BlueprintCallable)
    int32 BenchRead(int32 Seed);
};

// Only the signatures are native. All work in the child is performed by K2 nodes.
UCLASS(Abstract, Blueprintable)
class AGraphSpeedProbe : public AActor
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintImplementableEvent)
    int32 BenchCall(int32 Seed);

    UFUNCTION(BlueprintImplementableEvent)
    int32 BenchMath(int32 Seed);

    UFUNCTION(BlueprintImplementableEvent)
    int32 BenchRead(int32 Seed);
};

