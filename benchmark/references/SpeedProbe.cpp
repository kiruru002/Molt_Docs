#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "UObject/UnrealType.h"
#include "UObject/Stack.h"

namespace
{
    struct FProbeParams
    {
        int32 Seed;
        int32 Result;
    };

    struct FProbeCase
    {
        const TCHAR* Name;
        int32 Calls;
        int32 Work;
        UFunction* Function = nullptr;
        int64 Expected = 0;
    };

    int32 ReferenceValue(int32 Seed, int32 Work)
    {
        if (Work == 1) { return Seed + 1; }
        if (Work == 128) { return Seed + 128 * 123; }
        int32 Value = Seed;
        for (int32 I = 0; I < Work; ++I)
        {
            Value = (Value * 251 + 17) % 65521;
        }
        return Value;
    }

    bool RunProbe(UWorld* World, const FString& Path)
    {
        if (!World || !World->IsGameWorld()) { return false; }
        UClass* Type = Path.StartsWith(TEXT("/Game/")) ? LoadObject<UClass>(nullptr, *Path) : FindObject<UClass>(nullptr, *Path);
        if (!Type || !Type->IsChildOf(AActor::StaticClass())) { return false; }
        AActor* Actor = World->SpawnActor<AActor>(Type, FTransform::Identity);
        if (!Actor) { return false; }
        if (!Actor->GetRootComponent())
        {
            USceneComponent* Root = NewObject<USceneComponent>(Actor);
            Actor->SetRootComponent(Root);
            Root->RegisterComponent();
        }
        Actor->SetActorLocation(FVector(0, 0, 123));
        if (Actor->GetActorLocation().Z != 123) { return false; }
        FPlatformProcess::SetThreadAffinityMask(0x10);
        FProbeCase Cases[] = {{TEXT("BenchCall"), 100000, 1}, {TEXT("BenchMath"), 2000, 512}, {TEXT("BenchRead"), 2000, 128}};
        for (FProbeCase& C : Cases)
        {
            GInitRunaway();
            C.Function = Actor->FindFunction(FName(C.Name));
            UE_LOG(LogTemp, Display, TEXT("PROBE setup %s %s"), C.Name, *GetNameSafe(C.Function));
            if (!C.Function || C.Function->ParmsSize != sizeof(FProbeParams) || C.Function->NumParms != 2 || C.Function->ReturnValueOffset != 4) { return false; }
            UE_LOG(LogTemp, Display, TEXT("IMPL %s native=%d bytecode=%d"), *C.Function->GetPathName(), C.Function->HasAnyFunctionFlags(FUNC_Native), C.Function->Script.Num());
            if (Path.StartsWith(TEXT("/Game/")) && (C.Function->HasAnyFunctionFlags(FUNC_Native) || C.Function->Script.IsEmpty())) { return false; }
            for (int32 I = 0; I < C.Calls; ++I)
            {
                const int32 Seed = 1 + (I & 255);
                const int32 Expected = ReferenceValue(Seed, C.Work);
                C.Expected += Expected;
                if (I < 256)
                {
                    FProbeParams P{Seed, -1};
                    Actor->ProcessEvent(C.Function, &P);
                    if (P.Result != Expected)
                    {
                        UE_LOG(LogTemp, Error, TEXT("PROBE mismatch %d got %d expected %d"), Seed, P.Result, Expected);
                        return false;
                    }
                }
            }
        }
        // Rotate the order so every case runs first equally often.
        for (int32 Round = -3; Round < 15; ++Round)
        {
            for (int32 K = 0; K < 3; ++K)
            {
                const FProbeCase& C = Cases[(Round + 3 + K) % 3];
                int64 Sum = 0;
                // Keep each block under the normal K2 iteration budget. Exclude resets from timing.
                const int32 Block = C.Work == 1 ? C.Calls : 125;
                uint64 Elapsed = 0;
                for (int32 First = 0; First < C.Calls; First += Block)
                {
                    GInitRunaway();
                    const uint64 Start = FPlatformTime::Cycles64();
                    for (int32 I = First; I < First + Block; ++I)
                    {
                        FProbeParams P{1 + (I & 255), -1};
                        Actor->ProcessEvent(C.Function, &P);
                        Sum += P.Result;
                    }
                    Elapsed += FPlatformTime::Cycles64() - Start;
                }
                if (Sum != C.Expected) { return false; }
                if (Round >= 0)
                {
                    UE_LOG(LogTemp, Display, TEXT("PROBE row %s %d %d %d %lld %.6f"), C.Name, Round, C.Calls, C.Work, Sum, FPlatformTime::ToSeconds64(Elapsed) * 1.e9 / C.Calls);
                }
            }
        }
        return true;
    }

    FAutoConsoleCommandWithWorldAndArgs SpeedCommand(TEXT("Bench.RunSpeed"), TEXT("Run in a dedicated -game process. Exits on completion."), FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
    {
        if (GIsEditor || !FParse::Param(FCommandLine::Get(), TEXT("SpeedTest"))) { return; }
        const bool Ok = Args.Num() == 1 && RunProbe(World, Args[0]);
        UE_LOG(LogTemp, Display, TEXT("PROBE finished %d"), Ok);
        FPlatformMisc::RequestExitWithStatus(false, Ok ? 0 : 1);
    }));
}

