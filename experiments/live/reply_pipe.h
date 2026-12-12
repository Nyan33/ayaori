// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "live_bus.h"
#include <memory>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace ayaori::probe {
struct CloseFile {
    void operator()(std::FILE* f) const { std::fclose(f); }
};
using ReplyFile = std::unique_ptr<std::FILE,CloseFile>;

// Some third-party instruments print an ASCII banner during initialization.
// Reserve a private stream before loading the module. Route library stdout
// to the diagnostic channel, including a separate Windows CRT if present.
inline std::FILE* reserveReplies() {
#ifdef _WIN32
    int copy = _dup(_fileno(stdout));
    require(copy>=0,"duplicate reply pipe");
    auto* out = _fdopen(copy,"wb");
    if (!out) { _close(copy); throw std::runtime_error("open reply pipe"); }
    const bool ok = _dup2(_fileno(stderr),_fileno(stdout))==0 &&
        SetStdHandle(STD_OUTPUT_HANDLE,reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stderr))));
#else
    int copy = dup(fileno(stdout));
    require(copy>=0,"duplicate reply pipe");
    auto* out = fdopen(copy,"wb");
    if (!out) { close(copy); throw std::runtime_error("open reply pipe"); }
    const bool ok = dup2(fileno(stderr),fileno(stdout))>=0;
#endif
    if (!ok) { std::fclose(out); throw std::runtime_error("redirect plug-in output"); }
    return out;
}
} // namespace ayaori::probe
