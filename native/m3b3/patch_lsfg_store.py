#!/usr/bin/env python3
"""patch_lsfg_store.py - F4i (2026-12-04): the backend as a plain image store for MOTION beside FSR4.

FSR4 builds make no LSFG backend (F4b): its 76 pipelines, flow pyramid, frame ring and four output images left no
direct memory for the student chain. F4i brings MOTION back (frame generation x2 with FSR4), and MOTION needs from the
backend only its images:
    the frame ring (3 host-visible frames the worker copies the game's frames into; FrameImage / FrameMapped /
    FrameView / FrameMappedAt read it) and the output images of a 30 -> 60 session ([set 0][gen 0], [set 1][gen 0]).
    bool CreateStore(physical, device, allocator, width, height, frame_format, error)
makes those and nothing else: no shaders, no chain (Record then returns false; MOTION records its own passes and
calls Advance). Outputs [0][1] and [1][1] (two generated frames, 40 -> 120) are not made: OutputView / OutputMapped
give null for them.
F4q (THIET-KE-F4Q 5, F4P 2.1-2.2): CreateStore(..., ring_n, out_n). ring_n 1 = the diet store: one frame image P (the
previous frame; MOTION reads the current one through a raw view on the game's display buffer and copies it into P at the
block's end, so P is also a storage image), Frame(count) is always P; out_n 1 = output [0][0] only ([1][0] null).
The defaults 3 / 2 are F4i's store.
F5 (THIET-KE-F5-X3-FSR3.md S1): ring_n 1 with out_n 2 = the x3 store: P and two outputs BY GENERATION - [0][0] and
[0][1] (the diet store's set is always 0), so OutputView / OutputMapped(1, 0) give the second generated frame's image
and [1][*] stay null. With ring_n 3 the second output is set 1's, as before.
F5d (THIET-KE-F5D-X4.md S1): ring_n 1 with out_n 3 = the x4 store: P and three outputs by generation - [0][0], [0][1],
[0][2] (patch_lsfg_multigen.py's m_outs is [2][3], Out(2, 0) its third). out_n 3 with ring_n 3 is out_n 2.

All of it goes into one VMA pool sized exactly (fsr4/fsr4_f4.inc f4fg_build): every allocation of lsfg_vk.cpp's three
makers takes `lsfg_alloc_pool()` (the module's, null outside that build step) as its pool.
Run on the /tmp work copy after patch_lsfg_mvfg.py (setup.sh, G6_FSR4_FG=1). Anchors must match exactly once.
"""
import sys

TAG = "F4i store"
S = "/tmp/lsfg-src/"


def patch(name, subs):
    path = S + name
    text = open(path).read()
    if TAG in text:
        print(f"{path}: already patched")
        return
    for old, new in subs:
        n = text.count(old)
        if n != 1:
            sys.exit(f"FAIL {path}: anchor matched {n}x:\n{old[:200]}")
        text = text.replace(old, new)
    open(path, "w").write(text)
    print(f"patched {path} ({len(subs)} edits)")


patch("lsfg_backend.h", [
    ("\tconst std::string& Notes() const { return m_notes; }\n\tvoid Destroy();",
     "\tconst std::string& Notes() const { return m_notes; }\n"
     "\t/* " + TAG + ": the frame ring and the outputs [0][0], [1][0] only - no shaders, no chain (MOTION beside FSR4) */\n"
     "\tbool CreateStore(VkPhysicalDevice physical, VkDevice device, VmaAllocator allocator, u32 width, u32 height,\n"
     "\t\tVkFormat frame_format, std::string& error, u32 ring_n = 3, u32 out_n = 2);\n"
     "\tvoid Destroy();"),
    ("\tconst LsfgImage* Out(u32 g, u32 target) const;",
     "\tconst LsfgImage* Out(u32 g, u32 target) const;\n"
     "\t/* " + TAG + ": the ring without a chain, and frame `count`'s image from the chain or the ring */\n"
     "\tstd::unique_ptr<LsfgImage> m_ring[3];\n"
     "\tu32 m_ring_n = 3; /* F4q: 1 = the diet store (P only) */\n"
     "\tLsfgImage* Frame(u64 count) const;"),
])
patch("lsfg_backend.cpp", [
    ("void Backend::Destroy()\n{\n\tm_chain.reset();",
     "/* " + TAG + " */\n"
     "bool Backend::CreateStore(VkPhysicalDevice physical, VkDevice device, VmaAllocator allocator, u32 width, u32 height,\n"
     "\tVkFormat frame_format, std::string& error, u32 ring_n, u32 out_n)\n"
     "{\n"
     "\tDestroy();\n"
     "\tm_device.physical = physical;\n"
     "\tm_device.device = device;\n"
     "\tm_device.allocator = allocator;\n"
     "\tm_device.error.clear();\n"
     "\tm_ring_n = ring_n == 1u ? 1u : 3u;\n"
     "\tout_n = out_n == 1u ? 1u : m_ring_n == 1u && out_n >= 3u ? 3u : 2u; /* F5d: 3 on the diet store only */\n"
     "\tm_notes = m_ring_n != 1u ? \"store only: the frame ring and two output images (MOTION beside FSR4)\"\n"
     "\t          : out_n == 3u ? \"store only, diet x4: the previous frame P and three output images by generation (F5d)\"\n"
     "\t          : out_n == 2u ? \"store only, diet x3: the previous frame P and two output images by generation (F5)\"\n"
     "\t                        : \"store only, diet: the previous frame P and one output image (MOTION beside FSR4, F4q)\";\n"
     "\tconst VkExtent2D extent{width, height};\n"
     "\tfor (u32 i = 0; i < m_ring_n && m_device.Ok(); ++i)\n"
     "\t\tm_ring[i] = std::make_unique<LsfgImage>(m_device, extent, frame_format,\n"
     "\t\t\tVK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |\n"
     "\t\t\t\tVK_IMAGE_USAGE_TRANSFER_DST_BIT | (m_ring_n == 1u ? VK_IMAGE_USAGE_STORAGE_BIT : 0u),\n"
     "\t\t\t/* host-visible: the module CPU-copies the game's frames in (F4q diet: the GPU copies into P) */ true);\n"
     "\tconst VkImageUsageFlags out_usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |\n"
     "\t\tVK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT /* tiled, the display buffers' layout */;\n"
     "\tif (m_device.Ok())\n"
     "\t\tm_output = std::make_unique<LsfgImage>(m_device, extent, kOutputFormat, out_usage, true);\n"
     "\t/* F5: the diet store's second output is generation 1's of set 0; F4i's ring-3 store's is set 1's */\n"
     "\tstd::unique_ptr<LsfgImage>& second = m_ring_n == 1u ? m_outs[0][1] : m_outs[1][0];\n"
     "\tif (m_device.Ok() && out_n >= 2u)\n"
     "\t\tsecond = std::make_unique<LsfgImage>(m_device, extent, kOutputFormat, out_usage, true);\n"
     "\t/* F5d: the x4 store's third output is generation 2's of set 0 (made after the second, as f4fg_size places it) */\n"
     "\tstd::unique_ptr<LsfgImage>& third = m_outs[0][2];\n"
     "\tif (m_device.Ok() && out_n == 3u)\n"
     "\t\tthird = std::make_unique<LsfgImage>(m_device, extent, kOutputFormat, out_usage, true);\n"
     "\tbool ok = m_device.Ok();\n"
     "\tfor (u32 i = 0; i < m_ring_n && ok; ++i)\n"
     "\t\tok = m_ring[i] && m_ring[i]->Handle() != VK_NULL_HANDLE && m_ring[i]->Mapped() != nullptr;\n"
     "\tok = ok && m_output && m_output->Handle() != VK_NULL_HANDLE && m_output->Mapped() != nullptr &&\n"
     "\t     (out_n == 1u || (second && second->Handle() != VK_NULL_HANDLE && second->Mapped() != nullptr)) &&\n"
     "\t     (out_n < 3u || (third && third->Handle() != VK_NULL_HANDLE && third->Mapped() != nullptr));\n"
     "\tif (!ok)\n"
     "\t{\n"
     "\t\terror = m_device.error.empty() ? std::string(\"an image of the store has no handle or mapping\") : m_device.error;\n"
     "\t\tDestroy();\n"
     "\t\treturn false;\n"
     "\t}\n"
     "\tm_width = width;\n"
     "\tm_height = height;\n"
     "\tm_count = 0;\n"
     "\treturn true;\n"
     "}\n"
     "\n"
     "LsfgImage* Backend::Frame(u64 count) const\n"
     "{\n"
     "\tif (m_chain)\n"
     "\t\treturn &m_chain->Input(count);\n"
     "\treturn m_ring[count % m_ring_n].get();\n"
     "}\n"
     "\n"
     "void Backend::Destroy()\n{\n\tm_chain.reset();\n"
     "\tfor (auto& f : m_ring)\n"
     "\t\tf.reset();\n"
     "\tm_ring_n = 3;"),
    ("VkImage Backend::FrameImage() const\n{\n\treturn m_chain ? m_chain->Input(m_count).Handle() : VK_NULL_HANDLE;\n}",
     "VkImage Backend::FrameImage() const\n{\n\tconst LsfgImage* const f = Frame(m_count);\n"
     "\treturn f ? f->Handle() : VK_NULL_HANDLE;\n}"),
    ("VkImage Backend::FrameImage(u32 index) const\n{\n\treturn m_chain ? m_chain->Input(index).Handle() : VK_NULL_HANDLE;\n}",
     "VkImage Backend::FrameImage(u32 index) const\n{\n\tconst LsfgImage* const f = Frame(index);\n"
     "\treturn f ? f->Handle() : VK_NULL_HANDLE;\n}"),
    ("void* Backend::FrameMapped() const\n{\n\treturn m_chain ? m_chain->Input(m_count).Mapped() : nullptr;\n}",
     "void* Backend::FrameMapped() const\n{\n\tconst LsfgImage* const f = Frame(m_count);\n"
     "\treturn f ? f->Mapped() : nullptr;\n}"),
    ("VkImageView Backend::FrameView(u64 count) const\n{\n\treturn m_chain ? m_chain->Input(count).View() : VK_NULL_HANDLE;\n}",
     "VkImageView Backend::FrameView(u64 count) const\n{\n\tconst LsfgImage* const f = Frame(count);\n"
     "\treturn f ? f->View() : VK_NULL_HANDLE;\n}"),
    ("void* Backend::FrameMappedAt(u64 count) const\n{\n\treturn m_chain ? m_chain->Input(count).Mapped() : nullptr;\n}",
     "void* Backend::FrameMappedAt(u64 count) const\n{\n\tconst LsfgImage* const f = Frame(count);\n"
     "\treturn f ? f->Mapped() : nullptr;\n}"),
])
patch("lsfg_vk.cpp", [
    ("namespace lsfg\n{\nconst char* VkResultName(VkResult result)",
     "/* " + TAG + ": the module's pool for these allocations (null: the allocator's own blocks) */\n"
     "extern \"C\" VmaPool lsfg_alloc_pool(void);\n"
     "\n"
     "namespace lsfg\n{\nconst char* VkResultName(VkResult result)"),
    ("\taci.usage = VMA_MEMORY_USAGE_GPU_ONLY;\n\tVkImage image = VK_NULL_HANDLE;",
     "\taci.usage = VMA_MEMORY_USAGE_GPU_ONLY;\n\taci.pool = lsfg_alloc_pool(); /* " + TAG + " */\n"
     "\tVkImage image = VK_NULL_HANDLE;"),
    ("\taci.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;\n\tVkImage image = VK_NULL_HANDLE;",
     "\taci.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;\n\taci.pool = lsfg_alloc_pool(); /* " + TAG + " */\n"
     "\tVkImage image = VK_NULL_HANDLE;"),
    ("\taci.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;\n\tVkBuffer buffer = VK_NULL_HANDLE;",
     "\taci.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;\n\taci.pool = lsfg_alloc_pool(); /* " + TAG + " */\n"
     "\tVkBuffer buffer = VK_NULL_HANDLE;"),
])
