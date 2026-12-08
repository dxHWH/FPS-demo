// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "MyFPSPlayerController.generated.h"

class UInputMappingContext;


/**
 * 
 */
UCLASS()
class FPS_START_API AMyFPSPlayerController : public APlayerController
{
	GENERATED_BODY()

protected:
	// 在 BP_MyFPSPlayerController 的 Class Defaults 中指定映射资源。
    // EditDefaultsOnly：允许编辑类默认值，例如蓝图子类的默认配置。
    // Category = "Input"：  将这个配置项放进 Details 面板的 Input 分类。
    // TObjectPtr 配合 UPROPERTY：让 UE 追踪、序列化这个 UObject 资源引用。
    UPROPERTY(EditDefaultsOnly, Category = "Input")
    TObjectPtr<UInputMappingContext> DefaultMappingContext = nullptr;

	// 引擎初始化本地玩家输入系统时调用这个虚函数。
    // 此处负责启用映射上下文。
    // 角色动作的 BindAction 留给 Character 的输入初始化函数。
    virtual void SetupInputComponent() override;

	
	
};
