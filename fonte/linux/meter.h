#pragma once
#include <vulkan/vulkan.h>
// What F5 costs in the running title: a few lines in PengVIn's log about every 30 seconds. SPDX-License-Identifier: GPL-3.0-only
namespace F5Meter
{
inline unsigned finished = 0, blind = 0; // finished pictures, and those the host had no motion vectors for
long long Clock();
// One call of the host; `came`: when it came, ahead of the lock.
struct Call { unsigned turn; long long wall, cpu; Call(unsigned turn, long long came); ~Call(); };
// Where the card's time goes in a call that runs the network. In this order; read back many calls later, never waited for.
enum Stage { Begin, NetworkFrom, NetworkTo, Resolved, End, Stages };
void Open(VkPhysicalDevice gpu, VkDevice device, VkCommandBuffer cmd); // Begin
void Stamp(VkCommandBuffer cmd, Stage stage);
void Drop(); // the device is idle
}
