#pragma once
// What F5 costs in the running title: a few lines in PengVIn's log about every 30 seconds. SPDX-License-Identifier: GPL-3.0-only
namespace F5Meter
{
struct Call { unsigned turn; long long wall, cpu; explicit Call(unsigned turn); ~Call(); }; // one call of the host
}
