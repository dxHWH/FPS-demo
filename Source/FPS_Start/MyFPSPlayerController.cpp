#include "MyFPSPlayerController.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "InputMappingContext.h"
// 提供 DOREPLIFETIME，用于登记需要复制的属性。
#include "Net/UnrealNetwork.h"

void AMyFPSPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();

    // 仅在本地玩家控制器上注册按键映射集合。
    // 监听服务器房主的本地 Controller：通过。
    // 客户端自己的 Controller：通过。
    // 服务器上代表其他远端玩家的 Controller：在这里返回。
    if (!IsLocalPlayerController())
    {
        return;
    }

    // 获取这个 Controller 对应的本地玩家对象。
    // Enhanced Input 的本地玩家子系统由这个 LocalPlayer 管理。
    ULocalPlayer* LocalPlayer = GetLocalPlayer();
    //缺少本地文件或者蓝图未指定映射资源
    if (!LocalPlayer || !DefaultMappingContext)
    {
        // Get()取出 TObjectPtr 保存的资源指针。
        // GetNameSafe：可以接收空指针，方便在日志中显示缺少哪个对象。
        // *GetNameSafe(...)：GetNameSafe 返回 FString；前面的 * 取得供 %s 使用的字符指针。
        UE_LOG(LogTemp, Warning,
            TEXT("[D05_Input] Initialization skipped: LocalPlayer=%s Context=%s"),
            *GetNameSafe(LocalPlayer),
            *GetNameSafe(DefaultMappingContext.Get()));
        return;
    }

    // 取得该本地玩家的 Enhanced Input 子系统实例。
    // 它保存这个玩家当前启用的输入映射集合。
    UEnhancedInputLocalPlayerSubsystem* InputSubsystem =
        ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer);

    if (!InputSubsystem)
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[D05_Input] Enhanced Input subsystem not found."));
        return;
    }

    // 先检查同一个映射资源是否已登记。
    if (!InputSubsystem->HasMappingContext(DefaultMappingContext.Get()))
    {
        InputSubsystem->AddMappingContext(DefaultMappingContext.Get(), 0);
    }

    UE_LOG(LogTemp, Log,
        TEXT("[D05_Input] ControllerClass=%s Context=%s Registered=%d NetMode=%d"),
        *GetClass()->GetName(),
        *GetNameSafe(DefaultMappingContext.Get()),
        InputSubsystem->HasMappingContext(DefaultMappingContext.Get()) ? 1 : 0,
        static_cast<int32>(GetNetMode()));
}