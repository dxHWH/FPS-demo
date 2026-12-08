// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/TimerHandle.h"
#include "MyFPSWeapon.generated.h"

// BP_Player 的原生父类。这里只使用指针，完整定义放在 cpp。
class AMyFPSCharacter;

UCLASS()
class FPS_START_API AMyFPSWeapon : public AActor
{
	GENERATED_BODY()
	
public:	
	// Sets default values for this actor's properties
	AMyFPSWeapon();
	
	// 复用 AActor 的 Owner 接口。
    // 先由父类设置真正的拥有关系，再刷新我们自己的持有者缓存。
    // 普通函数不会因为在客户端调用，就自动变成服务器 RPC。
    virtual void SetOwner(AActor* NewOwner) override;

    // 在当前武器副本重新读取 Owner。
    // 不生成武器、不修改 Owner、不发送 RPC。
    UFUNCTION(BlueprintCallable, Category = "Weapon|Initialization")
    void RefreshWeaponOwner();

    // 只查询当前缓存，不修改状态，也不负责等待网络。
    UFUNCTION(BlueprintPure, Category = "Weapon|Initialization")
    AMyFPSCharacter* GetWeaponHolder() const;

	// 本机提交一发请求：只允许当前机器控制的有效持有者调用。
    // true 仅表示本机已提交，不表示服务器已经接受或生成子弹。
    // false 时，蓝图可以停止本地计时器，避免持续提交无效请求。
    // 本机输入包装。true 仅表示已提交，不表示服务器成功发射。
	UFUNCTION(BlueprintCallable, Category = "Weapon|Firing")
	bool RequestStartFire();

	// 正常松开、Canceled，以及蓝图中的“停止射击”统一调用它。
	UFUNCTION(BlueprintCallable, Category = "Weapon|Firing")
	void RequestStopFire();

	// 本机查询预测连射状态；服务器查询权威连射状态。
	// 角色通过它决定是否忽略新的冲刺请求。
	bool IsFireActiveForSprint() const;

	// 以下三个是普通 C++ 函数，不是 RPC。
	// 角色收到输入 RPC 后，在服务器调用这些函数。
	void StartFireOnServer(uint32 BurstId, bool bRequestedIsAiming);
	void StopFireOnServer(uint32 BurstId);
	void UpdateFireAimOnServer(bool bRequestedIsAiming);

	// 服务器已经确认可以开始换弹等动作后，主动结束连射。
	// 这是普通函数；BlueprintAuthorityOnly 不会自动发送网络请求。
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Weapon|Firing")
	void StopFireForAction();
protected:
	// Called when the game starts or when spawned
	virtual void BeginPlay() override;

	// 客户端收到继承的 Owner 属性复制后执行。
    // 父类已经声明了反射接口，这里只需要 override。
    virtual void OnRep_Owner() override;

    // 由 BP_Weapon 蓝图 实现，把原生角色接到旧 As BP Player 变量。
    // 这是当前副本上的普通通知，不是组播 RPC。
    // NewHolder 为空时，蓝图需要清空旧引用。
    UFUNCTION(BlueprintImplementableEvent, Category = "Weapon|Initialization")
    void OnWeaponHolderChanged(AMyFPSCharacter* NewHolder);

	// 服务器允许的两次成功射击之间的最短间隔，单位秒。
    // 当前沿用 0.12；服务器不会采用客户端传来的时间或射速。
    UPROPERTY(EditDefaultsOnly, Category = "Weapon|Firing",meta = (ClampMin = "0.01"))
    float NativeFireInterval = 0.12f;

    // 普通同步蓝图函数，不是 RPC；由下面的服务器入口调用。
    // BP_Weapon 读取服务器世界中的开局、生命、换弹和弹药状态。
    // 不加 BlueprintCallable，避免将它暴露为另一条普通调用入口。
	// 判断是否允许当前持有者开火，返回 true 时才允许生成子弹。
    UFUNCTION(BlueprintNativeEvent, Category = "Weapon|Firing|Bridge")
    bool CanAcceptShotFromBlueprint(AMyFPSCharacter* Holder);

    virtual bool CanAcceptShotFromBlueprint_Implementation( AMyFPSCharacter* Holder);

    // 同步完成：生成成功 -> 扣一发 -> 组播 -> Client 后坐力。
    // Holder 是已核对的持有者。
    // ShotIsAiming 是这一枪固定使用的瞄准快照。
    // 只有生成与扣弹完成，才允许返回 true。
    UFUNCTION(BlueprintNativeEvent, Category = "Weapon|Firing|Bridge")
    bool ExecuteShotFromBlueprint(AMyFPSCharacter* Holder, bool bShotIsAiming);

    virtual bool ExecuteShotFromBlueprint_Implementation(AMyFPSCharacter* Holder, bool bShotIsAiming);

	// 离开世界时清理连射定时器。
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// 普通蓝图表现通知，由服务器在状态检查失败后调用一次。
	// 蓝图判断是不是空仓，再通过 Client 事件给射手播放空仓声。
	// BlueprintImplementableEvent 不需要我们编写 _Implementation。
	UFUNCTION(BlueprintImplementableEvent, Category = "Weapon|Firing|Presentation")
	void OnFireStateRejected();

	// 独立单发入口，不接入新的连射循环。
	// true 只表示本机提交了请求，不表示服务器成功发射。
	// UFUNCTION(BlueprintCallable, Category = "Weapon|Firing")
	// bool RequestSingleShot();


private:	
	// 各端从 GetOwner 推导出来的运行时缓存。
    // Transient：不把这个运行时引用保存到资产中。
    // 不加 Replicated，避免维护两份独立到达的持有者网络状态。
    UPROPERTY(Transient, VisibleInstanceOnly, Category = "Weapon|Initialization")
    TObjectPtr<AMyFPSCharacter> CachedWeaponHolder = nullptr;

    // 区分“还没有初始化”和“已经处理过一次空持有者”。
    bool bOwnerCacheInitialized = false;

	// 客户端只提交这一枪的瞄准意图。
    // 不提交弹量、允许开火的结论或客户端时间。
    // 本步沿用逐发 Reliable 请求；连射阶段再统一开始/停止语义。
    // UFUNCTION(Server, Reliable)
    // void ServerRequestSingleShot(bool bRequestedIsAiming);

    // 只在服务器记录最近一次成功射击的世界时间。
    // -1 表示尚未成功射击；这不是 HUD 状态，不需要复制。
    double LastAcceptedShotTime = -1.0;

    // 防止同步蓝图回调还没结束，又进入同一把枪的受理入口。
    // cpp 使用作用域保护，在所有返回路径自动恢复它。
    bool bProcessingSingleShot = false;

	// 普通 C++ 枚举，用来告诉调用者这一枪的处理结果。
	// 不暴露给蓝图，不需要 UENUM，也不需要复制。
	enum class EServerShotResult : uint8
	{
		Fired,          // 成功生成并扣弹。
		Cooldown,       // 状态允许，但最短射击间隔还没到。
		StateRejected,  // 开局、生命、换弹或弹药检查未通过。
		Rejected        // 持有者、配置、重入或生成等其他失败。
	};

	// 服务器连射调度逐枪调用的普通函数，不是 RPC。
	// 每次只处理一枪，不自行设置下一枪的定时器。
	// 返回 Cooldown 时，OutRemainingCooldown 表示还需等待的服务器时间。
	EServerShotResult TryFireSingleShotOnServer(bool bRequestedIsAiming,double& OutRemainingCooldown);

	// 服务器只保留一个连射定时器。
	// 每次回调最多成功发射一枪，然后安排下一次。
	FTimerHandle ServerFireTimer;

	// 服务器连射定时器的回调函数。
	void HandleServerFire();
	// 服务器连射定时器的回调函数。
	void ScheduleServerFire(double DelaySeconds);
	// 服务器连射定时器的回调函数。
	void StopServerFire(const TCHAR* Reason);

	// 服务器通知武器拥有者结束本机预测连射。
	// 编号用于防止旧回执影响新一轮按下。
	UFUNCTION(Client, Reliable)
	void ClientFireStopped(uint32 BurstId);

	// 本机输入状态。
	// Held 表示左键尚未松开；Requested 表示本机预测连射仍在进行。
	bool bLocalTriggerHeld = false;
	bool bLocalFireRequested = false;
	uint32 LocalBurstId = 0;

	// 服务器连射状态，不是另一份弹药或角色瞄准玩法状态。
	bool bServerFiring = false;
	bool bServerRequestedIsAiming = false;
	uint32 ActiveBurstId = 0;
	uint32 LastHandledBurstId = 0;

};
