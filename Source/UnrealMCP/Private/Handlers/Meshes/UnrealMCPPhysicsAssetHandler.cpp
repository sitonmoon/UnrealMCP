#include "Handlers/Meshes/UnrealMCPPhysicsAssetHandler.h"

#include "Engine/SkeletalMesh.h"
#include "PhysicsEngine/AggregateGeom.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/PhysicsConstraintTemplate.h"
#include "PhysicsEngine/BodySetup.h"
#include "Utils/UnrealMCPUtils.h"

namespace _PhysicsAssetHandler
{
	TSharedPtr<FJsonObject> SphereJson(const FKSphylElem& Shape)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("type"), TEXT("capsule"));
		Json->SetNumberField(TEXT("radius"), Shape.Radius);
		Json->SetNumberField(TEXT("length"), Shape.Length);
		return Json;
	}

	TSharedPtr<FJsonObject> BoxJson(const FKBoxElem& Shape)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("type"), TEXT("box"));
		Json->SetNumberField(TEXT("size_x"), Shape.X);
		Json->SetNumberField(TEXT("size_y"), Shape.Y);
		Json->SetNumberField(TEXT("size_z"), Shape.Z);
		return Json;
	}

	TSharedPtr<FJsonObject> BodyJson(const USkeletalBodySetup* Body, int32 MaxShapes)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Body->GetName());
		Json->SetStringField(TEXT("bone"), Body->BoneName.ToString());

		const FKAggregateGeom& Aggregate = Body->AggGeom;
		TArray<TSharedPtr<FJsonValue>> Shapes;
		const auto Append = [&Shapes, MaxShapes](const TSharedPtr<FJsonObject>& Shape)
		{
			if (Shapes.Num() < MaxShapes)
			{
				Shapes.Add(MakeShared<FJsonValueObject>(Shape));
			}
		};
		for (const FKSphylElem& Shape : Aggregate.SphylElems)
		{
			Append(SphereJson(Shape));
		}
		for (const FKBoxElem& Shape : Aggregate.BoxElems)
		{
			Append(BoxJson(Shape));
		}
		for (const FKConvexElem& Shape : Aggregate.ConvexElems)
		{
			TSharedPtr<FJsonObject> Convex = MakeShared<FJsonObject>();
			Convex->SetStringField(TEXT("type"), TEXT("convex"));
			Convex->SetNumberField(TEXT("vertices"), Shape.VertexData.Num());
			Append(Convex);
		}
		for (const FKSphereElem& Shape : Aggregate.SphereElems)
		{
			TSharedPtr<FJsonObject> Sphere = MakeShared<FJsonObject>();
			Sphere->SetStringField(TEXT("type"), TEXT("sphere"));
			Sphere->SetNumberField(TEXT("radius"), Shape.Radius);
			Append(Sphere);
		}
		Json->SetArrayField(TEXT("shapes"), Shapes);
		Json->SetNumberField(
			TEXT("shape_count"),
			Aggregate.SphylElems.Num()
				+ Aggregate.BoxElems.Num()
				+ Aggregate.ConvexElems.Num()
				+ Aggregate.SphereElems.Num());
		return Json;
	}
}

FUnrealMCPResult FUnrealMCPPhysicsAssetHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("get_info"))
	{
		return HandleGetInfo(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPPhysicsAssetHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty() || Path.Contains(TEXT("*")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Exact asset path is required"));
	}
	FString Error;
	UObject* Object = FUnrealMCPUtils::LoadAsset(Path, Error);
	if (!Object)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	UPhysicsAsset* PhysicsAsset = Cast<UPhysicsAsset>(Object);
	if (!PhysicsAsset)
	{
		return FUnrealMCPResult::Error(
			TEXT("NotPhysicsAsset"),
			FString::Printf(TEXT("Asset '%s' is not a Physics Asset"), *Path));
	}

	int32 MaxBodies = 200;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_bodies"), 200, 1, 2000, MaxBodies, ParamReadError0))
	{
		return ParamReadError0;
	}
	int32 MaxConstraints = 200;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_constraints"), 200, 1, 2000, MaxConstraints, ParamReadError1))
	{
		return ParamReadError1;
	}
	int32 MaxShapes = 20;
	FUnrealMCPResult ParamReadError2;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_shapes"), 20, 1, 200, MaxShapes, ParamReadError2))
	{
		return ParamReadError2;
	}

	TArray<TSharedPtr<FJsonValue>> Bodies;
	for (const USkeletalBodySetup* Body : PhysicsAsset->SkeletalBodySetups)
	{
		if (Bodies.Num() >= MaxBodies)
		{
			break;
		}
		if (Body)
		{
			Bodies.Add(MakeShared<FJsonValueObject>(_PhysicsAssetHandler::BodyJson(Body, MaxShapes)));
		}
	}

	TArray<TSharedPtr<FJsonValue>> Constraints;
	for (const UPhysicsConstraintTemplate* Constraint : PhysicsAsset->ConstraintSetup)
	{
		if (Constraints.Num() >= MaxConstraints)
		{
			break;
		}
		if (!Constraint)
		{
			continue;
		}
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Constraint->GetName());
		Json->SetStringField(TEXT("bone1"), Constraint->DefaultInstance.ConstraintBone1.ToString());
		Json->SetStringField(TEXT("bone2"), Constraint->DefaultInstance.ConstraintBone2.ToString());
		Constraints.Add(MakeShared<FJsonValueObject>(Json));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), PhysicsAsset->GetName());
	Payload->SetStringField(TEXT("path"), PhysicsAsset->GetPathName());
	const USkeletalMesh* PreviewMesh = PhysicsAsset->GetPreviewMesh();
	Payload->SetStringField(
		TEXT("preview_mesh"), PreviewMesh ? PreviewMesh->GetPathName() : FString());
	Payload->SetStringField(
		TEXT("skeleton"),
		PreviewMesh && PreviewMesh->GetSkeleton() ? PreviewMesh->GetSkeleton()->GetPathName() : FString());
	Payload->SetNumberField(TEXT("body_count"), PhysicsAsset->SkeletalBodySetups.Num());
	Payload->SetNumberField(TEXT("constraint_count"), PhysicsAsset->ConstraintSetup.Num());
	Payload->SetArrayField(TEXT("bodies"), Bodies);
	Payload->SetArrayField(TEXT("constraints"), Constraints);
	Payload->SetNumberField(TEXT("bodies_count"), Bodies.Num());
	Payload->SetNumberField(TEXT("constraints_count"), Constraints.Num());
	Payload->SetBoolField(
		TEXT("truncated"),
		Bodies.Num() < PhysicsAsset->SkeletalBodySetups.Num()
			|| Constraints.Num() < PhysicsAsset->ConstraintSetup.Num());
	return FUnrealMCPResult::Ok(Payload);
}
