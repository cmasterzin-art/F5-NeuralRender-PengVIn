/* The F5 mod: PengVIn loads a private copy of each mod's library, while the menu must share the settings and state of
   the library that the host calls at the upscaler. So this only forwards to it. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "pengvin_mod.h"
__attribute__((visibility("default"))) bool pengvin_mod_entry(const pengvin_host_api_t* host, pengvin_mod_callbacks_t* callbacks)
{
    char path[PATH_MAX]; ssize_t n = readlink("/proc/self/exe", path, sizeof path - 32); if (n < 0) return false; path[n] = 0;
    char* end = strrchr(path, '/'); if (!end) return false; strcpy(end, "/runtime/libf5.so");
    void* f5 = dlopen(path, RTLD_NOW | RTLD_LOCAL); if (!f5) { fprintf(stderr, "F5: %s\n", dlerror()); return false; }
    pengvin_mod_entry_fn entry; *(void**) &entry = dlsym(f5, "pengvin_mod_entry");
    return entry && entry(host, callbacks);
}
