#include "SpeedReferences.h"

int32 ANativeSpeedProbe::BenchCall(int32 Seed)
{
    return Seed + 1;
}

int32 ANativeSpeedProbe::BenchMath(int32 Seed)
{
    int32 Value = Seed;
    for (int32 I = 0; I < 512; ++I)
    {
        Value = (Value * 251 + 17) % 65521;
    }
    return Value;
}

// One actual read per iteration, even with loop-invariant coordinates.
static FORCENOINLINE int32 ReadPositionZ(const AActor* Actor)
{
    return static_cast<int32>(Actor->GetActorLocation().Z);
}

int32 ANativeSpeedProbe::BenchRead(int32 Seed)
{
    int32 Value = Seed;
    for (int32 I = 0; I < 128; ++I)
    {
        Value += ReadPositionZ(this);
    }
    return Value;
}

