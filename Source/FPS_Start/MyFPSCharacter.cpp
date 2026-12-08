// Fill out your copyright notice in the Description page of Project Settings.
#include "MyFPSCharacter.h"

// 增强输入组件：提供 BindAction，用于绑定动作和 C++ 回调。
#include "EnhancedInputComponent.h"
// 输入动作资源的完整类型，供检查资源和输出名称使用。
#include "InputAction.h"
// 输入回调的数值类型，支持 bool、Axis1D、Axis2D 等输入值。
#include "InputActionValue.h"
// 根据仅含 Yaw 的旋转，计算水平前方和右方单位向量。
#include "Math/RotationMatrix.h"

// 胶囊组件的完整类型。
// SetupAttachment 接收父组件时，需要知道胶囊也是一种场景组件。
#include "Components/CapsuleComponent.h"
// 骨骼网格组件的完整类型，用于创建组件和调用其设置函数。
#include "Components/SkeletalMeshComponent.h"
// 提供 DOREPLIFETIME 宏的定义。
// GetLifetimeReplicatedProps 使用它登记 bAiming，
// 使服务器上的该属性能够复制到相关客户端。
#include "Net/UnrealNetwork.h"
// 后面的代码需要访问 CharacterMovement 的 MaxWalkSpeed，
// 因此必须包含该组件的完整类型定义。
#include "GameFramework/CharacterMovementComponent.h"

// 原生武器完整类型，用于生成、查询 Owner 和附着。
#include "MyFPSWeapon.h"

// UWorld::SpawnActor 和生成参数。
#include "Engine/World.h"

// 查询武器根组件的注册状态、父组件和挂点。
#include "Components/SceneComponent.h"

// TGuardValue：进入作用域设置标记，离开时自动恢复。
#include "Templates/UnrealTemplate.h"

// Sets default values
AMyFPSCharacter::AMyFPSCharacter()
{
    // BP_Player 的 Tick 仍在更新速度和 MouseX / MouseY 等数据。
    // 这些逻辑尚未迁移，因此继续允许角色 Tick。
    PrimaryActorTick.bCanEverTick = true;

    // 在构造期间创建默认子对象，固定名称用于标识这个继承组件。
    // 各端的角色实例都会拥有它，无需通过 RPC 再创建一次。
    ThirdPersonMesh = CreateDefaultSubobject<USkeletalMeshComponent>(
        TEXT("ThirdPersonMesh"));

    // 将身体组件直接挂在胶囊下，与原有手臂 Mesh 并列。
    // 它随角色整体移动，避免额外继承相机或手臂的局部变换。
    ThirdPersonMesh->SetupAttachment(GetCapsuleComponent());

    // 本阶段只预留显示组件，不参与射线、物理碰撞或重叠事件。
    // 现有角色的碰撞与命中处理继续由原先的组件负责。
    ThirdPersonMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    ThirdPersonMesh->SetGenerateOverlapEvents(false);

    // 当前视角属于这个角色时，隐藏它的第三人称身体。
    // 各端根据自己的视角应用此规则，不需要判断 HasAuthority。
    ThirdPersonMesh->SetOwnerNoSee(true);

    // 不限制为“仅拥有者可见”，允许其他玩家视角显示这个身体。
    // 目前没有指定模型，所以暂时不会实际显示出完整身体。
    ThirdPersonMesh->SetOnlyOwnerSee(false);
}

// Called when the game starts or when spawned
void AMyFPSCharacter::BeginPlay()
{
	Super::BeginPlay();

    // 只在本地控制的角色上缓存旧手臂 Mesh 的初始变换。
    if (USkeletalMeshComponent* ArmsMesh = GetMesh())
    {
        // GetMesh() 是旧手臂；ThirdPersonMesh 才是新身体。
        // 只缓存一次，后续始终从中立配置计算，避免累计旋转。
        FirstPersonMeshNeutralTransform = ArmsMesh->GetRelativeTransform();
        bFirstPersonMeshNeutralCached = true;

        UpdateFirstPersonViewPitch();
    }

    // 根据当前状态初始化速度上限。
    // 移动速度不应依赖手臂组件是否有效。
    RefreshMovementSpeed();

    // 此时 Super 已完成蓝图 BeginPlay，角色已进入可处理装备的阶段。
    // 只有服务器会生成；客户端会在函数内部直接返回。
    EnsureDefaultWeapon();

    // 客户端 OnRep 如果早于角色 BeginPlay，会先安全返回。
    // 这里重新处理已经到达的引用，不需要 Delay 或逐帧检查。
    RefreshEquippedWeapon();
}

// Called every frame
void AMyFPSCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

    // 远端副本也要更新，不能限制为只在本地控制者或服务器执行。
    UpdateFirstPersonViewPitch();
}

void AMyFPSCharacter::FaceRotation(FRotator NewControlRotation, float DeltaTime)
{
    // 需要再BP_Player中取消勾选集成pitch; 关闭角色继承 Pitch 后，父类继续处理左右转向。
    Super::FaceRotation(NewControlRotation, DeltaTime);

    // 控制朝向变化时立即刷新手臂，避免只等待下一次角色 Tick。
    UpdateFirstPersonViewPitch();
}


void AMyFPSCharacter::UpdateFirstPersonViewPitch()
{
    USkeletalMeshComponent* ArmsMesh = GetMesh();

    if (!ArmsMesh || !bFirstPersonMeshNeutralCached
        || bUseControllerRotationPitch || ArmsMesh->IsSimulatingPhysics())
    {
        // 未初始化时不能读取缓存；物理模拟时不覆盖组件姿态。
        // 若蓝图还没关闭角色 Pitch，暂不再叠加一次手臂 Pitch。
        return;
    }

    // 本地玩家和服务器实例有 Controller，读取原来的控制朝向。
    // 远端副本没有 Controller 时，使用引擎已有的视角俯仰复制。
    // 不新增 RPC，也不获取 PlayerController(0)，避免读到别人的视角。
    const FRotator ViewRotation = GetController()
        ? GetControlRotation()
        : GetBaseAimRotation();

    // 复制角度可能在 0~360 范围，规范到 -180~180。
    const double ViewPitch = FRotator::NormalizeAxis(ViewRotation.Pitch);
    const FQuat PitchRotation = FRotator(ViewPitch, 0.0, 0.0).Quaternion();

    // 计算新的手臂组件原点。 位置也要绕原中心旋转，才能保留手臂及其下方相机分支的关系。
    const FVector NewBaseLocation = PitchRotation.RotateVector(FirstPersonMeshNeutralTransform.GetLocation());

    // 四元数乘法右边先执行：
    // 先应用模型原有的中立旋转，再应用角色局部俯仰。
    // 手臂新朝向 = 当前视角俯仰 × 手臂原始朝向
    const FQuat NewBaseRotation = (PitchRotation * FirstPersonMeshNeutralTransform.GetRotation()).GetNormalized();

    // 当前主 Mesh 可能已经带有 CharacterMovement 的网络平滑偏移。
    // 先分离旧基准，保留这部分额外的位置和旋转。
    const FTransform CurrentTransform = ArmsMesh->GetRelativeTransform();

    const FVector SmoothingLocationOffset =
        CurrentTransform.GetLocation() - GetBaseTranslationOffset();

    const FQuat SmoothingRotationOffset =
        CurrentTransform.GetRotation()
        * GetBaseRotationOffset().Inverse();

    // 更新网络平滑使用的目标基准，避免后续仍按旧中立姿态处理。
    CacheInitialMeshOffset(NewBaseLocation, NewBaseRotation.Rotator());

    // 将保留下来的平滑偏移加回新基准。
    // 这里只修改旧手臂 Mesh，全身身体分支不会收到这次俯仰。
    ArmsMesh->SetRelativeLocationAndRotation(
        SmoothingLocationOffset + NewBaseLocation,
        (SmoothingRotationOffset * NewBaseRotation).GetNormalized());
}

void AMyFPSCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
    // 保留父类的输入初始化。
    Super::SetupPlayerInputComponent(PlayerInputComponent);

    // 把通用输入组件转换成增强输入组件。
    // 后者才提供这里使用的增强输入 BindAction 接口。
    UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent);

    // 类型不符合要求时输出错误，避免继续调用空指针。
    if (!EnhancedInput)
    {
        UE_LOG(LogTemp, Error,
            TEXT("[D05_Input] Character requires EnhancedInputComponent."));
        return;
    }

    // 这两个引用来自 BP_Player 的 Class Defaults。
    // 缺少任何一个动作时先明确报错，
    // 避免把配置不完整误判成绑定成功。
    if (!MoveAction || !LookAction)
    {
        UE_LOG(LogTemp, Error,TEXT("[D05_Input] Missing actions: Move=%s Look=%s"),
            *GetNameSafe(MoveAction.Get()),
            *GetNameSafe(LookAction.Get()));
        return;
    }

    // BindAction 的参数依次是：
    // 1. 动作资源。
    // 2. 触发阶段。
    // 3. 接收回调的对象。
    // 4. 要执行的 C++ 成员函数地址。
    // Triggered 与原蓝图使用的 Triggered 引脚一致。
    // this 表示当前角色实例，输入将交给这个角色处理。
    EnhancedInput->BindAction( MoveAction.Get(), ETriggerEvent::Triggered, this, &AMyFPSCharacter::Move);
    EnhancedInput->BindAction( LookAction.Get(), ETriggerEvent::Triggered, this, &AMyFPSCharacter::Look);

    // 只在绑定完成时记录日志，
    // 不在每次移动和鼠标输入时不断刷日志。
    UE_LOG(LogTemp, Log,
        TEXT("[D05_Input] NativeMoveLookBound Character=%s NetMode=%d"),
        *GetName(), static_cast<int32>(GetNetMode()));


    // 这个资源来自 BP_Player 的类默认配置。
    // 此处位于 Move／Look 绑定之后，缺少 AimAction 不会撤销已有绑定。
    if (!AimAction)
    {
        UE_LOG(LogTemp, Error,
            TEXT("[D06_Aim] Missing AimAction Character=%s"), *GetName());
        return;
    }

    // 参数依次是：动作资源、触发阶段、接收对象、成员函数地址。
    // 当前 IA_Aim 沿用原蓝图的 Started 语义，右键开始时进入瞄准。
    EnhancedInput->BindAction(AimAction.Get(), ETriggerEvent::Started, this, &AMyFPSCharacter::StartAiming);
    // 正常结束和触发取消都退出瞄准，保留原来的两个结束分支。
    EnhancedInput->BindAction(AimAction.Get(), ETriggerEvent::Completed, this, &AMyFPSCharacter::StopAiming);
    EnhancedInput->BindAction(AimAction.Get(), ETriggerEvent::Canceled, this, &AMyFPSCharacter::StopAiming);

    // 只在完成绑定时记录。
    // Action 用于确认实际配置了 IA_Aim；NetMode 区分房主与客户端世界。
    UE_LOG(LogTemp, Log,
        TEXT("[D06_Aim] NativeAimBound Character=%s Action=%s NetMode=%d"),
        *GetName(), *GetNameSafe(AimAction.Get()),
        static_cast<int32>(GetNetMode()));
    
    // SprintAction 来自 BP_Player 的 Class Defaults。
    // 缺少资源时记录错误；此前已经完成的移动、视角和瞄准绑定继续保留。
    if (!SprintAction)
    {
        UE_LOG(LogTemp, Error,
            TEXT("[D06_Sprint] Missing SprintAction Character=%s"),
            *GetName());
        return;
    }
    // IA_Run 当前是没有额外触发条件的布尔动作。
    // Started：开始按下左 Shift，进入冲刺。
    EnhancedInput->BindAction(SprintAction.Get(),ETriggerEvent::Started,this,&AMyFPSCharacter::StartSprinting);
    // Completed：正常松开左 Shift，结束冲刺。
    EnhancedInput->BindAction(SprintAction.Get(),ETriggerEvent::Completed, this,&AMyFPSCharacter::StopSprinting);
    // Canceled：输入动作被取消，也使用同一个结束出口。
    EnhancedInput->BindAction(SprintAction.Get(),ETriggerEvent::Canceled,this,&AMyFPSCharacter::StopSprinting);

    // Action 应为 IA_Run；当前 PIE 中 NetMode=2 是房主，3 是客户端。
    UE_LOG(LogTemp, Log,
        TEXT("[D06_Sprint] NativeSprintBound Character=%s Action=%s NetMode=%d"),
        *GetName(),
        *GetNameSafe(SprintAction.Get()),
        static_cast<int32>(GetNetMode()));
}

void AMyFPSCharacter::Move(const FInputActionValue& Value)
{
    // 输入回调服务于本机控制的角色。
    // 没有控制器时，也不能按控制器朝向计算移动方向。
    // 这里不能用 HasAuthority 限制，
    // 否则远端客户端会失去自己的本地输入响应。
    if (!GetController() || !IsLocallyControlled())
    {
        return;
    }

    // IA_Move 已配置为 Axis2D，因此按 FVector2D 读取。
    // 保留当前工程的约定：X = 前后，Y = 左右。
    const FVector2D Axis = Value.Get<FVector2D>();

    // 获取控制器朝向，但移动方向只使用 Yaw。
    // FRotator 的参数顺序是 Pitch、Yaw、Roll。
    // 将 Pitch 和 Roll 设为 0，避免抬头、低头影响移动方向的高度。
    const FRotator ControlRotation = GetControlRotation();
    const FRotator YawRotation(0.0f, ControlRotation.Yaw, 0.0f);

    // 旋转后的 X 轴是前方，旋转后的 Y 轴是右方。
    // GetUnitAxis 返回对应方向的单位向量。
    const FVector Forward = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
    const FVector Right = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

    // 提交移动方向和输入强度。
    // 正值沿该方向移动，负值沿相反方向移动。
    // 实际移动仍由 CharacterMovement 处理，
    // 沿用已有的速度设置和网络移动同步。
    AddMovementInput(Forward, Axis.X);
    AddMovementInput(Right, Axis.Y);
}

void AMyFPSCharacter::Look(const FInputActionValue& Value)
{
    // 本地判断，各段自己的角色，客户端处理自己的角色。
    if (!IsLocallyControlled())
    {
        return;
    }

    // IA_Look 同样是 Axis2D，读取本次视角输入的两个分量。
    const FVector2D Axis = Value.Get<FVector2D>();

    // 保留原蓝图的计算方式：
    // 水平视角使用 X；垂直视角使用 Y 乘以 -1。
    // 当前鼠标输入沿用原来的数值处理，
    // 不额外乘 DeltaSeconds，以免改变现有灵敏度。
    AddControllerYawInput(Axis.X);
    AddControllerPitchInput(-Axis.Y);
}

void AMyFPSCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    // 保留 ACharacter 原有复制项，再添加本类状态。
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);

    // 复制方向是服务器到相关客户端。
    // 客户端本地赋值不会通过此宏上传，上传由 Server RPC 完成。
    DOREPLIFETIME(AMyFPSCharacter, bAiming);

    // 增加冲刺状态复制：服务器将状态发送给相关客户端。
    // 客户端输入上传仍由 ServerSetSprinting 完成。
    DOREPLIFETIME(AMyFPSCharacter, bSprinting);

    // 复制装备引用：服务器将当前装备发送给相关客户端。
    // 其他玩家也需要知道当前角色装备了哪把枪，
    // 因此不限制为只复制给拥有者。
    DOREPLIFETIME(AMyFPSCharacter, EquippedWeapon);
}

bool AMyFPSCharacter::IsAimingActive() const
{
    // 返回调用目标自身的状态。
    // 武器调用时，Target 必须是它原有的 As BP Player 引用。
    return bAiming;
}

void AMyFPSCharacter::StartAiming()
{
    // 本地 Started 回调请求进入瞄准。
    RequestAiming(true);
}

void AMyFPSCharacter::StopAiming()
{
    // 本地 Completed／Canceled 回调请求退出瞄准。
    RequestAiming(false);
}

void AMyFPSCharacter::RequestAiming(bool bNewAiming)
{
    // 本地输入入口只处理当前机器控制的角色。
    // 不能改成 HasAuthority，否则普通客户端无法立即响应自己的输入。
    if (!IsLocallyControlled())
    {
        return;
    }

    // 先改变本机瞄准状态。
    bAiming = bNewAiming;

    // 已确认的规则：进入瞄准时，立即结束冲刺。
    // 退出瞄准时不会自动恢复冲刺，需要重新按下 Shift。
    if (bAiming)
    {
        bSprinting = false;
    }

    // C++ 直接赋值不会自动调用 OnRep，
    // 因此本机要主动刷新速度、动画和 FOV。
    RefreshAimingPresentation();

    // 监听房主本地输入已经在服务器，直接更新当前连射意图。
    // 普通客户端继续走下面已有的 ServerSetAiming。
    if (HasAuthority())
    {
        if (AMyFPSWeapon* Weapon = GetEquippedWeapon())
        {
            Weapon->UpdateFireAimOnServer(bAiming);
        }
    }

    // 拥有者客户端把瞄准请求交给服务器。
    // 房主本地角色已经是服务器，不需要再发送一次 RPC。
    if (!HasAuthority())
    {
        ServerSetAiming(bNewAiming);
    }
}

void AMyFPSCharacter::ServerSetAiming_Implementation(bool bNewAiming)
{
    // 此函数在服务器执行，修改服务器上的角色副本。
    // 服务器上的远端角色不是本地控制角色，
    // 所以不能转而调用带 IsLocallyControlled 判断的 RequestAiming。
    bAiming = bNewAiming;

    // 服务器也执行同一规则，保证权威端不会继续保留冲刺状态。
    if (bAiming)
    {
        bSprinting = false;
    }

    // 服务器上的 C++ 赋值不会自动触发 OnRep，
    // 因此这里显式刷新速度和房主世界中的动画表现。
    RefreshAimingPresentation();

    // 连射中按下/松开右键，后续枪使用新的意图。
    // 这里只更新活动会话，不能重新开始已停止的射击。
    if (AMyFPSWeapon* Weapon = GetEquippedWeapon())
    {
        Weapon->UpdateFireAimOnServer(bAiming);
    }
}

void AMyFPSCharacter::OnRep_Aiming()
{
    // 客户端收到需要通知的复制更新时，bAiming 已经由引擎更新。
    // 这里只更新表现，不再次发送服务器 RPC。
    RefreshAimingPresentation();
}

bool AMyFPSCharacter::IsSprintingActive() const
{
    // 返回当前调用目标自己的冲刺状态。
    // 蓝图通过此函数读取，不能直接写 bSprinting。
    return bSprinting;
}

void AMyFPSCharacter::StartSprinting()
{
    RequestSprinting(true);
}

void AMyFPSCharacter::StopSprinting()
{
    // 正常松开和动作取消都经过这里，统一请求结束冲刺。
    RequestSprinting(false);
}

void AMyFPSCharacter::RequestSprinting(bool bNewSprinting)
{
    // 输入只处理当前机器控制的角色。
    // 服务器处理远端玩家请求时，使用下面的 RPC 实现。
    if (!IsLocallyControlled())
    {
        return;
    }

    // 瞄准优先：正在瞄准时忽略这次开始冲刺请求。
    // 这里只拦截 true，结束冲刺的 false 请求仍然允许执行。
    if (bNewSprinting && bAiming)
    {
        UE_LOG(LogTemp, Log,
            TEXT("[D06_Sprint] IgnoredWhileAiming Character=%s NetMode=%d"),
            *GetName(),
            static_cast<int32>(GetNetMode()));
        return;
    }

    // 本机立即执行射击优先，避免等下一枪才结束短暂冲刺。
    // 只拦截新开始冲刺，false 请求始终允许结束冲刺。
    AMyFPSWeapon* Weapon = GetEquippedWeapon();

    if (bNewSprinting && Weapon && Weapon->IsFireActiveForSprint())
    {
        UE_LOG(LogTemp, Log,
            TEXT("[D09_Fire] SprintIgnored Character=%s Authority=%d"),
            *GetName(), HasAuthority() ? 1 : 0);

        return;
    }

    // 先在本机响应，不等待服务器往返。
    // C++ 赋值不会自动执行 OnRep，需要主动刷新速度。
    bSprinting = bNewSprinting;
    RefreshSprintingState();

    // 普通客户端向服务器提交请求。
    // 房主自己的角色已经具有服务器权限，上面的赋值直接生效。
    if (!HasAuthority())
    {
        ServerSetSprinting(bNewSprinting);
    }
}

void AMyFPSCharacter::ServerSetSprinting_Implementation(bool bNewSprinting)
{
    // 服务器独立检查，从武器读取状态，不在角色里再维护一份连射状态。
    AMyFPSWeapon* Weapon = GetEquippedWeapon();
    const bool bFireBlocksSprint = Weapon && Weapon->IsFireActiveForSprint();
    // 服务器独立执行瞄准优先规则。
    // 请求结束时一定为 false；
    // 请求开始时，只有服务器当前未瞄准才允许进入冲刺。
    // 未瞄准、未连射时才允许新开始；false 始终可以结束冲刺。
    bSprinting = bNewSprinting && !bAiming && !bFireBlocksSprint;

    // 服务器 C++ 赋值不会自动触发 OnRep，
    // 因此立即更新服务器这份角色的速度上限。
    RefreshSprintingState();
}

void AMyFPSCharacter::OnRep_Sprinting()
{
    // 客户端执行到这里时，bSprinting 已经收到复制更新。
    // 只刷新当前副本，不在复制通知里再次发送服务器请求。
    RefreshSprintingState();
}

void AMyFPSCharacter::RefreshSprintingState()
{
    // 先根据当前瞄准／冲刺状态计算速度上限。
    RefreshMovementSpeed();

    const UCharacterMovementComponent* Movement = GetCharacterMovement();

    // 日志只在输入、服务器处理或复制通知时输出，不逐帧打印。
    // %d 接收状态的 0／1 或 NetMode；
    // %.1f 将速度上限显示到小数点后一位。
    UE_LOG(LogTemp, Log,
        TEXT("[D06_Sprint] State Character=%s Sprinting=%d Aiming=%d Authority=%d Local=%d NetMode=%d MaxWalkSpeed=%.1f"),
        *GetName(),
        bSprinting ? 1 : 0,
        bAiming ? 1 : 0,
        HasAuthority() ? 1 : 0,
        IsLocallyControlled() ? 1 : 0,
        static_cast<int32>(GetNetMode()),
        Movement ? Movement->MaxWalkSpeed : 0.0f);
}

void AMyFPSCharacter::RefreshMovementSpeed()
{
    UCharacterMovementComponent* Movement = GetCharacterMovement();

    // 正常 Character 自带此组件。
    // 如果组件暂时不可用，直接返回，避免访问空指针。
    if (!Movement)
    {
        return;
    }

    // 按已经确认的规则依次判断：
    // 1. 瞄准时使用瞄准速度；
    // 2. 未瞄准但正在冲刺时使用冲刺速度；
    // 3. 其他情况使用普通速度。
    const float TargetSpeed = bAiming ? AimingWalkSpeed : (bSprinting ? SprintSpeed : WalkSpeed);

    // 这里只设置允许达到的速度上限。
    // 实际加速、制动和位移由 CharacterMovement 处理。
    Movement->MaxWalkSpeed = TargetSpeed;
}


void AMyFPSCharacter::RefreshAimingPresentation()
{
    // 本机输入、服务器赋值和客户端 OnRep 都会经过这里。
    // 先更新速度，使移动规则不依赖动画引用是否有效。
    RefreshMovementSpeed();

    const UCharacterMovementComponent* Movement = GetCharacterMovement();

    // Aiming／Sprinting：分别表示瞄准和冲刺状态，0 为关闭，1 为开启。
    // Authority：当前副本是否在服务器。
    // Local：当前副本是否由这台机器控制。
    // NetMode：当前测试中，2 为房主世界，3 为客户端世界。
    // MaxWalkSpeed：当前速度上限，不是实际 Velocity。
    UE_LOG(LogTemp, Log,
        TEXT("[D06_Aim] State Character=%s Aiming=%d Authority=%d Local=%d NetMode=%d Sprinting=%d MaxWalkSpeed=%.1f"),
        *GetName(),
        bAiming ? 1 : 0,
        HasAuthority() ? 1 : 0,
        IsLocallyControlled() ? 1 : 0,
        static_cast<int32>(GetNetMode()),
        bSprinting ? 1 : 0,
        Movement ? Movement->MaxWalkSpeed : 0.0f);

    // 保留已经接好的蓝图事件。
    // BP_Player 继续通过 Sequence 更新动画和本地 FOV。
    OnAimStateChanged(bAiming);
}

void AMyFPSCharacter::StopSprintingForAction()
{
    // 优先处理服务器。
    // 既包括房主自己的角色，也包括服务器上的远端玩家角色。
    if (HasAuthority())
    {
        // 停止冲刺的角色 RPC 可能已经先到达服务器。
        // 只有仍在冲刺时才需要改变状态、刷新速度。
        if (bSprinting)
        {
            bSprinting = false;

            // C++ 赋值不会自动执行 OnRep。 但是服务器上执行，会在之后，会同步复制到各个客户端触发客户端上的 OnRep_Sprinting。
            // 服务器立即更新速度，客户端随后通过已有属性复制收到状态。
            RefreshSprintingState();
        }

        // 服务器处理结束，不再进入下面的本地输入路径。
        return;
    }

    // 普通客户端只处理自己控制的角色。
    // 其他玩家的模拟副本等待服务器复制，不自行修改玩法状态。
    if (IsLocallyControlled())
    {
        // 复用已有函数：
        // 先结束本机冲刺并刷新速度，再发送 ServerSetSprinting(false)。
        // 即使本机已经是 false，也提交本次结束意图，
        // 因为本机状态不能证明服务器此刻也已经是 false。
        RequestSprinting(false);
    }
}

AMyFPSWeapon* AMyFPSCharacter::GetEquippedWeapon() const
{
    // 正在销毁或已经失效的武器，不再作为可用装备返回。
    return IsValid(EquippedWeapon.Get()) ? EquippedWeapon.Get() : nullptr;
}

void AMyFPSCharacter::EnsureDefaultWeapon()
{
    // 只有服务器负责生成。
    // 如果角色自己的 BeginPlay 尚未完成，也不提前执行装备初始化。
    if (!HasAuthority() || !HasActorBegunPlay() || IsActorBeingDestroyed())
    {
        return;
    }

    if (IsValid(EquippedWeapon.Get()))
    {
        // 重复调用时复用同一把枪，不再 SpawnActor。
        UE_LOG(LogTemp, Log,
            TEXT("[D08_Equip] Reuse Character=%s Weapon=%s"),
            *GetName(), *GetNameSafe(EquippedWeapon.Get()));

        RefreshEquippedWeapon();
        return;
    }

    if (bCreatingDefaultWeapon)
    {
        // SpawnActor 内部可能同步触发其他回调。
        // 生成还没返回时，不能再次进入生成流程。
        return;
    }

    UWorld* World = GetWorld();
    if (!World || !DefaultWeaponClass)
    {
        UE_LOG(LogTemp, Error,
            TEXT("[D08_Equip] MissingWorldOrClass Character=%s Class=%s"),
            *GetName(), *GetNameSafe(DefaultWeaponClass.Get()));
        return;
    }

    // 从这里开始，生成中标记为 true。
    // 无论成功还是提前 return，离开作用域时都会自动恢复原值。
    TGuardValue<bool> CreatingGuard(bCreatingDefaultWeapon, true);

    FActorSpawnParameters Params;

    // 在武器生成过程中就建立 Owner，
    // 继续使用 D08-01 已完成的持有者初始化。
    Params.Owner = this;

    // 与原蓝图生成节点保持一致。
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Params.TransformScaleMethod = ESpawnActorScaleMethod::MultiplyWithRoot;

    // 武器的 Instigator 保持原节点的默认空值。
    // 子弹自己的 Owner/Instigator 仍由现有射击链设置。
    AMyFPSWeapon* NewWeapon = World->SpawnActor<AMyFPSWeapon>(  DefaultWeaponClass.Get(), GetActorTransform(), Params);

    if (!IsValid(NewWeapon))
    {
        UE_LOG(LogTemp, Error,
            TEXT("[D08_Equip] SpawnFailed Character=%s"), *GetName());
        return;
    }

    // 先保存权威装备引用，再进行本地缓存和附着处理。
    EquippedWeapon = NewWeapon;

    UE_LOG(LogTemp, Log,
        TEXT("[D08_Equip] Spawned Character=%s Weapon=%s Owner=%s"),
        *GetName(), *GetNameSafe(NewWeapon),
        *GetNameSafe(NewWeapon->GetOwner()));

    // C++ 服务器赋值不会自动调用本类 OnRep。
    // 因此服务器立即刷新，客户端稍后通过属性复制刷新。
    RefreshEquippedWeapon();
}

void AMyFPSCharacter::OnRep_EquippedWeapon()
{
    // 在收到复制的客户端角色副本上执行。
    // 不生成武器、不发送 RPC，也不重新设置 Owner。
    RefreshEquippedWeapon();
}

void AMyFPSCharacter::RefreshEquippedWeapon()
{
    if (!HasActorBegunPlay())
    {
        // OnRep 可能早于角色 BeginPlay。
        // 角色 BeginPlay 末尾会再次调用本函数。
        return;
    }

    AMyFPSWeapon* CurrentWeapon = GetEquippedWeapon();

    if (!bEquipmentNotificationInitialized
        || LastNotifiedWeapon.Get() != CurrentWeapon)
    {
        // 先保存通知状态，再进入蓝图。
        // 即使蓝图回调再次刷新，也不会重复通知同一个引用。
        LastNotifiedWeapon = CurrentWeapon;
        bEquipmentNotificationInitialized = true;

        // 空值也通知，避免旧 WeaponRef 残留。
        OnEquippedWeaponChanged(CurrentWeapon);

        UE_LOG(LogTemp, Log,
            TEXT("[D08_Equip] Reference Character=%s Weapon=%s Authority=%d NetMode=%d"),
            *GetName(), *GetNameSafe(CurrentWeapon),
            HasAuthority() ? 1 : 0,
            static_cast<int32>(GetNetMode()));
    }

    if (!IsValid(CurrentWeapon))
    {
        // 引用未到时安全结束。
        // 后续真正收到引用，由 OnRep 再次进入。
        return;
    }

    // GetMesh 是现有手臂，暂不切换到 ThirdPersonMesh。
    USkeletalMeshComponent* ArmsMesh = GetMesh();
    USceneComponent* WeaponRoot = CurrentWeapon->GetRootComponent();

    if (!IsValid(ArmsMesh) || !IsValid(WeaponRoot)
        || !ArmsMesh->IsRegistered() || !WeaponRoot->IsRegistered())
    {
        // 当前同步生成的 BP_Weapon 应已具备注册的根组件。
        // 出现这条日志应检查组件配置，不用 Delay 掩盖异常。
        UE_LOG(LogTemp, Error,
            TEXT("[D08_Equip] ComponentsNotReady Character=%s Weapon=%s"),
            *GetName(), *GetNameSafe(CurrentWeapon));
        return;
    }

    if (!ArmsMesh->DoesSocketExist(WeaponAttachSocketName))
    {
        // 缺少挂点时明确报告，避免静默挂到组件原点，
        // 导致枪的位置和后续枪口生成位置一起错误。
        UE_LOG(LogTemp, Error,
            TEXT("[D08_Equip] MissingSocket Character=%s Socket=%s"),
            *GetName(), *WeaponAttachSocketName.ToString());
        return;
    }

    // 通知去重与附着去重分别处理。
    // 即使武器指针没有变化，也检查真实父组件和挂点。
    if (WeaponRoot->GetAttachParent() == ArmsMesh
        && WeaponRoot->GetAttachSocketName() == WeaponAttachSocketName)
    {
        return;
    }

    // 完整保留旧 AttachWeaponVisuals 的规则：
    // 位置、旋转、缩放全部 SnapToTarget，Weld=true。
    const FAttachmentTransformRules Rules(
        EAttachmentRule::SnapToTarget,
        EAttachmentRule::SnapToTarget,
        EAttachmentRule::SnapToTarget,
        true);

    const bool bAttached = CurrentWeapon->AttachToComponent(
        ArmsMesh, Rules, WeaponAttachSocketName);

    UE_LOG(LogTemp, Log,
        TEXT("[D08_Equip] Attach Character=%s Weapon=%s Parent=%s Socket=%s Success=%d Authority=%d NetMode=%d"),
        *GetName(), *GetNameSafe(CurrentWeapon),
        *GetNameSafe(ArmsMesh),
        *WeaponAttachSocketName.ToString(),
        bAttached ? 1 : 0,
        HasAuthority() ? 1 : 0,
        static_cast<int32>(GetNetMode()));
}

void AMyFPSCharacter::SubmitWeaponFireInput(
    AMyFPSWeapon* Weapon, bool bPressed,
    uint32 BurstId, bool bRequestedIsAiming)
{
    // 只处理本机控制的角色，并确认武器实际属于本角色。
    if (!IsLocallyControlled()
        || !IsValid(Weapon)
        || Weapon->GetOwner() != this)
    {
        return;
    }

    // 调用 RPC 入口，让引擎处理网络路由。
    // 普通客户端发往服务器，监听房主本地调用直接在服务器处理。
    ServerSetWeaponFire(
        Weapon, bPressed, BurstId, bRequestedIsAiming);
}

void AMyFPSCharacter::ServerSetWeaponFire_Implementation(
    AMyFPSWeapon* Weapon, bool bPressed,
    uint32 BurstId, bool bRequestedIsAiming)
{
    // 服务器重新检查，客户端传来的武器指针本身不是授权。
    if (!HasAuthority() || IsActorBeingDestroyed()
        || !IsValid(Weapon) || Weapon->IsActorBeingDestroyed()
        || Weapon->GetOwner() != this)
    {
        return;
    }

    if (bPressed)
    {
        // 普通服务器调用。武器内还会检查持有者和当前装备关系。
        Weapon->StartFireOnServer(BurstId, bRequestedIsAiming);
    }
    else
    {
        // 停止允许清理仍属于本角色、但已不是当前装备的旧武器。
        Weapon->StopFireOnServer(BurstId);
    }
}