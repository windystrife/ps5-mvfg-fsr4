// vk_mem_alloc.cpp - VMA implementation, built against our VKLoader (function pointers), for the in-process module.
#include "GS/Renderers/Vulkan/VKLoader.h"
#define VMA_IMPLEMENTATION
#include <vk_mem_alloc.h>

// F5d S0 (THIET-KE-F5D-X4.md 3): the allocator's own (default) blocks one at a time, for a log line only - VMA's public
// statistics sum them per memory type (with the custom pools on that type), so a block's size and its largest unused
// range are not there. Custom pools (FSR4's, Frame gen's) are not walked. Fills entry i for i < max; returns how many
// default blocks there are. Read-only: each block vector's own lock, as vmaCalculateStatistics takes it.
extern "C" uint32_t ps5vma_default_blocks(VmaAllocator a, uint32_t max, uint32_t* type, VkDeviceSize* size,
                                          VkDeviceSize* unused, VkDeviceSize* range_max)
{
    uint32_t n = 0;
    if (a == VK_NULL_HANDLE)
        return 0;
    for (uint32_t t = 0; t < a->GetMemoryTypeCount(); ++t)
    {
        VmaBlockVector* const v = a->m_pBlockVectors[t];
        if (v == VMA_NULL)
            continue;
        VmaMutexLockRead lock(v->GetMutex(), a->m_UseMutex);
        for (size_t i = 0; i < v->GetBlockCount(); ++i, ++n)
        {
            if (n >= max)
                continue;
            VmaDetailedStatistics st;
            VmaClearDetailedStatistics(st);
            v->GetBlock(i)->m_pMetadata->AddDetailedStatistics(st);
            type[n] = t;
            size[n] = st.statistics.blockBytes;
            unused[n] = st.statistics.blockBytes > st.statistics.allocationBytes
                            ? st.statistics.blockBytes - st.statistics.allocationBytes
                            : 0;
            range_max[n] = st.unusedRangeCount != 0 ? st.unusedRangeSizeMax : 0;
        }
    }
    return n;
}
