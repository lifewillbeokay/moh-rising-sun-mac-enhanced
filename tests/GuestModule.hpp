// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "StaticRecompABI.h"
#include <cassert>
#include <cstring>
#include <dlfcn.h>

// Keep the library loaded for the lifetime of the translated test.
class GuestModule {
    void *const library;
public:
    const StaticRecompModuleDesc *module;
    explicit GuestModule(const char *path) : library(dlopen(path, RTLD_NOW | RTLD_LOCAL)) {
        assert(library);
        auto get = reinterpret_cast<StaticRecompGetModuleFn>(dlsym(library, "staticrecomp_get_module"));
        assert(get);
        module = get();
        assert(module && module->abi_version == STATICRECOMP_ABI_VERSION);
        assert(module->cpu_abi_version == GXRUNTIME_CPU_ABI_VERSION && module->cpu_state_size == sizeof(CPUState));
        assert(!std::strcmp(module->game_id, "GR8E69"));
    }
    GuestModule(const GuestModule &) = delete;
    GuestModule &operator=(const GuestModule &) = delete;
    ~GuestModule() { dlclose(library); }
};
