/*
 * Copyright 2026 Arx Libertatis VR contributors <kazakov.s.fl@gmail.com>
 *
 * This file is part of Arx Libertatis.
 *
 * Arx Libertatis is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Arx Libertatis is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Arx Libertatis.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef ARX_GRAPHICS_VULKAN_VULKANVERTEXBUFFER_H
#define ARX_GRAPHICS_VULKAN_VULKANVERTEXBUFFER_H

#include <algorithm>
#include <vector>

#include "graphics/Vertex.h"
#include "graphics/VertexBuffer.h"
#include "graphics/vulkan/VulkanRenderer.h"

template <class Vertex>
struct VulkanVertexType;

template <>
struct VulkanVertexType<TexturedVertex> {
	static constexpr VulkanRenderer::VertexType value = VulkanRenderer::VertexTL;
};

template <>
struct VulkanVertexType<SMY_VERTEX> {
	static constexpr VulkanRenderer::VertexType value = VulkanRenderer::VertexWorld;
};

template <>
struct VulkanVertexType<SMY_VERTEX3> {
	static constexpr VulkanRenderer::VertexType value = VulkanRenderer::VertexWorld3;
};

/*!
 * Vertex buffer with a CPU-side shadow copy, drawn from copies in the per-frame ring buffer of the renderer.
 *
 * The shadow copy lets lock() return memory that keeps the previous buffer contents like the other backends.
 *
 * Dynamic and static buffers (the rooms, updated once per frame and drawn once per material) are copied once per
 * frame, at the first draw after a change. Stream buffers (circular buffers refilled for each draw) copy only the
 * drawn vertices. Draws recorded before a change keep using the previous copy.
 */
template <class Vertex>
class VulkanVertexBuffer final : public VertexBuffer<Vertex> {

	typedef VertexBuffer<Vertex> Base;

public:

	using Base::capacity;

	VulkanVertexBuffer(VulkanRenderer * renderer, size_t capacity, Renderer::BufferUsage usage)
		: Base(capacity)
		, m_renderer(renderer)
		, m_usage(usage)
		, m_shadow(capacity)
		, m_used(0)
		, m_directPtr(nullptr)
		, m_directOffset(0)
		, m_directCount(0)
		, m_lockOffset(0)
		, m_lockCount(0)
		, m_lockFlags(0)
	{ }

	~VulkanVertexBuffer() override {
		if(m_copy.persistentBuffer && m_renderer) {
			m_renderer->releasePersistentVertexBuffer(m_copy);
		}
	}

	void setData(const Vertex * vertices, size_t count, size_t offset, BufferFlags flags) override {

		arx_assert(offset < capacity());
		arx_assert(offset + count <= capacity());

		if(count == 0) {
			if(m_usage == Renderer::Stream) {
				m_directPtr = nullptr;
				m_directOffset = 0;
				m_directCount = 0;
			}
			return;
		}

		if(m_usage == Renderer::Stream) {
			if(m_directPtr && !(flags & DiscardBuffer)) {
				// Multi-slice stream update (e.g. CircularVertexBuffer TriangleFan wrap-around): materialize to shadow
				flushDirectToShadow();
				std::copy(vertices, vertices + count, m_shadow.data() + offset);
				upload(offset, count, flags);
				return;
			}
			m_directPtr = vertices;
			m_directOffset = offset;
			m_directCount = count;
			m_used = std::max(m_used, offset + count);
			return;
		}

		std::copy(vertices, vertices + count, m_shadow.data() + offset);

		upload(offset, count, flags);
	}

	Vertex * lock(BufferFlags flags, size_t offset, size_t count) override {

		arx_assert(offset < capacity());

		if(m_directPtr) {
			if(!(flags & DiscardBuffer)) {
				flushDirectToShadow();
			} else {
				m_directPtr = nullptr;
				m_directOffset = 0;
				m_directCount = 0;
			}
		}

		m_lockOffset = offset;
		m_lockCount = std::min(count, capacity() - offset);
		m_lockFlags = flags;

		return m_shadow.data() + offset;
	}

	void unlock() override {

		m_directPtr = nullptr;
		m_directOffset = 0;
		m_directCount = 0;

		if(m_lockCount != 0) {
			upload(m_lockOffset, m_lockCount, m_lockFlags);
		}

		m_lockCount = 0;
	}

	bool isReadableOnLock() const override {
		return true;
	}

	void unlockUnchanged() override {
		m_directPtr = nullptr;
		m_directOffset = 0;
		m_directCount = 0;
		m_lockCount = 0;
	}

	void draw(Renderer::Primitive primitive, size_t count, size_t offset) const override {

		arx_assert(offset < capacity());
		arx_assert(offset + count <= capacity());

		if(count == 0) {
			return;
		}

		if(m_directPtr) {
			if(offset >= m_directOffset && offset + count <= m_directOffset + m_directCount) {
				const Vertex * data = m_directPtr + (offset - m_directOffset);
				m_directPtr = nullptr;
				m_directOffset = 0;
				m_directCount = 0;
				m_renderer->drawBuffer(VulkanVertexType<Vertex>::value, primitive, data, count, 0, count, nullptr);
				return;
			}
			flushDirectToShadow();
		}

		m_renderer->drawBuffer(VulkanVertexType<Vertex>::value, primitive, m_shadow.data(), usedCount(), offset, count,
		                       frameCopy());
	}

	void drawIndexed(Renderer::Primitive primitive, size_t count, size_t offset,
	                 const unsigned short * indices, size_t nbindices) const override {

		arx_assert(offset < capacity());
		arx_assert(offset + count <= capacity());
		arx_assert(indices != nullptr);

		if(count == 0 || nbindices == 0) {
			return;
		}

		if(m_directPtr) {
			if(offset >= m_directOffset && offset + count <= m_directOffset + m_directCount) {
				const Vertex * data = m_directPtr + (offset - m_directOffset);
				m_directPtr = nullptr;
				m_directOffset = 0;
				m_directCount = 0;
				m_renderer->drawBufferIndexed(VulkanVertexType<Vertex>::value, primitive, data, count, 0, count,
				                              indices, nbindices, nullptr);
				return;
			}
			flushDirectToShadow();
		}

		m_renderer->drawBufferIndexed(VulkanVertexType<Vertex>::value, primitive, m_shadow.data(), usedCount(),
		                              offset, count, indices, nbindices, frameCopy());
	}

private:

	void flushDirectToShadow() const {
		if(m_directPtr) {
			std::copy(m_directPtr, m_directPtr + m_directCount, m_shadow.data() + m_directOffset);
			m_directPtr = nullptr;
			m_directOffset = 0;
			m_directCount = 0;
		}
	}

	void upload(size_t offset, size_t count, BufferFlags flags) {
		ARX_UNUSED(flags);
		m_used = std::max(m_used, offset + count);
		if(m_copy.persistentBuffer && m_renderer) {
			m_renderer->releasePersistentVertexBuffer(m_copy);
		}
		m_copy.frame = 0;
		m_copy.cleanFrames = 0;
		m_copy.lastCleanFrame = 0;
	}

	//! Vertices written so far, the part of the buffer that is copied for the GPU (more if a draw needs them)
	size_t usedCount() const {
		return m_used;
	}

	VulkanRenderer::FrameCopy * frameCopy() const {
		// VertexTL always streams through bindVertices() so simple pipelines can pack SlimVertexTL directly
		return (m_usage == Renderer::Stream || VulkanVertexType<Vertex>::value == VulkanRenderer::VertexTL)
		       ? nullptr : &m_copy;
	}

	VulkanRenderer * m_renderer;
	Renderer::BufferUsage m_usage;

	mutable std::vector<Vertex> m_shadow;
	size_t m_used;
	mutable VulkanRenderer::FrameCopy m_copy;

	// Pending Stream setData() slice to upload directly into the frame ring buffer without copying through m_shadow
	mutable const Vertex * m_directPtr;
	mutable size_t m_directOffset;
	mutable size_t m_directCount;

	size_t m_lockOffset;
	size_t m_lockCount;
	BufferFlags m_lockFlags;

};

#endif // ARX_GRAPHICS_VULKAN_VULKANVERTEXBUFFER_H
