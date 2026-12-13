/******************************************************************************
 * Copyright (c) 2018-2026 openblack developers
 *
 * For a complete list of all authors, please refer to contributors.md
 * Interested in contributing? Visit https://github.com/openblack/openblack
 *
 * openblack is licensed under the GNU General Public License version 3.
 *******************************************************************************/

#include "L3DSubMesh.h"

#include <vector>
#include <map>
#include <limits>
#include <algorithm>
#include "Resources/PWAutoLOD.h"
#include <meshoptimizer.h>

#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/component_wise.hpp>
#include <glm/gtx/vec_swizzle.hpp>
#include <spdlog/spdlog.h>

#include "Graphics/IndexBuffer.h"
#include "Graphics/RendererInterface.h"
#include "Graphics/VertexBuffer.h"
#include "L3DMesh.h"
#include "Locator.h"

using namespace openblack::graphics;

namespace openblack
{

struct EnhancedL3DVertex
{
	glm::vec3 pos;
	glm::vec2 uv;
	glm::vec3 norm;
	glm::i16vec2 index;
};

L3DSubMesh::L3DSubMesh(L3DMesh& mesh) noexcept
    : _l3dMesh(mesh)
{
}

L3DSubMesh::~L3DSubMesh() noexcept = default;

bool L3DSubMesh::Load(const l3d::L3DFile& l3d, uint32_t meshIndex) noexcept
{
	const auto& header = l3d.GetSubmeshHeaders()[meshIndex];
	const auto primitiveSpan = l3d.GetPrimitiveSpan(meshIndex);
	const auto& verticesSpan = l3d.GetVertexSpan(meshIndex);
	const auto& indexSpan = l3d.GetIndexSpan(meshIndex);
	const auto& vertexGroupSpans = l3d.GetVertexGroupSpan(meshIndex);
	const auto& boneSpans = l3d.GetBoneSpan(meshIndex);

	_flags = header.flags;
	_sourceIndex = meshIndex;

	// Count vertices and indices
	uint32_t nVertices = 0;
	uint32_t nIndices = 0;
	for (auto& primitive : primitiveSpan)
	{
		nVertices += primitive.numVertices;
		nIndices += primitive.numTriangles * 3;
	}

	// Construct bounding box
	_boundingBox.maxima = glm::vec3(-FLT_MAX, -FLT_MAX, -FLT_MAX);
	_boundingBox.minima = glm::vec3(FLT_MAX, FLT_MAX, FLT_MAX);
	if (_flags.hasBones)
	{
		for (auto& primitive : primitiveSpan)
		{
			uint32_t vertexOffset = 0;
			for (uint32_t i = 0; i < primitive.numGroups; ++i)
			{
				auto matrix = glm::identity<glm::mat4>();
				for (uint32_t parent = vertexGroupSpans[i].boneIndex; parent != std::numeric_limits<uint32_t>::max();
				     parent = boneSpans[parent].parent)
				{
					const auto& bone = boneSpans[parent];
					const auto orientation = glm::make_mat3(bone.orientation.data());
					const auto translation = glm::make_vec3(&bone.position.x) * orientation;
					const auto local = glm::translate(glm::mat4(orientation), translation);
					matrix = local * matrix;
				}

				for (uint32_t j = 0; j < vertexGroupSpans[i].vertexCount; ++j)
				{
					const auto& vertex = verticesSpan[vertexOffset + j];
					const auto position = glm::xyz(matrix * glm::vec4(glm::make_vec3(&vertex.position.x), 1.0f));
					_boundingBox.maxima = glm::max(_boundingBox.maxima, position);
					_boundingBox.minima = glm::min(_boundingBox.minima, position);
				}
				vertexOffset += vertexGroupSpans[i].vertexCount;
			}
		}
	}
	else
	{
		for (uint32_t i = 0; i < nVertices; i++)
		{
			const auto position = glm::make_vec3(&verticesSpan[i].position.x);
			_boundingBox.maxima = glm::max(_boundingBox.maxima, position);
			_boundingBox.minima = glm::min(_boundingBox.minima, position);
		}
	}

	if (nVertices == 0)
	{
		return false;
	}

	// Get vertices
	auto vertices = std::vector<EnhancedL3DVertex>(nVertices);
	for (uint32_t i = 0; i < nVertices; ++i)
	{
		vertices[i].pos = glm::make_vec3(&verticesSpan[i].position.x);
		vertices[i].uv = glm::make_vec2(&verticesSpan[i].texCoord.x);
		// TODO(bwrsandman): build normals from mesh
		vertices[i].norm = glm::make_vec3(&verticesSpan[i].normal.x);
		vertices[i].index.x = -1;
		vertices[i].index.y = -1;
	}

	if (nIndices == 0)
	{
		return false;
	}

	// Get Indices
	auto indices = std::vector<uint16_t>(nIndices);

	// Fill bone index
	uint32_t vertexIndex = 0;
	for (auto& vertexGroupSpan : vertexGroupSpans)
	{
		for (uint32_t i = 0; i < vertexGroupSpan.vertexCount; ++i)
		{
			vertices[vertexIndex].index[0] = vertexGroupSpan.boneIndex;
			vertices[vertexIndex].index[1] = -1;
			vertexIndex++;
		}
	}

	uint16_t startIndex = 0;
	uint16_t startVertex = 0;
	for (auto& primitive : primitiveSpan)
	{
		// Fix indices for merged vertex buffer
		for (uint32_t j = 0; j < primitive.numTriangles * 3; j++)
		{
			indices[startIndex + j] = indexSpan[startIndex + j] + startVertex;
		}

		struct MaterialTypeLutEntry
		{
			bool depthWrite;
			bool alphaTest;
			L3DSubMesh::Primitive::BlendMode blend;
			bool modulateAlpha;  ///< Multiply ouput alpha by a uniform
			bool thresholdAlpha; ///< Dismiss fragments below a certain threshold
		};
		static const std::array<MaterialTypeLutEntry, static_cast<uint32_t>(l3d::L3DMaterial::Type::_Count)> materialTypeLut = {
		    {
		        {true, false, L3DSubMesh::Primitive::BlendMode::Disabled, false, false},  // Smooth
		        {true, false, L3DSubMesh::Primitive::BlendMode::Standard, false, false},  // SmoothAlpha
		        {true, false, L3DSubMesh::Primitive::BlendMode::Disabled, false, false},  // Textured
		        {true, false, L3DSubMesh::Primitive::BlendMode::Standard, true, false},   // TexturedAlpha
		        {true, false, L3DSubMesh::Primitive::BlendMode::Standard, false, false},  // AlphaTextured
		        {true, false, L3DSubMesh::Primitive::BlendMode::Standard, true, false},   // AlphaTexturedAlpha
		        {false, false, L3DSubMesh::Primitive::BlendMode::Standard, true, false},  // AlphaTexturedAlphaNz
		        {false, false, L3DSubMesh::Primitive::BlendMode::Standard, false, false}, // SmoothAlphaNz
		        {false, false, L3DSubMesh::Primitive::BlendMode::Standard, true, false},  // TexturedAlphaNz
		        {true, true, L3DSubMesh::Primitive::BlendMode::Standard, false, true},    // TexturedChroma
		        {true, true, L3DSubMesh::Primitive::BlendMode::Additive, true, true},     // AlphaTexturedAlphaAdditiveChroma
		        {false, true, L3DSubMesh::Primitive::BlendMode::Additive, true, true},    // AlphaTexturedAlphaAdditiveChromaNz
		        {true, false, L3DSubMesh::Primitive::BlendMode::Additive, true, false},   // AlphaTexturedAlphaAdditive
		        {false, false, L3DSubMesh::Primitive::BlendMode::Additive, true, false},  // AlphaTexturedAlphaAdditiveNz
		        {false, false, L3DSubMesh::Primitive::BlendMode::Disabled, false, false}, // 0xe
		        {true, true, L3DSubMesh::Primitive::BlendMode::Standard, true, true},     // TexturedChromaAlpha
		        {false, true, L3DSubMesh::Primitive::BlendMode::Standard, true, true},    // TexturedChromaAlphaNz
		        {false, false, L3DSubMesh::Primitive::BlendMode::Disabled, false, false}, // 0x11
		        {true, true, L3DSubMesh::Primitive::BlendMode::Standard, false, true},    // ChromaJustZ
		    }};

		assert(static_cast<uint32_t>(primitive.material.type) != 0xe);
		assert(static_cast<uint32_t>(primitive.material.type) != 0x11);
		const auto& lutEntry = materialTypeLut.at(static_cast<uint32_t>(primitive.material.type));

		// TODO(bwrsandman): Interpret cull mode, color byte ordering and render mode, then store in primitive
		_primitives.emplace_back(Primitive {
		    primitive.material.skinID,
		    startIndex,
		    primitive.numTriangles * 3,
		    lutEntry.depthWrite,
		    lutEntry.alphaTest,
		    lutEntry.blend,
		    lutEntry.modulateAlpha,
		    lutEntry.thresholdAlpha,
		    primitive.material.alphaCutoutThreshold / 255.0f,
		});

		startVertex += static_cast<uint16_t>(primitive.numVertices);
		startIndex += static_cast<uint16_t>(primitive.numTriangles * 3);
	}

	VertexDecl decl;
	decl.reserve(4);
	decl.emplace_back(VertexAttrib::Attribute::Position, static_cast<uint8_t>(3), VertexAttrib::Type::Float);
	decl.emplace_back(VertexAttrib::Attribute::TexCoord0, static_cast<uint8_t>(2), VertexAttrib::Type::Float);
	decl.emplace_back(VertexAttrib::Attribute::Normal, static_cast<uint8_t>(3), VertexAttrib::Type::Float);
	decl.emplace_back(VertexAttrib::Attribute::Indices, static_cast<uint8_t>(2), VertexAttrib::Type::Int16);

	// build our buffers
	auto& renderer = Locator::rendererInterface::value();
	auto vertexBuffer = renderer.CreateVertexBuffer(
	    _l3dMesh.GetDebugName(), {reinterpret_cast<uint8_t*>(vertices.data()), vertices.size() * sizeof(vertices[0])}, decl);
	auto indexBuffer = renderer.CreateIndexBuffer(
	    _l3dMesh.GetDebugName(), {reinterpret_cast<uint8_t*>(indices.data()), indices.size() * sizeof(indices[0])},
	    IndexBuffer::Type::Uint16);
	_mesh = std::make_unique<graphics::Mesh>(std::move(vertexBuffer), std::move(indexBuffer));

	SPDLOG_LOGGER_DEBUG(spdlog::get("game"), "{} submesh {} with {} verts and {} indices", _l3dMesh.GetDebugName(), meshIndex,
	                    nVertices, nIndices);
	return true;
}

L3DSubMesh::PWGeometry L3DSubMesh::BuildPWGeometry(const pw::ObjGroups& groups) const
{
    std::vector<PWPart> parts;
    for(unsigned i=0;i<_primitives.size();++i)
    {
        const auto name=pw::MaterialName(_sourceIndex,i,_primitives[i].skinID);
        const auto it=groups.find(name);
        if(it==groups.end()) throw std::runtime_error("Missing material "+name);
        parts.emplace_back(_primitives[i],it->second);
    }
    return BuildPWComplete(parts);
}

L3DSubMesh::PWGeometry L3DSubMesh::BuildPWComplete(const std::vector<PWPart>& parts) const
{
    if (_flags.hasBones || _flags.isPhysics) throw std::runtime_error("Only static visual submeshes can be replaced");
    std::vector<EnhancedL3DVertex> vertices;
    std::vector<uint16_t> indices, reduced;
    PWGeometry result;
    result.bounds.minima=glm::vec3(std::numeric_limits<float>::max());
    result.bounds.maxima=glm::vec3(std::numeric_limits<float>::lowest());
    for(const auto& [source,group]:parts)
    {
        if(group.empty() || group.size()%3) throw std::runtime_error("Invalid triangle group");
        auto primitive=source;
        primitive.indicesOffset=static_cast<uint32_t>(indices.size());
        primitive.indicesCount=static_cast<uint32_t>(group.size());
        const auto start=vertices.size();
        // Weld only identical position/UV/normal tuples, preserving seams.
        std::map<std::array<float,8>,unsigned> weld;
        std::vector<unsigned> local;
        for(const auto& v:group)
        {
            const std::array<float,8> key{v.p[0],v.p[1],v.p[2],v.uv[0],v.uv[1],v.n[0],v.n[1],v.n[2]};
            auto [it,inserted]=weld.try_emplace(key,static_cast<unsigned>(vertices.size()-start));
            if(inserted)
            {
                if(vertices.size()>=65535) throw std::runtime_error("Complete model exceeds 65,535 unique vertices");
                vertices.push_back({{v.p[0],v.p[1],v.p[2]},{v.uv[0],v.uv[1]},{v.n[0],v.n[1],v.n[2]},{-1,-1}});
                result.bounds.minima=glm::min(result.bounds.minima,vertices.back().pos);
                result.bounds.maxima=glm::max(result.bounds.maxima,vertices.back().pos);
            }
            local.push_back(it->second);
            indices.push_back(static_cast<uint16_t>(start+it->second));
        }
        for(size_t j=0;j+2<group.size()&&result.uvPreview.size()<4096;j+=3)
            result.uvPreview.push_back({primitive.skinID,{group[j].uv,group[j+1].uv,group[j+2].uv}});
        result.primitives.push_back(primitive);
        auto lodPrimitive=primitive;
        lodPrimitive.indicesOffset=static_cast<uint32_t>(reduced.size());
        std::vector<unsigned> simplified(local.size());
        size_t count=0;
        // Leave alpha-cutout cards and already-small material groups intact.
        if(pw::ShouldSimplify(local.size()/3)&&!primitive.alphaTest&&primitive.blend==Primitive::BlendMode::Disabled)
        {
            const float weights[5]={1.0f,1.0f,0.25f,0.25f,0.25f};
            const size_t target=std::max<size_t>(3,(local.size()/6)*3);
            count=meshopt_simplifyWithAttributes(simplified.data(),local.data(),local.size(),
                &vertices[start].pos.x,vertices.size()-start,sizeof(EnhancedL3DVertex),
                &vertices[start].uv.x,sizeof(EnhancedL3DVertex),weights,5,nullptr,target,0.01f,
                meshopt_SimplifyLockBorder,nullptr);
        }
        if(pw::AcceptLOD(local.size(),count))
            for(size_t i=0;i<count;++i) reduced.push_back(static_cast<uint16_t>(start+simplified[i]));
        else
            for(auto i:local) reduced.push_back(static_cast<uint16_t>(start+i));
        lodPrimitive.indicesCount=static_cast<uint32_t>(reduced.size()-lodPrimitive.indicesOffset);
        result.reducedPrimitives.push_back(lodPrimitive);
    }
    if(vertices.empty()) throw std::runtime_error("No replacement geometry");
    VertexDecl decl;
    decl.emplace_back(VertexAttrib::Attribute::Position, static_cast<uint8_t>(3), VertexAttrib::Type::Float);
    decl.emplace_back(VertexAttrib::Attribute::TexCoord0, static_cast<uint8_t>(2), VertexAttrib::Type::Float);
    decl.emplace_back(VertexAttrib::Attribute::Normal, static_cast<uint8_t>(3), VertexAttrib::Type::Float);
    decl.emplace_back(VertexAttrib::Attribute::Indices, static_cast<uint8_t>(2), VertexAttrib::Type::Int16);
    auto& renderer=Locator::rendererInterface::value();
    auto vb=renderer.CreateVertexBuffer(_l3dMesh.GetDebugName()+" PW",{reinterpret_cast<const uint8_t*>(vertices.data()),vertices.size()*sizeof(vertices[0])},decl);
    auto ib=renderer.CreateIndexBuffer(_l3dMesh.GetDebugName()+" PW",{reinterpret_cast<const uint8_t*>(indices.data()),indices.size()*sizeof(indices[0])},IndexBuffer::Type::Uint16);
    if(!vb||!ib) throw std::runtime_error("Replacement GPU upload failed");
    result.mesh=std::make_unique<graphics::Mesh>(std::move(vb),std::move(ib));
    if(pw::AcceptLOD(indices.size(),reduced.size()))
        result.reducedIndices=renderer.CreateIndexBuffer(_l3dMesh.GetDebugName()+" PW LOD",{reinterpret_cast<const uint8_t*>(reduced.data()),reduced.size()*sizeof(reduced[0])},IndexBuffer::Type::Uint16);
    if(!result.reducedIndices) result.reducedPrimitives.clear();
    return result;
}

Mesh& L3DSubMesh::GetMesh() const
{
	return _pwMesh ? *_pwMesh : *_mesh;
}

} // namespace openblack
