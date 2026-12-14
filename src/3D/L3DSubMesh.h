/******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#pragma once

#include <cstdint>

#include <memory>
#include <vector>

#include <L3DFile.h>
#include "Resources/PWObjImport.h"
#include "Resources/PWVisibility.h"
#include "Graphics/IndexBuffer.h"
#include "Graphics/Mesh.h"

#include "AxisAlignedBoundingBox.h"

#include "../Graphics/RenderPass.h"

namespace openblack::graphics
{
class L3DMesh;
class Mesh;

class L3DSubMesh
{
public:
	struct Primitive
	{
		enum class BlendMode : uint8_t
		{
			Disabled,
			Standard, ///< src_alpha, 1 - src_alpha
			Additive, ///< src_alpha, 1
		};

		uint32_t skinID;
		uint32_t indicesOffset;
		uint32_t indicesCount;
		bool depthWrite;
		bool alphaTest;
		BlendMode blend;
		bool modulateAlpha;  ///< Multiply ouput alpha by a uniform
		bool thresholdAlpha; ///< Dismiss fragments below a certain threshold
		float alphaCutoutThreshold;
	};

	explicit L3DSubMesh(graphics::L3DMesh& mesh) noexcept;
	~L3DSubMesh() noexcept;

	bool Load(const l3d::L3DFile& l3d, uint32_t meshIndex) noexcept;

	[[nodiscard]] openblack::l3d::L3DSubmeshHeader::Flags GetFlags() const { return _flags; }
	[[nodiscard]] bool IsPhysics() const { return _flags.isPhysics; }
	[[nodiscard]] graphics::Mesh& GetMesh() const;
	[[nodiscard]] graphics::Mesh& OriginalMesh() const { return *_mesh; }
	[[nodiscard]] bool DrawOriginalInWorld() const { return pw::DrawWorldPart(_flags.isPhysics,_flags.status,_flags.lodMask,false); }
	[[nodiscard]] const AxisAlignedBoundingBox& GetBoundingBox() const { return _boundingBox; }
	[[nodiscard]] const std::vector<Primitive>& GetPrimitives() const { return _pwMesh ? _pwPrimitives : _primitives; }
	[[nodiscard]] const std::vector<Primitive>& OriginalPrimitives() const { return _primitives; }
	[[nodiscard]] uint32_t SourceIndex() const { return _sourceIndex; }
	struct PWUVTriangle { uint32_t skinID; std::array<std::array<float,2>,3> uv; };
	struct PWGeometry {
	    std::unique_ptr<graphics::Mesh> mesh;
	    std::vector<Primitive> primitives;
	    std::vector<PWUVTriangle> uvPreview;
	    IndexBufferUniquePtr reducedIndices;
	    std::vector<Primitive> reducedPrimitives;
	    AxisAlignedBoundingBox bounds {};
	};
	using PWPart = std::pair<Primitive, std::vector<pw::ObjVertex>>;
	PWGeometry BuildPWComplete(const std::vector<PWPart>& parts) const;
	[[nodiscard]] bool HasReducedLOD() const { return bool(_pwReducedIndices); }
	[[nodiscard]] const IndexBuffer& IndexForLOD(bool reduced) const { return reduced && _pwReducedIndices ? *_pwReducedIndices : GetMesh().GetIndexBuffer(); }
	[[nodiscard]] const std::vector<Primitive>& PrimitivesForLOD(bool reduced) const { return reduced && _pwReducedIndices ? _pwReducedPrimitives : GetPrimitives(); }
	[[nodiscard]] const AxisAlignedBoundingBox& PWBounds() const { return _pwBounds; }
	[[nodiscard]] const std::vector<PWUVTriangle>& PWUVPreview() const { return _pwUVPreview; }
	PWGeometry BuildPWGeometry(const pw::ObjGroups& groups) const;
	void SetPWGeometry(PWGeometry geometry) { _pwMesh = std::move(geometry.mesh); _pwPrimitives = std::move(geometry.primitives); _pwUVPreview = std::move(geometry.uvPreview); _pwReducedIndices = std::move(geometry.reducedIndices); _pwReducedPrimitives = std::move(geometry.reducedPrimitives); _pwBounds=geometry.bounds; }
	void RestorePWGeometry() { _pwMesh.reset(); _pwPrimitives.clear(); _pwUVPreview.clear(); _pwWorldVisible.reset(); _pwReducedIndices.reset(); _pwReducedPrimitives.clear(); }
	[[nodiscard]] bool HasPWGeometry() const { return bool(_pwMesh); }
	[[nodiscard]] bool DrawInWorld() const { return pw::DrawWorldPart(_flags.isPhysics,_flags.status,_flags.lodMask,HasPWGeometry(),_pwWorldVisible); }
	[[nodiscard]] std::optional<bool> PWWorldVisibility() const { return _pwWorldVisible; }
	void SetPWWorldVisibility(std::optional<bool> visible) { _pwWorldVisible=visible; }

private:
	graphics::L3DMesh& _l3dMesh;

	openblack::l3d::L3DSubmeshHeader::Flags _flags;

	std::unique_ptr<graphics::Mesh> _mesh;
	std::unique_ptr<graphics::Mesh> _pwMesh;
	std::vector<Primitive> _pwPrimitives;
	std::vector<PWUVTriangle> _pwUVPreview;
	std::optional<bool> _pwWorldVisible;
	IndexBufferUniquePtr _pwReducedIndices;
	std::vector<Primitive> _pwReducedPrimitives;
	AxisAlignedBoundingBox _pwBounds {};
	uint32_t _sourceIndex = 0;
	std::vector<Primitive> _primitives;

	AxisAlignedBoundingBox _boundingBox;
};
} // namespace openblack::graphics
