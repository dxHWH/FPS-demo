// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Templates/SubclassOf.h"
#include "MyFPSProjectile.generated.h"


class USphereComponent;
class UStaticMeshComponent;
class UProjectileMovementComponent;

// USphereComponent 的父类，代表具有几何形状和碰撞能力的组件。
// 命中事件使用这个通用类型传递双方组件，因此需要声明它。
class UPrimitiveComponent;



UCLASS()
class FPS_START_API AMyFPSProjectile : public AActor
{
	GENERATED_BODY()
	
public:	
	// Sets default values for this actor's properties
	AMyFPSProjectile();

protected:
	// Called when the game starts or when spawned
	virtual void BeginPlay() override;

	// UFUNCTION 让这个函数进入 UE 的反射系统，
	// 后面通过 AddDynamic 绑定动态委托时需要它。
	// 仅写 UFUNCTION 不会让函数自动执行，还需要绑定事件。
	UFUNCTION()
	void OnProjectileHit(
		UPrimitiveComponent* HitComponent, // 自己发生碰撞的组件
		AActor* OtherActor,                // 撞到的 Actor
		UPrimitiveComponent* OtherComp,    // 对方发生碰撞的组件
		FVector NormalImpulse,            // 物理碰撞冲量；扫掠碰撞时通常为零
		const FHitResult& Hit              // 命中位置、法线等详细信息
	);

	// 由服务器在确认有效阻挡命中后调用，将结果交给蓝图处理。
	// 此事件本身不联网；后续由蓝图转交武器的命中表现组播。
	UFUNCTION(BlueprintImplementableEvent, Category = "Projectile|Impact")
	void OnImpactConfirmed(const FHitResult& Hit, bool bHitDamageTarget);
		
	//碰撞组件
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Projectile")
	TObjectPtr<USphereComponent> CollisionComponent;

	//外观
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Projectile")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	//移动组件
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Projectile")
	TObjectPtr<UProjectileMovementComponent> ProjectileMovementComponent;

public:	
	// Called every frame
	virtual void Tick(float DeltaTime) override;

	// 身体伤害：之后可在子弹蓝图的类默认值中调整。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Damage", meta = (ClampMin = "0.0"))
	float BodyDamage = 40.0f;

	// 命中头骨时使用的伤害。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Damage", meta = (ClampMin = "0.0"))
	float HeadDamage = 100.0f;

	// 与实际 Hit.BoneName 比较的头骨名称。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Damage")
	FName HeadBoneName = FName(TEXT("head"));

	// 下一步用它限制受伤目标；之后在子弹蓝图中选择 BP_Zombie。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Damage")
	TSubclassOf<AActor> DamageTargetClass;

	// 每颗子弹独立的标记，后续在服务器命中逻辑中使用。
	bool bHasProcessedHit = false;
};
