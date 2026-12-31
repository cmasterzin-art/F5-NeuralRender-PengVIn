// F5's own AMD network, as a library of C functions: DLSSNR-AMD's graph, weights layout and kernels (MIT, mochizuki0323; LICENCAS-MIT.txt) driven by F5,
// which writes the network's input itself, takes its four numbers a pixel as they are, reads the numbers the skin mask is made from, and may let the
// blocks at the bottom rest. SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <vulkan/vulkan.h>
#include <cstddef>
#include <cstdint>
extern "C"
{
struct F5NetMake
{
    uint32_t size, family, width, height; VkInstance instance; VkPhysicalDevice gpu; VkDevice device; VkQueue queue;
    const void* queueContext; void* (*lock)(const void*); void (*unlock)(void*);
    const char* models;  // the folder with dlssnr-amd/ in it: DLSSNR-AMD's model files, and F5's compiled kernels in place of its own; the driver's compiled pipelines are written there
    int network, layers; // as nr::RuntimeConfig numbers them
    int rests;           // 1: build it so that the bottom blocks can rest (on RDNA4 that costs a little in the frames they do not)
};
struct F5NetShape
{
    uint32_t size, fieldW, fieldH; // the raster the network works on: the picture and its mirror image past the right and bottom edge
    uint32_t cols, rows, tokenBytes; // the skin mask's tokens, 16x16 pixels each, 256 numbers a token: tiles of 4x4 tokens row by row, in each [16 groups][16 tokens][16 numbers]; 1: e4m3 bytes, 2: binary16
    uint32_t rests; // 1: the bottom blocks can rest
};
struct F5NetFrame
{
    uint32_t size; float style, tone, structure, skin, other, toneMore, structureMore; // toneMore, structureMore: what a whole skin mask adds, over 255
    uint32_t record, noise; // where they start in their buffers, in words
    uint32_t bottom; // 0: run whole; 1: run whole and keep the bottom's answer; 2: the bottom rests, the kept answer stands in
    uint32_t keep;   // where that answer is kept in `own`, in bytes
    VkBuffer own; VkBuffer tokens; uint64_t tokensAt; // tokens: where to copy the numbers of the skin mask, or null
    void (*mark)(void* to, VkCommandBuffer, const char* step); void* to; // or null: called after kernels (name/block), copies, cache reuse and barriers (sync)
};
void* f5net_make(const F5NetMake*, char* why, size_t room);
int f5net_shape(void* net, F5NetShape*);
uint64_t f5net_keeps(void* net); // bytes the bottom's answer takes
int f5net_bind(void* net, VkBuffer record, VkBuffer noise, VkBuffer raw, char* why, size_t room); // raw: 4 binary16 a pixel of the picture. The network must not be in use
int f5net_record(void* net, VkCommandBuffer, const F5NetFrame*, char* why, size_t room); // caller makes record and noise visible, then consumes raw (SHADER_WRITE) and optional tokens (TRANSFER_WRITE)
void f5net_drop(void* net);
}
struct F5NetApi // the same, as found in the library
{
    decltype(&f5net_make) make; decltype(&f5net_shape) shape; decltype(&f5net_keeps) keeps; decltype(&f5net_bind) bind; decltype(&f5net_record) record; decltype(&f5net_drop) drop;
};
