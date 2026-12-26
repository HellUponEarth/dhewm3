/*
* Copyright (c) 2014-2021, NVIDIA CORPORATION. All rights reserved.
*
* Permission is hereby granted, free of charge, to any person obtaining a
* copy of this software and associated documentation files (the "Software"),
* to deal in the Software without restriction, including without limitation
* the rights to use, copy, modify, merge, publish, distribute, sublicense,
* and/or sell copies of the Software, and to permit persons to whom the
* Software is furnished to do so, subject to the following conditions:
*
* The above copyright notice and this permission notice shall be included in
* all copies or substantial portions of the Software.
*
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/

#include "vulkan-backend.h"
#include <atomic> // Code Modification - dhewm3 Shared Memory Blocks
#include <chrono>

namespace nvrhi::vulkan
{

    // Code Modification - dhewm3 Shared Memory Blocks ///////////////////////////////////////////////////////////////
    // Every buffer had memory of its own from vkAllocateMemory. That call goes to the operating system's video memory
    // manager, and every separate piece also has to be checked at each submit. Bodies, blood and wall details make and
    // drop acceleration structures all the time while playing, so those (and the scratch memory to build them with) now
    // get a part of a large block, and so do pictures that are only read, of which a level holds thousands. Only these
    // kinds: they are always written completely before they are read, while other code may count on the zeros that fresh
    // memory from the driver happens to contain.
    static const uint64_t c_BlockSize = 64ull << 20;
    static const uint64_t c_LargestShared = 16ull << 20;   // above, memory of its own
    static const uint64_t c_BlockAlignment = 4096;          // more than the strictest alignment of scratch memory (256)

    static std::atomic<uint64_t> s_Requests{0}, s_Releases{0}, s_Nanoseconds{0}, s_Shared{0};
    static std::atomic<bool> s_BlocksEnabled{true};

    class MemoryTimer
    {
    public:
        MemoryTimer() : m_Start(std::chrono::steady_clock::now()) { }
        ~MemoryTimer()
        {
            s_Nanoseconds += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - m_Start).count());
        }
    private:
        std::chrono::steady_clock::time_point m_Start;
    };

    MemoryStatistics getMemoryStatistics()
    {
        MemoryStatistics stats;
        stats.requests = s_Requests;
        stats.releases = s_Releases;
        stats.microseconds = s_Nanoseconds / 1000;
        stats.shared = s_Shared;
        return stats;
    }

    void setMemoryBlocksEnabled(bool enabled)
    {
        s_BlocksEnabled = enabled;
    }

    VulkanAllocator::~VulkanAllocator()
    {
        for (const auto& block : m_Blocks)
            m_Context.device.freeMemory(block->memory, m_Context.allocationCallbacks);
    }

    bool VulkanAllocator::allocateFromBlock(MemoryResource* resource, const vk::MemoryRequirements& memRequirements, bool forTextures) const
    {
        const uint64_t alignment = std::max(uint64_t(memRequirements.alignment), c_BlockAlignment);
        const uint64_t size = (memRequirements.size + alignment - 1) & ~(alignment - 1);
        if (alignment > c_BlockSize || size > c_LargestShared)
            return false;

        std::lock_guard<std::mutex> guard(m_BlockMutex);
        for (int attempt = 0; attempt < 2; attempt++)
        {
            // the smallest hole that is large enough: the sizes repeat, so this keeps the large ones whole
            MemoryBlock* best = nullptr;
            std::map<uint64_t, uint64_t>::iterator bestHole;
            for (const auto& block : m_Blocks)
            {
                if (block->forTextures != forTextures || !(memRequirements.memoryTypeBits & (1u << block->memoryTypeIndex)))
                    continue;
                for (auto hole = block->holes.begin(); hole != block->holes.end(); ++hole)
                {
                    const uint64_t start = (hole->first + alignment - 1) & ~(alignment - 1);
                    if (start + size <= hole->first + hole->second && (!best || hole->second < bestHole->second))
                    {
                        best = block.get();
                        bestHole = hole;
                    }
                }
            }
            if (best)
            {
                const uint64_t holeStart = bestHole->first;
                const uint64_t holeEnd = holeStart + bestHole->second;
                const uint64_t start = (holeStart + alignment - 1) & ~(alignment - 1);
                best->holes.erase(bestHole);
                if (start > holeStart)
                    best->holes[holeStart] = start - holeStart;
                if (holeEnd > start + size)
                    best->holes[start + size] = holeEnd - (start + size);
                resource->memory = best->memory;
                resource->block = best;
                resource->blockOffset = start;
                resource->blockSize = size;
                resource->managed = true;
                s_Shared++;
                return true;
            }
            if (attempt == 1)
                return false;

            vk::MemoryRequirements blockRequirements = memRequirements;
            blockRequirements.size = c_BlockSize;
            MemoryResource owner;
            if (allocateMemory(&owner, blockRequirements, vk::MemoryPropertyFlagBits::eDeviceLocal, !forTextures) != vk::Result::eSuccess)
                return false;   // the caller tries a piece of its own
            auto block = std::make_unique<MemoryBlock>();
            block->memory = owner.memory;
            block->size = c_BlockSize;
            block->forTextures = forTextures;
            block->memoryTypeIndex = findMemoryType(memRequirements.memoryTypeBits, vk::MemoryPropertyFlagBits::eDeviceLocal);
            block->holes[0] = c_BlockSize;
            m_Blocks.push_back(std::move(block));
        }
        return false;
    }

    void VulkanAllocator::freeToBlock(MemoryResource* res) const
    {
        std::lock_guard<std::mutex> guard(m_BlockMutex);
        MemoryBlock* block = res->block;
        auto hole = block->holes.emplace(res->blockOffset, res->blockSize).first;
        auto next = std::next(hole);
        if (next != block->holes.end() && hole->first + hole->second == next->first)
        {
            hole->second += next->second;
            block->holes.erase(next);
        }
        if (hole != block->holes.begin())
        {
            auto previous = std::prev(hole);
            if (previous->first + previous->second == hole->first)
            {
                previous->second += hole->second;
                block->holes.erase(hole);
            }
        }
        res->block = nullptr;
        res->memory = vk::DeviceMemory(nullptr);

        // further empty blocks go back to the driver, two stay for the next fight
        size_t empty = 0, thisOne = 0;
        for (size_t i = 0; i < m_Blocks.size(); i++)
        {
            if (m_Blocks[i].get() == block)
                thisOne = i;
            if (m_Blocks[i]->holes.size() == 1 && m_Blocks[i]->holes.begin()->second == m_Blocks[i]->size)
                empty++;
        }
        if (empty > 2 && block->holes.size() == 1 && block->holes.begin()->second == block->size)
        {
            MemoryTimer timer;
            s_Releases++;
            m_Context.device.freeMemory(block->memory, m_Context.allocationCallbacks);
            m_Blocks.erase(m_Blocks.begin() + thisOne);
        }
    }

    uint32_t VulkanAllocator::findMemoryType(uint32_t typeBits, vk::MemoryPropertyFlags flags) const
    {
        vk::PhysicalDeviceMemoryProperties memProperties;
        m_Context.physicalDevice.getMemoryProperties(&memProperties);
        uint32_t index;
        for (index = 0; index < memProperties.memoryTypeCount; index++)
        {
            if ((typeBits & (1u << index)) && (memProperties.memoryTypes[index].propertyFlags & flags) == flags)
                break;
        }
        return index;
    }
    // End of Code Modification - dhewm3 Shared Memory Blocks ////////////////////////////////////////////////////////

    static vk::MemoryPropertyFlags pickBufferMemoryProperties(const BufferDesc& d)
    {
        vk::MemoryPropertyFlags flags{};

        switch(d.cpuAccess)
        {
        case CpuAccessMode::None:
            flags = vk::MemoryPropertyFlagBits::eDeviceLocal;
            break;
        case CpuAccessMode::Read:
            flags = vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCached;
            break;
        case CpuAccessMode::Write:
            flags = vk::MemoryPropertyFlagBits::eHostVisible;
            break;
        }

        return flags;
    }

    vk::Result VulkanAllocator::allocateBufferMemory(Buffer *buffer, bool enableDeviceAddress) const
    {
        // figure out memory requirements
        vk::MemoryRequirements memRequirements;
        m_Context.device.getBufferMemoryRequirements(buffer->buffer, &memRequirements);

        // Code Modification - dhewm3 Shared Memory Blocks
        const bool rebuilt = buffer->desc.isAccelStructStorage || buffer->desc.isScratchMemory;
        if (rebuilt && s_BlocksEnabled && enableDeviceAddress && buffer->desc.cpuAccess == CpuAccessMode::None
            && buffer->desc.sharedResourceFlags == SharedResourceFlags::None && allocateFromBlock(buffer, memRequirements, false))
        {
            m_Context.device.bindBufferMemory(buffer->buffer, buffer->memory, buffer->blockOffset);
            return vk::Result::eSuccess;
        }
        // End of Code Modification - dhewm3 Shared Memory Blocks

        // allocate memory
        const bool enableMemoryExport = (buffer->desc.sharedResourceFlags & SharedResourceFlags::Shared) != 0;
        const vk::Result res = allocateMemory(buffer, memRequirements, pickBufferMemoryProperties(buffer->desc), enableDeviceAddress, enableMemoryExport, nullptr, buffer->buffer);
        CHECK_VK_RETURN(res)

        m_Context.device.bindBufferMemory(buffer->buffer, buffer->memory, 0);

        return vk::Result::eSuccess;
    }

    void VulkanAllocator::freeBufferMemory(Buffer *buffer) const
    {
        freeMemory(buffer);
    }

    vk::Result VulkanAllocator::allocateTextureMemory(Texture *texture) const
    {
        // grab the image memory requirements
        vk::MemoryRequirements memRequirements;
        m_Context.device.getImageMemoryRequirements(texture->image, &memRequirements);

        // Code Modification - dhewm3 Shared Memory Blocks: pictures that are only read
        if (s_BlocksEnabled && !texture->desc.isRenderTarget && !texture->desc.isUAV
            && texture->desc.sharedResourceFlags == SharedResourceFlags::None && allocateFromBlock(texture, memRequirements, true))
        {
            m_Context.device.bindImageMemory(texture->image, texture->memory, texture->blockOffset);
            return vk::Result::eSuccess;
        }
        // End of Code Modification - dhewm3 Shared Memory Blocks

        // allocate memory
        const vk::MemoryPropertyFlags memProperties = vk::MemoryPropertyFlagBits::eDeviceLocal;
        const bool enableDeviceAddress = false;
        const bool enableMemoryExport = (texture->desc.sharedResourceFlags & SharedResourceFlags::Shared) != 0;
        const vk::Result res = allocateMemory(texture, memRequirements, memProperties, enableDeviceAddress, enableMemoryExport, texture->image, nullptr);
        CHECK_VK_RETURN(res)

        m_Context.device.bindImageMemory(texture->image, texture->memory, 0);

        return vk::Result::eSuccess;
    }

    void VulkanAllocator::freeTextureMemory(Texture *texture) const
    {
        freeMemory(texture);
    }

    vk::Result VulkanAllocator::allocateMemory(MemoryResource *res,
                                               vk::MemoryRequirements memRequirements,
                                               vk::MemoryPropertyFlags memPropertyFlags,
                                                bool enableDeviceAddress,
                                                bool enableExportMemory,
                                                VkImage dedicatedImage,
                                                VkBuffer dedicatedBuffer) const
    {
        res->managed = true;

        // find a memory space that satisfies the requirements
        vk::PhysicalDeviceMemoryProperties memProperties;
        m_Context.physicalDevice.getMemoryProperties(&memProperties);

        uint32_t memTypeIndex;
        for(memTypeIndex = 0; memTypeIndex < memProperties.memoryTypeCount; memTypeIndex++)
        {
            if ((memRequirements.memoryTypeBits & (1 << memTypeIndex)) &&
                ((memProperties.memoryTypes[memTypeIndex].propertyFlags & memPropertyFlags) == memPropertyFlags))
            {
                break;
            }
        }

        if (memTypeIndex == memProperties.memoryTypeCount)
        {
            // xxxnsubtil: this is incorrect; need better error reporting
            return vk::Result::eErrorOutOfDeviceMemory;
        }

        // allocate memory
        auto allocFlags = vk::MemoryAllocateFlagsInfo();
        if (enableDeviceAddress)
            allocFlags.flags |= vk::MemoryAllocateFlagBits::eDeviceAddress;
        const void* pNext = &allocFlags;

        auto dedicatedAllocation = vk::MemoryDedicatedAllocateInfo()
            .setImage(dedicatedImage)
            .setBuffer(dedicatedBuffer)
            .setPNext(pNext);

        if (dedicatedImage || dedicatedBuffer)
        {
            // Append the VkMemoryDedicatedAllocateInfo structure to the chain
            pNext = &dedicatedAllocation;
        }

#ifdef _WIN32
        const auto handleType = vk::ExternalMemoryHandleTypeFlagBits::eOpaqueWin32;
#else
        const auto handleType = vk::ExternalMemoryHandleTypeFlagBits::eOpaqueFd;
#endif
        auto exportInfo = vk::ExportMemoryAllocateInfo()
            .setHandleTypes(handleType)
            .setPNext(pNext);

        if(enableExportMemory)
        {
            // Append the VkExportMemoryAllocateInfo structure to the chain
            pNext = &exportInfo;
        }

        auto allocInfo = vk::MemoryAllocateInfo()
                            .setAllocationSize(memRequirements.size)
                            .setMemoryTypeIndex(memTypeIndex)
                            .setPNext(pNext);

        // Code Modification - dhewm3 Shared Memory Blocks
        MemoryTimer timer;
        s_Requests++;
        // End of Code Modification - dhewm3 Shared Memory Blocks
        return m_Context.device.allocateMemory(&allocInfo, m_Context.allocationCallbacks, &res->memory);
    }

    void VulkanAllocator::freeMemory(MemoryResource *res) const
    {
        assert(res->managed);

        // Code Modification - dhewm3 Shared Memory Blocks
        if (res->block)
        {
            freeToBlock(res);
            return;
        }
        MemoryTimer timer;
        s_Releases++;
        // End of Code Modification - dhewm3 Shared Memory Blocks
        m_Context.device.freeMemory(res->memory, m_Context.allocationCallbacks);
        res->memory = vk::DeviceMemory(nullptr);
    }

} // namespace nvrhi::vulkan
