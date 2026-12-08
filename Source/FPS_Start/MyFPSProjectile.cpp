// Fill out your copyright notice in the Description page of Project Settings.


#include "MyFPSProjectile.h"


// GetInstigator() 返回 APawn*。
// 引入完整定义后，编译器才能知道 APawn 继承自 AActor，
// 从而把它传给接收 AActor* 的碰撞忽略接口。
#include "GameFramework/Pawn.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"

#include "GameFramework/Controller.h"
#include "GameFramework/DamageType.h"
#include "Kismet/GameplayStatics.h"


// Sets default values
AMyFPSProjectile::AMyFPSProjectile()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = false;

	// 允许这个 Actor 参与网络复制。
	// 当它由服务器生成时，UE 会按网络相关性等规则，
	// 在需要看到它的客户端上创建对应副本。
	// 这个开关本身不会把客户端的 SpawnActor 调用转移到服务器。
	bReplicates = true;

	// 让服务器复制 Actor 的移动状态。
	// 客户端收到更新后，UE 会更新它的根组件位置和旋转。
	// 我们的 Mesh 附着在根球体下面，因此外观也会跟着移动。
	SetReplicateMovement(true);

	//创建碰撞组件
	CollisionComponent = CreateDefaultSubobject<USphereComponent>(TEXT("CollisionComponent"));
	CollisionComponent->InitSphereRadius(5.0f);
	SetRootComponent(CollisionComponent);

		
	// 构造时初始化碰撞默认值；服务器和客户端实例都会执行。
	// 客户端 BeginPlay 仍会关闭碰撞，实际扫掠命中由服务器处理。
	CollisionComponent->SetCollisionProfileName(TEXT("BlockAllDynamic"));

	// 本项目的 GameTraceChannel1 对应已有的 Bullet 对象通道。
	// 僵尸胶囊忽略 Bullet，骨骼 Mesh 阻挡 Bullet。
	CollisionComponent->SetCollisionObjectType(ECC_GameTraceChannel1);

	// 忽略 Pawn 类型组件，跳过角色胶囊及现有玩家手臂。
	// 僵尸 Mesh 是 PhysicsBody，仍保留 Block 响应。
	CollisionComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);

	// 本轮不处理重叠事件，因此关闭 Overlap 通知。
	// 这不是开启 Hit 的开关；Hit 依靠阻挡响应和实际碰撞产生。
	CollisionComponent->SetGenerateOverlapEvents(false);


	//创建外观组件
	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	MeshComponent->SetupAttachment(CollisionComponent);
	MeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	//创建移动组件
	ProjectileMovementComponent = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("ProjectileMovementComponent"));
	ProjectileMovementComponent->SetUpdatedComponent(CollisionComponent);//设置移动组件更新的组件为碰撞组件（驱动）
	// 移动时沿起点到终点扫掠 UpdatedComponent 的碰撞形状。
	// 我们指定的是根球体，因此 UE 会检查球体沿途是否撞到墙，
	// 而不是只把它移动到终点后再判断是否重叠。
	ProjectileMovementComponent->bSweepCollision = true;

	// 本轮子弹撞到阻挡物后不反弹。
	// 命中后的销毁由下面的 OnProjectileHit 函数负责。
	ProjectileMovementComponent->bShouldBounce = false;
	

	//激活后自动启动
	ProjectileMovementComponent->bAutoActivate = true;

	// 设置速度和最大速度
	ProjectileMovementComponent->InitialSpeed = 300.0f;
	ProjectileMovementComponent->MaxSpeed = 300.0f;

	//不受重力影响
	ProjectileMovementComponent->ProjectileGravityScale = 0.0f;

	//初始方向使用子弹x方向
	//将初始速度设置为本地空间
	ProjectileMovementComponent->bInitialVelocityInLocalSpace = true;
	//设置初始速度为正前方
	ProjectileMovementComponent->Velocity = FVector::ForwardVector; 
	//设置旋转跟随速度方向+
	ProjectileMovementComponent->bRotationFollowsVelocity = true; 

	//actor 开始游戏后 5秒后销毁
	InitialLifeSpan = 5.0f;
}



// Called when the game starts or when spawned
void AMyFPSProjectile::BeginPlay()
{
    Super::BeginPlay();

    // HasAuthority 判断当前这一个 Actor 实例是否具有权威。
    // 本轮约定子弹只在服务器生成，所以服务器实例为 true，
    // 客户端收到的复制副本为 false。单机测试时也为 true。
    UE_LOG(
        LogTemp,
        Display,
        TEXT("[ProjectileBegin] Authority=%d"),
        HasAuthority() ? 1 : 0
    );

    if (!HasAuthority())
    {
        // 客户端不再通过移动组件计算飞行。
        // 否则本地移动和服务器位置更新会同时修改子弹位置。
        // Deactivate 会停用组件，并停止当前运动。
        ProjectileMovementComponent->Deactivate();

        // 明确关闭这个组件的 Tick。
        // 它不会关闭 Actor 的网络复制，服务器位置仍然能接收。
        ProjectileMovementComponent->SetComponentTickEnabled(false);

        // 客户端副本只负责显示，不参与本地碰撞。
        // 命中结果由服务器上的真实碰撞决定。
        CollisionComponent->SetCollisionEnabled(
            ECollisionEnabled::NoCollision
        );

        return;
    }

    // 以下逻辑只在权威实例上执行。

    // 后面会在 SpawnActor 时把 Owner 设置为发射它的武器。
    // 子弹自身扫掠移动时，忽略这把武器，避免撞到枪身。
    if (AActor* WeaponOwner = GetOwner())
    {
        CollisionComponent->IgnoreActorWhenMoving(WeaponOwner, true);
    }

    // Instigator 表示引发这次行为的 Pawn，这里就是射手。
    // 同样在子弹自身扫掠时忽略射手，避免刚出枪口就撞到自己。
    if (APawn* Shooter = GetInstigator())
    {
        CollisionComponent->IgnoreActorWhenMoving(Shooter, true);
    }

    // 只给权威实例绑定命中处理。
    // 因此正常情况下，只有服务器会执行命中日志和销毁逻辑。
    CollisionComponent->OnComponentHit.AddDynamic(
        this,
        &AMyFPSProjectile::OnProjectileHit
    );
}

// Called every frame
void AMyFPSProjectile::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

}

void AMyFPSProjectile::OnProjectileHit(
    UPrimitiveComponent* HitComponent,
    AActor* OtherActor,
    UPrimitiveComponent* OtherComp,
    FVector NormalImpulse,
    const FHitResult& Hit)
{
    // 只有服务器处理；同一颗子弹只接受第一次有效阻挡命中。
    if (!HasAuthority() || bHasProcessedHit)
    {
        return;
    }

    // 保留对自身武器和射手的过滤。防御性编程保护，避免在 SpawnActor 时忘记设置 Owner 或 Instigator。
	// 只要子弹对射手和武器的碰撞忽略正确生效，这里的 return 分支正常情况下基本不会进入。
    if (OtherActor && (OtherActor == GetOwner() || OtherActor == GetInstigator()))
    {
        return;
    }

    // 先设置标记，避免伤害回调造成重复处理。
    bHasProcessedHit = true;

    // 停止移动前保存弹道方向，交给点伤害事件。
    FVector ShotDirection = ProjectileMovementComponent->Velocity.GetSafeNormal();
    if (ShotDirection.IsNearlyZero())
    {
        ShotDirection = GetActorForwardVector();
    }
	//关闭碰撞和移动，避免重复命中
    CollisionComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    ProjectileMovementComponent->StopMovementImmediately();

    UE_LOG(LogTemp, Display,
        TEXT("[ProjectileHit][Server] Projectile=%s Owner=%s Shooter=%s Other=%s Comp=%s Bone=%s Point=%s"),
        *GetNameSafe(this), *GetNameSafe(GetOwner()),
        *GetNameSafe(GetInstigator()), *GetNameSafe(OtherActor),
        *GetNameSafe(OtherComp), *Hit.BoneName.ToString(),
        *Hit.ImpactPoint.ToString());

    // 从这颗子弹的 Instigator 获取射手控制器。
    AController* ShooterController = GetInstigatorController();

    // 之后在子弹蓝图指定 BP_Zombie，只允许该类及其子类受伤。
    const bool bIsDamageTarget = IsValid(OtherActor) //目标有效
        && DamageTargetClass.Get() != nullptr		 //目标类有效
        && OtherActor->IsA(DamageTargetClass.Get()); //目标类匹配
	
	
    if (bIsDamageTarget && IsValid(ShooterController))
    {
        // 根据真实命中的骨骼选择伤害。
		// 检测骨骼是否真实有效并匹配骨骼名称
        const bool bIsHeadshot = !HeadBoneName.IsNone()
            && Hit.BoneName == HeadBoneName;
		// 计算伤害值，确保不为负数。
        const float DamageToApply = FMath::Max(
            0.0f, bIsHeadshot ? HeadDamage : BodyDamage);

        // 这一次调用会进入现有僵尸的 AnyDamage 扣血入口。
        const float AppliedDamage = UGameplayStatics::ApplyPointDamage(
            OtherActor,
            DamageToApply,
            ShotDirection,
            Hit,
            ShooterController,           // 发起伤害的射手控制器
            this,                        // 直接造成伤害的子弹
            UDamageType::StaticClass());
        UE_LOG(LogTemp, Display,
            TEXT("[ProjectileDamage][Server] Projectile=%s Target=%s Bone=%s Head=%d Requested=%.1f Applied=%.1f Controller=%s DamageCauser=%s"),
            *GetNameSafe(this), *GetNameSafe(OtherActor),
            *Hit.BoneName.ToString(), bIsHeadshot ? 1 : 0,
            DamageToApply, AppliedDamage,
			
            *GetNameSafe(ShooterController), *GetNameSafe(this));
    }
    else
    {
        // 墙体不扣血；类未配置或射手缺失时也跳过伤害。
        UE_LOG(LogTemp, Display,
            TEXT("[ProjectileDamageSkipped][Server] Projectile=%s Target=%s AllowedClass=%s Controller=%s"),
            *GetNameSafe(this), *GetNameSafe(OtherActor),
            *GetNameSafe(DamageTargetClass.Get()), *GetNameSafe(ShooterController));
    }
	// 服务器将本次命中信息交给蓝图，由 Owner 武器发出表现组播。
    OnImpactConfirmed(Hit, bIsDamageTarget);


    // 敌人或墙体的阻挡命中都会结束这颗子弹。
    Destroy();
}
