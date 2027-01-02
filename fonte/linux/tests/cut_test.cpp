// What a found scene cut leads to (upstream's DlssNrSceneCut.h, with Linux's part).
#define F5_LINUX
#include "../upstream/f5/OptiScaler/dlssnr/DlssNrSceneCut.h"
#include <cassert>
using namespace DlssNrSceneCut;
int main()
{
    { Policy p; assert(p.Found(10, 11, Mode::Act).reset); assert(!p.Found(13, 14, Mode::Act).reset); // a flash: into the white and out of it
      for (int now = 14; now < 17; ++now) assert(!p.Due(now)); assert(p.Due(17)); assert(!p.Due(18)); } // the way out is answered, later
    { Policy p; p.Found(10, 11, Mode::Act); p.Found(13, 14, Mode::Act); p.GameReset(15); assert(!p.Due(17)); } // the title did it meanwhile
    { Policy p; unsigned n = 0; for (int now = 1; now <= 600; ++now) { n += p.Found(now, now + 1, Mode::Act).reset; n += p.Due(now + 1); } assert(n <= 14); } // a strobe does not keep it from ever settling
    { Policy p; unsigned n = 0; for (int now = 100; now <= 1000; now += 30) n += p.Found(now, now + 1, Mode::Act).reset; assert(n == 31); } // cuts in a row, half a second apart, are all answered
}
