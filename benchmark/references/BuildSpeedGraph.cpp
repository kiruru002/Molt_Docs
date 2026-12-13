#include "SpeedReferences.h"

#if WITH_EDITOR
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "K2Node_AssignmentStatement.h"
#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_TemporaryVariable.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "UObject/SavePackage.h"

namespace
{
    using FK2 = UEdGraphSchema_K2;

    template<class T, class F>
    T* MakeNode(UEdGraph* Graph, int32 X, int32 Y, F Configure)
    {
        FGraphNodeCreator<T> Creator(*Graph);
        T* Node = Creator.CreateNode();
        Node->NodePosX = X;
        Node->NodePosY = Y;
        Configure(Node);
        Creator.Finalize();
        return Node;
    }

    UEdGraphPin* Pin(UEdGraphNode* Node, FName Name)
    {
        UEdGraphPin* P = Node->FindPin(Name);
        if (!P)
        {
            for (auto* Other : Node->Pins)
            {
                UE_LOG(LogTemp, Error, TEXT("Graph pin available %s"), *Other->PinName.ToString());
            }
            UE_LOG(LogTemp, Fatal, TEXT("Missing pin %s"), *Name.ToString());
        }
        return P;
    }

    void Wire(UEdGraphPin* A, UEdGraphPin* B)
    {
        if (!GetDefault<FK2>()->TryCreateConnection(A, B))
        {
            UE_LOG(LogTemp, Fatal, TEXT("Wire failed %s to %s"), *A->PinName.ToString(), *B->PinName.ToString());
        }
    }

    void BuildGraph(UBlueprint* BP, UEdGraph* Loop, const TCHAR* Name, int32 Count)
    {
        UEdGraph* G = FBlueprintEditorUtils::CreateNewGraph(BP, Name, UEdGraph::StaticClass(), FK2::StaticClass());
        FBlueprintEditorUtils::AddFunctionGraph(BP, G, false, AGraphSpeedProbe::StaticClass());
        TArray<UK2Node_FunctionEntry*> Entries;
        G->GetNodesOfClass(Entries);
        auto* Entry = Entries[0];
        auto* Result = FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entry);
        Result->NodePosX = Count == 1 ? 640 : 1780;
        Result->NodePosY = 0;
        auto* Seed = Pin(Entry, TEXT("Seed"));
        auto* Return = Pin(Result, FK2::PN_ReturnValue);
        auto* Then = Pin(Entry, FK2::PN_Then);
        auto* End = Pin(Result, FK2::PN_Execute);
        Then->BreakAllPinLinks();
        auto Call = [&](FName Fn, int32 X, int32 Y, UClass* Owner = UKismetMathLibrary::StaticClass())
        {
            return MakeNode<UK2Node_CallFunction>(G, X, Y, [&](auto* N) { N->SetFromFunction(Owner->FindFunctionByName(Fn)); });
        };
        auto Binary = [&](FName Fn, UEdGraphPin* A, int32 B, int32 X, int32 Y)
        {
            auto* N = Call(Fn, X, Y);
            Wire(A, Pin(N, TEXT("A")));
            GetDefault<FK2>()->TrySetDefaultValue(*Pin(N, TEXT("B")), FString::FromInt(B));
            return Pin(N, FK2::PN_ReturnValue);
        };
        if (Count == 1)
        {
            Wire(Then, End);
            Wire(Binary(TEXT("Add_IntInt"), Seed, 1, 320, 128), Return);
            return;
        }

        auto* Var = MakeNode<UK2Node_TemporaryVariable>(G, 128, 368, [](auto* N) { N->VariableType.PinCategory = FK2::PC_Int; });
        auto* Value = Var->GetVariablePin();
        auto Assign = [&](int32 X, int32 Y)
        {
            auto* Node = MakeNode<UK2Node_AssignmentStatement>(G, X, Y, [](auto*) {});
            Wire(Value, Node->GetVariablePin());
            return Node;
        };
        auto* Init = Assign(340, 0);
        auto* Store = Assign(1460, -160);
        Wire(Then, Pin(Init, FK2::PN_Execute));
        Wire(Seed, Init->GetValuePin());
        auto* ForLoop = MakeNode<UK2Node_MacroInstance>(G, 640, 0, [&](auto* N) { N->SetMacroGraph(Loop); });
        Wire(Pin(Init, FK2::PN_Then), Pin(ForLoop, FK2::PN_Execute));
        GetDefault<FK2>()->TrySetDefaultValue(*Pin(ForLoop, TEXT("LastIndex")), FString::FromInt(Count - 1));
        Wire(Pin(ForLoop, TEXT("LoopBody")), Pin(Store, FK2::PN_Execute));
        Wire(Pin(ForLoop, TEXT("Completed")), End);
        Wire(Value, Return);
        if (Count == 512)
        {
            auto* Product = Binary(TEXT("Multiply_IntInt"), Value, 251, 640, 384);
            auto* Sum = Binary(TEXT("Add_IntInt"), Product, 17, 900, 384);
            Wire(Binary(TEXT("Percent_IntInt"), Sum, 65521, 1160, 384), Store->GetValuePin());
        }
        else
        {
            auto* Location = Call(TEXT("K2_GetActorLocation"), 320, 640, AActor::StaticClass());
            auto* Split = Call(TEXT("BreakVector"), 640, 640);
            auto* Trunc = Call(TEXT("FTrunc"), 900, 640);
            auto* Sum = Call(TEXT("Add_IntInt"), 1160, 480);
            Wire(Pin(Location, FK2::PN_ReturnValue), Pin(Split, TEXT("InVec")));
            Wire(Pin(Split, TEXT("Z")), Pin(Trunc, TEXT("A")));
            Wire(Value, Pin(Sum, TEXT("A")));
            Wire(Pin(Trunc, FK2::PN_ReturnValue), Pin(Sum, TEXT("B")));
            Wire(Pin(Sum, FK2::PN_ReturnValue), Store->GetValuePin());
        }
    }

    void MakeSpeedBlueprint()
    {
        if (!GIsEditor || !FParse::Param(FCommandLine::Get(), TEXT("MakeSpeedBlueprint"))) { return; }
        const FString PackageName = TEXT("/Game/BP_SpeedProbe");
        const FString File = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
        if (FPaths::FileExists(File)) { return; }
        auto* Macros = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
        UEdGraph* Loop = nullptr;
        for (UEdGraph* G : Macros->MacroGraphs)
        {
            if (G->GetName() == TEXT("ForLoop"))
            {
                Loop = G;
            }
        }
        check(Loop);
        UPackage* Package = CreatePackage(*PackageName);
        auto* BP = FKismetEditorUtilities::CreateBlueprint(AGraphSpeedProbe::StaticClass(), Package, TEXT("BP_SpeedProbe"), BPTYPE_Normal);
        BuildGraph(BP, Loop, TEXT("BenchCall"), 1);
        BuildGraph(BP, Loop, TEXT("BenchMath"), 512);
        BuildGraph(BP, Loop, TEXT("BenchRead"), 128);
        FKismetEditorUtilities::CompileBlueprint(BP);
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        const bool Ok = BP->Status != BS_Error && UPackage::SavePackage(Package, BP, *File, Args);
        UE_LOG(LogTemp, Display, TEXT("Graph build saved=%d"), Ok);
        FPlatformMisc::RequestExitWithStatus(false, Ok ? 0 : 1);
    }

    FAutoConsoleCommand MakeCommand(TEXT("Bench.MakeSpeedBlueprint"), TEXT("Generate reference graphs once"), FConsoleCommandDelegate::CreateStatic(&MakeSpeedBlueprint));
}
#endif

