// Fill out your copyright notice in the Description page of Project Settings.


#include "MyFPSWeapon.h"
// Cast、有效性检查和角色名称读取需要完整的角色类型。
#include "MyFPSCharacter.h"
// 读取当前服务器世界及其游戏时间。
#include "Engine/World.h"
// TimerHandle 只保存句柄；设置和清除定时器需要 TimerManager 的完整接口。
#include "TimerManager.h"
// 提供 TGuardValue，在离开作用域时自动恢复防重入标记。
#include "Templates/UnrealTemplate.h"

AMyFPSWeapon::AMyFPSWeapon()
{
    // 初始化由生命周期和复制通知触发，不需要每帧轮询。
    // 后坐力 Timeline 有自己的组件 Tick，本句不关闭它。
    PrimaryActorTick.bCanEverTick = false;

    // 武器由服务器生成并复制。
    // BP_Weapon 原来已经勾选了 Replicates。
    bReplicates = true;

    // 不创建根组件或网格组件。
    // 现有组件、模型与动画配置继续由 BP_Weapon 保存。
}

void AMyFPSWeapon::BeginPlay()
{
    // 父类先完成组件 BeginPlay、蓝图 BeginPlay 和已开始标记。
    // 此后才能安全调用我们的蓝图持有者通知。
    Super::BeginPlay();

    // 服务器和客户端都执行。
    // Owner 已到则建立缓存；未到则记录空状态，等待后续复制通知。
    RefreshWeaponOwner();
}

void AMyFPSWeapon::SetOwner(AActor* NewOwner)
{
	if (GetOwner() != NewOwner)
	{
		// 在旧拥有关系仍有效时停表并通知旧拥有者，
		// 然后由原有 Super::SetOwner 真正改变 Owner。
		StopServerFire(TEXT("OwnerChanged"));

		bLocalTriggerHeld = false;
		bLocalFireRequested = false;
		LastHandledBurstId = 0;
		ActiveBurstId = 0;

		// 不清 LastAcceptedShotTime：换 Owner 也不能绕过射速。
		// 不清 LocalBurstId：避免旧回执与新输入重用相同编号。
	}

    // 由引擎维护真实 Owner、拥有关系与复制脏标记。
    // 不能只给自建的缓存赋值，否则不会建立真正的网络拥有关系。
    Super::SetOwner(NewOwner);

    // 生成早期也会进入 SetOwner。
    // 刷新函数内部会挡住尚未 BeginPlay 的情况。
    RefreshWeaponOwner();
}

void AMyFPSWeapon::OnRep_Owner()
{
    // 客户端通过属性复制收到 Owner 时，不保证经过 SetOwner override。
    // 因此必须单独接入这个复制通知。
    Super::OnRep_Owner();

    RefreshWeaponOwner();
}

AMyFPSCharacter* AMyFPSWeapon::GetWeaponHolder() const
{
    // 缓存对象已经失效时返回 nullptr，
    // 避免把正在销毁的角色继续当成可用持有者。
    return IsValid(CachedWeaponHolder.Get())
        ? CachedWeaponHolder.Get()
        : nullptr;
}

void AMyFPSWeapon::RefreshWeaponOwner()
{
    if (!HasActorBegunPlay())
    {
        // Spawn 阶段或过早到达的复制通知只保留引擎 Owner。
        // 等 BeginPlay 的 Super 返回后，再执行蓝图桥接。
        return;
    }

    // 从引擎实际接受的 Owner 读取。
    // BP_Player 继承 MyFPSCharacter，因此能转换成原生角色类型。
    AMyFPSCharacter* NewHolder = Cast<AMyFPSCharacter>(GetOwner());

    if (!IsValid(NewHolder))
    {
        // Owner 尚未到达、类型不符合或对象失效时，统一视为空。
        NewHolder = nullptr;
    }

    if (bOwnerCacheInitialized && CachedWeaponHolder.Get() == NewHolder)
    {
        // 同一个持有者重复刷新，不再通知蓝图。
        // 这里没有生成武器、附着或扣弹等额外行为。
        return;
    }


	
	// 执行端：客户端的武器副本。
    // Owner 的复制通知可能不经过 SetOwner，
    // 所以在统一刷新持有者的入口补充本机状态清理。
    //
    // 上面的同值 return 已排除“持有者没有变化”的情况。
    // bOwnerCacheInitialized 用来排除第一次建立缓存。
    if (!HasAuthority() && bOwnerCacheInitialized)
    {
        // 新的持有关系不能继承上一位持有者
        // “左键仍按着”的输入锁存，否则新的开始请求可能被拒绝。
        bLocalTriggerHeld = false;

        // 同时清除上一位持有者的本机连射预测，
        // 避免角色动作继续误判这把枪仍在射击。
        //
        // 此处不发送停止 RPC：
        // 服务器的原连射由已有 SetOwner 路径负责结束。
        bLocalFireRequested = false;
    }

    // 先保存，再通知。
    // 即使蓝图事件中再次调用刷新，也会命中上面的同值返回。
    CachedWeaponHolder = NewHolder;
    bOwnerCacheInitialized = true;

    // Ready 仅表示持有者有效，不代表装备引用、附着、动画全部就绪。
    // Authority=1 表示服务器。
    // 监听房主 NetMode=2，客户端 NetMode=3。
    // 在同一世界内比较 Owner 和 Holder，检查是否指向正确角色。
    UE_LOG(LogTemp, Log,
        TEXT("[D08_WeaponOwner] Weapon=%s Owner=%s Holder=%s Ready=%d Authority=%d NetMode=%d"),
        *GetName(),
        *GetNameSafe(GetOwner()),
        *GetNameSafe(NewHolder),
        IsValid(NewHolder) ? 1 : 0,
        HasAuthority() ? 1 : 0,
        static_cast<int32>(GetNetMode()));

    // 当前副本本地执行的蓝图事件。
    // 空值也通知，确保不会留下上一个持有者的引用。
    OnWeaponHolderChanged(NewHolder);
}



bool AMyFPSWeapon::CanAcceptShotFromBlueprint_Implementation(
    AMyFPSCharacter* Holder)
{
    // 蓝图尚未覆盖时默认拒绝，不能默认认为已经开局且弹药充足。
    return false;
}

bool AMyFPSWeapon::ExecuteShotFromBlueprint_Implementation(
    AMyFPSCharacter* Holder, bool bShotIsAiming)
{
    // 蓝图尚未覆盖时默认失败，不生成、不扣弹、不记录成功时间。
    return false;
}

AMyFPSWeapon::EServerShotResult AMyFPSWeapon::TryFireSingleShotOnServer(bool bRequestedIsAiming,double& OutRemainingCooldown)
{
    // 确保所有返回路径都有明确的输出值。
    OutRemainingCooldown = 0.0;

    if (!HasAuthority() || !HasActorBegunPlay()
        || IsActorBeingDestroyed() || bProcessingSingleShot)
    {
        return EServerShotResult::Rejected;
    }

    UWorld* World = GetWorld();
    AMyFPSCharacter* Holder = GetWeaponHolder();

    // 单发和连射都必须经过相同的持有者、装备检查。
    if (!World || !IsValid(Holder) || Holder->IsActorBeingDestroyed()
        || GetOwner() != Holder || Holder->GetEquippedWeapon() != this)
    {
        UE_LOG(LogTemp, Log,
            TEXT("[D09_Shot] RejectHolder Weapon=%s"),
            *GetName());

        return EServerShotResult::Rejected;
    }

    // 两种入口共用同一个防重入标记。
    // 蓝图回调尚未完成时，不能再次进入这一枪。
    TGuardValue<bool> ProcessingGuard(bProcessingSingleShot, true);

    const bool bWasContinuousFire = bServerFiring;
    const uint32 ThisBurstId =
        bWasContinuousFire ? ActiveBurstId : 0;

    // 保留有效持有者上的服务器结束冲刺入口。
    Holder->StopSprintingForAction();

    const double Interval = static_cast<double>(NativeFireInterval);

    if (!FMath::IsFinite(Interval) || NativeFireInterval < 0.01f)
    {
        UE_LOG(LogTemp, Warning,
            TEXT("[D09_Shot] InvalidInterval Weapon=%s Interval=%.6f"),
            *GetName(), Interval);

        return EServerShotResult::Rejected;
    }

    // 先检查玩法状态，再检查冷却。
    // 连射遇到换弹等拒绝条件时，应停止，而不是留下等待请求。
    if (!CanAcceptShotFromBlueprint(Holder))
    {
        UE_LOG(LogTemp, Log,
            TEXT("[D09_Shot] RejectState Weapon=%s"),
            *GetName());

        return EServerShotResult::StateRejected;
    }

    // 状态查询会进入蓝图。
    // 如果回调期间原连射已经结束，必须在生成子弹之前退出。
    if (bWasContinuousFire
        && (!bServerFiring || ActiveBurstId != ThisBurstId))
    {
        return EServerShotResult::Rejected;
    }

    const double Now = World->GetTimeSeconds();
    const double Gap = LastAcceptedShotTime < 0.0
        ? -1.0
        : Now - LastAcceptedShotTime;

    if (LastAcceptedShotTime >= 0.0 && Gap < Interval)
    {
        // 只返回剩余时间，由调用者决定直接结束还是继续等待。
        OutRemainingCooldown = Interval - Gap;
        return EServerShotResult::Cooldown;
    }

    // 单发请求或连射意图，都在这里固定成本枪快照。
    // 散布和动画继续使用同一个值。
    const bool bShotIsAiming = bRequestedIsAiming;

    if (!ExecuteShotFromBlueprint(Holder, bShotIsAiming))
    {
        UE_LOG(LogTemp, Log,
            TEXT("[D09_Shot] RejectExecution Weapon=%s"),
            *GetName());

        return EServerShotResult::Rejected;
    }

    // 已有蓝图桥完成：
    // 生成成功 → 扣弹 → 组播动画 → Client 后坐力 → true。
    //
    // 两种入口更新同一个时间，不各自维护一份射速。
    // 即使生成回调中结束了连射，这一枪已经成功，仍必须记录。
    LastAcceptedShotTime = Now;

    // Burst=0 表示独立单发；其他编号表示对应的连射会话。
    UE_LOG(LogTemp, Log,
        TEXT("[D09_Shot] Accepted Weapon=%s Burst=%u Time=%.6f Gap=%.6f Min=%.6f Aim=%d Authority=%d"),
        *GetName(), ThisBurstId, Now, Gap, Interval,
        bShotIsAiming ? 1 : 0, HasAuthority() ? 1 : 0);

    return EServerShotResult::Fired;
}

bool AMyFPSWeapon::RequestStartFire()
{
    // 执行端：武器持有者本机，监听房主也从这里进入。
    // 复用原生持有者缓存，不直接依赖旧蓝图角色缓存。
    AMyFPSCharacter* Holder = GetWeaponHolder();

    // 生命周期、控制权和装备关系都必须成立。
    // IsLocallyControlled 防止其他玩家的模拟副本替别人提交输入。
    if (!HasActorBegunPlay() || IsActorBeingDestroyed()
        || !IsValid(Holder) || Holder->IsActorBeingDestroyed()
        || !Holder->IsLocallyControlled()
        || GetOwner() != Holder || Holder->GetEquippedWeapon() != this)
    {
        return false;
    }

    // 同一次按住只能开始一次。
    // 即使服务器因换弹结束连射，也必须先松开，才能重新开始。
    if (bLocalTriggerHeld)
    {
        return false;
    }

    // Held 表示左键尚未松开；Requested 表示本机预测仍在连射。
    // 服务器拒绝只清 Requested，不能伪造玩家已经松手。
    bLocalTriggerHeld = true;
    bLocalFireRequested = true;

    // 每次新按下使用新编号，防止旧停止回执影响新一轮。
    // 0 留作尚未开始，整数回绕后跳过它。
    if (++LocalBurstId == 0)
    {
        ++LocalBurstId;
    }

    // 本机立即结束冲刺；服务器处理每枪时仍会独立执行该规则。
    Holder->StopSprintingForAction();

    // true 表示开始；最后一个参数是第一枪的瞄准意图。
    // 后续瞄准变化通过角色已有瞄准请求更新。
    Holder->SubmitWeaponFireInput(
        this, true, LocalBurstId, Holder->IsAimingActive());

    // 仅表示已经提交，不表示服务器成功生成了子弹。
    return true;
}

void AMyFPSWeapon::RequestStopFire()
{
    // Completed 和 Canceled 都进入这里。
    // 先保存此前是否按住，再立即解除本机输入状态。
    const bool bWasHeld = bLocalTriggerHeld;
    bLocalTriggerHeld = false;
    bLocalFireRequested = false;

    AMyFPSCharacter* Holder = GetWeaponHolder();

    // 停止比开始宽松：装备已切换时，也允许原持有者停止旧枪。
    // bWasHeld 避免重复的 Completed/Canceled 反复提交停止。
    if (bWasHeld && IsValid(Holder)
        && Holder->IsLocallyControlled()
        && !Holder->IsActorBeingDestroyed()
        && GetOwner() == Holder)
    {
        // false 表示停止；最后的 false 是未使用的瞄准占位参数，
        // 不会因此把角色改成未瞄准。
        Holder->SubmitWeaponFireInput(
            this, false, LocalBurstId, false);
    }
}

bool AMyFPSWeapon::IsFireActiveForSprint() const
{
    // 客户端用预测状态立即阻止新冲刺；服务器用权威状态检查。
    // 不使用 Held：换弹或空仓已经停枪后，左键仍按住也不应阻止冲刺。
    return HasAuthority() ? bServerFiring : bLocalFireRequested;
}


void AMyFPSWeapon::StopFireOnServer(uint32 BurstId)
{
    // 只停止编号匹配的活动会话，避免旧停止影响新一轮。
    if (HasAuthority() && bServerFiring && BurstId == ActiveBurstId)
    {
        StopServerFire(TEXT("Released"));
    }
}

void AMyFPSWeapon::UpdateFireAimOnServer(bool bRequestedIsAiming)
{
    // 角色处理瞄准变化后，更新当前武器接下来使用的意图。
    // 这里只更新活动会话，按右键不能重新启动已经停止的连射。
    if (HasAuthority() && bServerFiring)
    {
        bServerRequestedIsAiming = bRequestedIsAiming;
    }
}


void AMyFPSWeapon::StartFireOnServer(
    uint32 BurstId, bool bRequestedIsAiming)
{
    // 这是普通 C++ 函数，不会因为名字带 OnServer 自动联网。
    // Character 的服务器 RPC 调用这里；内部仍核对权限和生命周期。
    if (!HasAuthority() || !HasActorBegunPlay()
        || IsActorBeingDestroyed()
        || bProcessingSingleShot || BurstId == 0)
    {
        return;
    }

    // 重复开始不能重置计时器。
    // LastHandled 在停止时保留，所以同一轮被换弹终止后不能重启。
    if (BurstId == LastHandledBurstId)
    {
        if (!bServerFiring)
        {
            // 补发停止回执，让拥有者清理可能残留的预测状态。
            ClientFireStopped(BurstId);
        }
        return;
    }

    // 新一轮开始前清掉旧预约，始终只保留一套服务器定时器。
    StopServerFire(TEXT("NewBurst"));

    LastHandledBurstId = BurstId;
    ActiveBurstId = BurstId;
    bServerRequestedIsAiming = bRequestedIsAiming;
    bServerFiring = true;

    // Start 只说明服务器开始处理本轮，不代表第一枪已被接受。
    UE_LOG(LogTemp, Log,
        TEXT("[D09_Fire] Start Weapon=%s Burst=%u"),
        *GetName(), BurstId);

    // 第一枪立即尝试；若上一枪仍在冷却，则等待剩余时间。
    // 不清 LastAcceptedShotTime，快速点按也不能绕过射速。
    HandleServerFire();
}


void AMyFPSWeapon::StopFireForAction()
{
    // 有效换弹等服务器动作调用这个普通函数。
    // 不调用 RequestStopFire，因为动作中断不等于玩家松开左键。
    if (HasAuthority())
    {
        // 这里只终止射击，弹药转移仍由现有换弹蓝图完成。
        StopServerFire(TEXT("Action"));
    }
}

void AMyFPSWeapon::StopServerFire(const TCHAR* Reason)
{
    if (!HasAuthority())
    {
        return;
    }

    // 即使活动标记已经为 false，也先清可能残留的预约。
    // 世界退出期间可能没有 World，因此访问前先检查。
    if (GetWorld())
    {
        GetWorld()->GetTimerManager().ClearTimer(ServerFireTimer);
    }

    if (!bServerFiring)
    {
        // 已停止就不重复打印日志或发送回执。
        return;
    }

    // 先清权威状态，再通知拥有者。
    // 不清最近成功时间，也不清最近处理编号。
    bServerFiring = false;

    // Reason 区分松手、换弹、状态拒绝、Owner 改变等原因。
    // Weapon 和 Burst 用于对应同一把枪、同一次按下。
    UE_LOG(LogTemp, Log,
        TEXT("[D09_Fire] Stop Weapon=%s Burst=%u Reason=%s"),
        *GetName(), ActiveBurstId, Reason);

    // 真正的 Client RPC，由当前 Owner 链送给武器拥有者。
    ClientFireStopped(ActiveBurstId);
}

void AMyFPSWeapon::ClientFireStopped_Implementation(uint32 BurstId)
{
    // 执行端：武器拥有者客户端，或者监听房主本机。
    // 旧回执可能晚于新一次按下，只处理当前编号。
    if (BurstId == LocalBurstId)
    {
        bLocalFireRequested = false;

        // 不清 bLocalTriggerHeld：服务器停枪不等于玩家松手。
        // 保留锁存，使换弹结束后仍按住左键也不会自动续射。
    }
}

void AMyFPSWeapon::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    // 各端副本离开世界都会进入；服务器需要取消下一枪预约。
    if (GetWorld())
    {
        GetWorld()->GetTimerManager().ClearTimer(ServerFireTimer);
    }

    bServerFiring = false;
    bLocalFireRequested = false;
    bLocalTriggerHeld = false;

    // 不调用 StopServerFire：退出世界时不再发送停止回执。
    // 最后交给父类完成其余清理。
    Super::EndPlay(EndPlayReason);
}
void AMyFPSWeapon::HandleServerFire()
{
    // 执行端：服务器。
    // 第一枪由 StartFireOnServer 立即调用；
    // 后续枪由服务器定时器调用。
    //
    // 连射已经停止，或者上一枪的同步处理尚未结束时，
    // 不再进入逐枪处理，避免重复生成和扣弹。
    if (!HasAuthority() || !bServerFiring || bProcessingSingleShot)
    {
        return;
    }

    // 记录本次进入时的连射编号。
    // 下面的逐枪函数会调用蓝图，蓝图可能在执行期间停止连射。
    const uint32 ThisBurstId = ActiveBurstId;

    // 如果射速限制尚未满足，逐枪函数会通过这个参数
    // 返回距离允许下一枪还需要等待多少秒。
    double RemainingCooldown = 0.0;

    // 复用已经存在的逐枪处理，不另外写一套发射、扣弹逻辑。
    // 每次读取当前服务器保存的瞄准意图；
    // Try 内部再将它固定为这一枪的瞄准快照。
    const EServerShotResult Result = TryFireSingleShotOnServer(
        bServerRequestedIsAiming, RemainingCooldown);

    // 蓝图回调返回后，再检查原来这一轮是否仍然有效。
    // 如果已经停止，或者编号改变，就不能继续预约下一枪。
    if (!bServerFiring || ActiveBurstId != ThisBurstId)
    {
        return;
    }

    switch (Result)
    {
    case EServerShotResult::Fired:
        // 这一枪已经成功生成，并完成现有蓝图中的扣弹和表现通知。
        // 等待完整射击间隔后，再尝试下一枪。
        ScheduleServerFire(static_cast<double>(NativeFireInterval));
        break;

    case EServerShotResult::Cooldown:
        // 当前状态允许射击，只是距离上一枪太近。
        // 等待剩余冷却，不直接终止玩家正在按住的连射。
        // 下一次回调仍会重新检查实际射击间隔。
        ScheduleServerFire(RemainingCooldown);
        break;

    case EServerShotResult::StateRejected:
        // 未开局、死亡、换弹或弹药不足等状态不允许继续射击。
        // 先停止连射，避免状态恢复后自动续射。
        StopServerFire(TEXT("StateRejected"));

        // 普通蓝图事件，在服务器当前调用位置执行。
        // 蓝图进一步判断是否为空仓，并通过拥有者 Client 事件播放声音。
        // 这个事件本身不会自动广播到客户端。
        OnFireStateRejected();
        break;

    default:
        // 持有者无效、配置错误、生成失败等其他拒绝情况，
        // 同样停止当前连射，避免定时器持续重复失败。
        StopServerFire(TEXT("ShotRejected"));
        break;
    }
}

void AMyFPSWeapon::ScheduleServerFire(double DelaySeconds)
{
    // 只有服务器上的活动连射才能预约下一次处理。
    // 客户端负责提交按下/松开输入，不另建一套连射定时器。
    if (HasAuthority() && bServerFiring && GetWorld())
    {
        // 射速计算使用 double，但 SetTimer 的时间参数是 float。
        // 转换可能产生微小误差，下一次仍由 Try 严格检查射速。
        //
        // 保证延迟至少为 0.001 秒：
        // 非正数的定时器时间会清除定时器，不能用它表示立即回调。
        const float Delay = FMath::Max(
            0.001f, static_cast<float>(DelaySeconds));

        // ServerFireTimer：保存当前这一个定时器的句柄。
        // this：回调作用于当前这把武器。
        // &AMyFPSWeapon::HandleServerFire：到时间执行的成员函数。
        // Delay：等待秒数。
        // false：只触发一次，不使用循环定时器。
        //
        // 每次处理完成后再预约下一枪；
        // 重复使用同一句柄会替换原预约，不会累加多个定时器。
        GetWorld()->GetTimerManager().SetTimer(
            ServerFireTimer,
            this,
            &AMyFPSWeapon::HandleServerFire,
            Delay,
            false);
    }
}
