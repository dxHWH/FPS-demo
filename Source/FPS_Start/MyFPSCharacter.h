// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

#include "GameFramework/Character.h"
#include "MyFPSCharacter.generated.h"


class UInputAction;

// 增强输入回调使用的数值类型。
// 头文件只通过引用接收它，因此这里先做前置声明，
// 完整定义放到 cpp 中包含。
struct FInputActionValue;

// 这里只声明组件类型，供下面的指针属性使用。
// 完整定义在 cpp 中包含，减少头文件之间的依赖。
class USkeletalMeshComponent;
// 这里只保存武器指针和类引用，完整定义放到 cpp 中包含。
class AMyFPSWeapon;


UCLASS()
class FPS_START_API AMyFPSCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	// Sets default values for this character's properties
	AMyFPSCharacter();

protected:

	// 在 BP_Player 的 Class Defaults 中指定现有 BP_Weapon。
	// 生成蓝图子类，才能继续使用其中的模型、动画、弹药及射击配置。
	UPROPERTY(EditDefaultsOnly, Category = "Character|Equipment")
	TSubclassOf<AMyFPSWeapon> DefaultWeaponClass;

	// 本阶段沿用旧手臂上的挂点。
	// 这个名字不代表 Quantum 的 ThirdPersonMesh 上也存在同名挂点。
	UPROPERTY(EditDefaultsOnly, Category = "Character|Equipment")
	FName WeaponAttachSocketName = TEXT("R_GunSocket");

	// 当前副本上的普通蓝图通知，不是组播。
	// BP_Player 用它更新旧 WeaponRef；NewWeapon 为空时清空缓存。
	// BlueprintImplementableEvent 的函数体由蓝图实现，不在 cpp 中编写。
	UFUNCTION(BlueprintImplementableEvent, Category = "Character|Equipment")
	void OnEquippedWeaponChanged(AMyFPSWeapon* NewWeapon);

	// 独立的第三人称身体组件，后续通过 BP_Player 配置身体模型与动画。
	// 原有 ACharacter::Mesh 继续负责现有手臂、动画和武器附着。
	// VisibleAnywhere：可以查看此组件引用，不能在 Details 中替换该指针。
	// BlueprintReadOnly：蓝图可以读取引用，不能直接给该属性赋新指针。这不妨碍在组件 Details 中设置模型、动画等组件内部属性。
	// UPROPERTY 配合 TObjectPtr，让 UE 能识别和跟踪这条对象引用。
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Character|Visuals")
	TObjectPtr<USkeletalMeshComponent> ThirdPersonMesh = nullptr;

	// 移动输入动作。
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> MoveAction = nullptr;

	// 视角输入动作。
	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> LookAction = nullptr;

	// 瞄准动作的资源引用，在 BP_Player 的 Class Defaults 中指定现有 IA_Aim。
    // 此属性只保存资源，不负责注册输入上下文，也不进行网络复制。
    // 右键映射继续来自 Controller 已注册的 NewInputMappingContext。
    UPROPERTY(EditDefaultsOnly, Category = "Input")
    TObjectPtr<UInputAction> AimAction = nullptr;

    // 冲刺动作使用工程已有的 IA_Run。
    // 已有输入上下文将 IA_Run 映射到左 Shift，无需创建第二套映射。
    UPROPERTY(EditDefaultsOnly, Category = "Input")
    TObjectPtr<UInputAction> SprintAction = nullptr;

	// 普通移动速度上限，单位 cm/s。
	// EditDefaultsOnly：允许在 BP_Player 的 Class Defaults 中配置。
	// ClampMin = "0.0"：在 Details 面板中禁止输入负数。
	UPROPERTY(EditDefaultsOnly, Category = "Character|Movement",meta = (ClampMin = "0.0"))
	float WalkSpeed = 150.0f;

	// 瞄准移动速度上限。
	UPROPERTY(EditDefaultsOnly, Category = "Character|Movement",meta = (ClampMin = "0.0"))
	float AimingWalkSpeed = 50.0f;

	// 冲刺移动速度上限。
	// 这些参数由各端加载相同的蓝图默认配置，
	// 网络同步的是角色状态，不通过这些参数上传按键。
	UPROPERTY(EditDefaultsOnly, Category = "Character|Movement",meta = (ClampMin = "0.0"))
	float SprintSpeed = 500.0f;

    // C++ 调用此事件，由 BP_Player 实现动画和 FOV 更新。
    // 它是普通表现通知，不是 RPC，在当前调用它的角色副本上执行。
    // bNewAiming 在蓝图事件中显示为 New Aiming。
    // BlueprintImplementableEvent 的函数体由蓝图实现，不在 cpp 中编写。
    UFUNCTION(BlueprintImplementableEvent, Category = "Character|Aiming")
    void OnAimStateChanged(bool bNewAiming);

	// 这两个函数通过 C++ 成员函数指针绑定，不需要添加 UFUNCTION。
	// const 表示不会修改传入的输入值，& 表示通过引用接收，避免复制。
	// 处理移动动作：本工程 X 对应前后，Y 对应左右。
	void Move(const FInputActionValue& Value);
	// 处理视角动作：沿用原蓝图的水平、垂直方向约定。
	void Look(const FInputActionValue& Value);

	// 保存旧手臂 Mesh 的中立相对变换，只在 BeginPlay 读取一次。
	// 包含蓝图已有的位置和模型朝向校正，避免在代码里写死 Z=-100、Yaw=-90。
	FTransform FirstPersonMeshNeutralTransform = FTransform::Identity;

	// 普通运行时缓存标记，不是玩法状态，不需要网络复制。
	bool bFirstPersonMeshNeutralCached = false;

	// 将视角俯仰应用到旧手臂分支，各端角色实例都需要执行。
	void UpdateFirstPersonViewPitch();


	// Called when the game starts or when spawned
	virtual void BeginPlay() override;

public:	
	// Called every frame
	virtual void Tick(float DeltaTime) override;

	// Called to bind functionality to input
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

	// 控制器更新角色朝向后，立即更新手臂俯仰。
	// 没有 Controller 的远端副本仍由 Tick 刷新。
	virtual void FaceRotation( FRotator NewControlRotation, float DeltaTime = 0.0f ) override;

	// 覆盖父类接口，将本类新增的属性登记到网络复制列表。
    // const 与父类签名一致；cpp 中必须先调用 Super。
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    // 蓝图统一通过这个纯函数读取当前角色副本的瞄准玩法状态。
    // 没有执行引脚，不发起网络请求，也不会修改状态。
    UFUNCTION(BlueprintPure, Category = "Character|Aiming")
    bool IsAimingActive() const;

	// 供蓝图读取当前角色副本的冲刺状态。
	// 这是只读纯函数，不修改状态，也不发送 RPC。
	UFUNCTION(BlueprintPure, Category = "Character|Sprinting")
	bool IsSprintingActive() const;

	// 供开火等动作结束当前角色的冲刺。
    // BlueprintCallable 让蓝图可以通过带白色执行引脚的节点调用它。
    // 这是普通函数；客户端与服务器的处理方式在 cpp 中分别判断。
    UFUNCTION(BlueprintCallable, Category = "Character|Sprinting")
    void StopSprintingForAction();

	// 确保服务器上的当前角色拥有一把默认武器。
	// BlueprintAuthorityOnly 限制蓝图调用端；函数内部还会再次检查服务器权限。
	// 这是普通函数，不是 RPC，客户端调用它不会向服务器发送生成请求。
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Character|Equipment")
	void EnsureDefaultWeapon();

	// 查询当前副本保存的装备引用。
	// 只读取，不生成、不附着、不发送网络请求。
	UFUNCTION(BlueprintPure, Category = "Character|Equipment")
	AMyFPSWeapon* GetEquippedWeapon() const;

	// Weapon 使用这个普通函数提交本机开始/停止输入。
	// 角色只转交请求，不保存连射定时器或弹药。
	void SubmitWeaponFireInput(AMyFPSWeapon* Weapon, bool bPressed,uint32 BurstId, bool bRequestedIsAiming);



private:

	//########################### #region Aiming ################################
    // 角色唯一的瞄准玩法状态，默认未瞄准。
    // VisibleInstanceOnly 供实例检查，不允许编辑默认值。
    // 不开放 BlueprintReadWrite，蓝图通过上面的 getter 读取。
    // 复制更新需要通知时，由引擎调用 OnRep_Aiming。
    UPROPERTY(VisibleInstanceOnly, ReplicatedUsing = OnRep_Aiming, Category = "Character|Aiming")
    bool bAiming = false;

    // 通过 C++ 成员函数指针绑定的输入回调，不需要 UFUNCTION。
    void StartAiming();
    void StopAiming();

    // 本地输入的统一入口：先响应，再按需要发送服务器 RPC。
    void RequestAiming(bool bNewAiming);

    // 拥有此角色的客户端向服务器提交瞄准意图。
    // Reliable 用于这里低频的按下／结束请求，不在 Tick 中连续发送。
    // cpp 只实现带 _Implementation 后缀的版本。
    UFUNCTION(Server, Reliable)
    void ServerSetAiming(bool bNewAiming);

    // 网络复制系统需要通过反射找到此通知函数，因此使用 UFUNCTION。
    UFUNCTION()
    void OnRep_Aiming();

    // 统一输出状态日志，并通知 BP_Player 刷新表现。
    void RefreshAimingPresentation();
	//##############################################################################




	//########################### #region Sprinting ################################
	// 角色的冲刺玩法状态，默认关闭。
	// 服务器将这个值复制给客户端，需要通知时调用 OnRep_Sprinting。
	// 蓝图不直接修改它，而是通过原生输入和服务器请求改变状态。
	UPROPERTY(VisibleInstanceOnly, ReplicatedUsing = OnRep_Sprinting, Category = "Character|Sprinting")
	bool bSprinting = false;

	// 原生输入回调，通过成员函数指针绑定，不需要 UFUNCTION。
	void StartSprinting();
	void StopSprinting();

	// 本机输入入口：先更新本机，再按需要向服务器提交请求。
	void RequestSprinting(bool bNewSprinting);

	// 拥有者客户端向服务器提交开始／结束冲刺的请求。
	// Reliable 适合这里的按下、松开等低频事件，不在 Tick 中发送。
	UFUNCTION(Server, Reliable)
	void ServerSetSprinting(bool bNewSprinting);

	// 客户端收到冲刺状态复制后，由引擎调用。
	// UFUNCTION 让反射系统能够找到这个通知函数。
	UFUNCTION()
	void OnRep_Sprinting();

	// 更新当前副本的速度上限，并输出用于验证的状态日志。
	void RefreshSprintingState();

	// 统一选择普通、瞄准或冲刺速度。
	// 初始化和状态变化时调用，不依赖动画蓝图决定玩法速度。
	void RefreshMovementSpeed();
	//##############################################################################


	//########################### #region Equipment ################################
	// 服务器维护的唯一网络装备引用。
	// 蓝图通过 getter 读取，不直接修改这个属性。
	// Transient 表示运行时引用不写入资产；网络复制由 ReplicatedUsing 指定。
	UPROPERTY(Transient, VisibleInstanceOnly, ReplicatedUsing = OnRep_EquippedWeapon, Category = "Character|Equipment")
	TObjectPtr<AMyFPSWeapon> EquippedWeapon = nullptr;

	// 客户端收到 EquippedWeapon 的复制更新时调用。
	UFUNCTION()
	void OnRep_EquippedWeapon();

	// 服务器赋值、客户端复制、角色 BeginPlay 共用的本地刷新入口。
	void RefreshEquippedWeapon();

	// 只用于判断是否需要再次通知蓝图，不参与网络复制。
	UPROPERTY(Transient)
	TObjectPtr<AMyFPSWeapon> LastNotifiedWeapon = nullptr;

	// 表示判断是否需要通知蓝图的缓存已经初始化。
	// 区分空初始化和未初始化，避免在 BeginPlay 之前就通知蓝图空持有者。
	bool bEquipmentNotificationInitialized = false;

	// SpawnActor 内部会同步执行构造和 BeginPlay。
	// 此标记防止这些回调再次进入生成入口，产生第二把武器。
	// 表示当前角色正在生成默认武器，避免重复生成。
	bool bCreatingDefaultWeapon = false;
	//##############################################################################



	// 开始/停止与现有瞄准、冲刺 RPC 位于同一个 Character。
	// Reliable 用于按下/松开等低频变化，不逐枪发送。
	UFUNCTION(Server, Reliable)
	void ServerSetWeaponFire(AMyFPSWeapon* Weapon, bool bPressed,uint32 BurstId, bool bRequestedIsAiming);

};
