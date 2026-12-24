#pragma once

// Native-only UI capture helpers. Include after stdafx.h: this header uses the
// engine's RCache, shader metadata types, Msg and FATAL definitions.
// Author — Mistral 5 Flash (OpenCode), 22 December 2026.

#include "../../Include/r5_audit.h"
#include <cstdlib>

namespace level_ui_native
{
[[noreturn]] inline void unsupported(const char* token)
{
    r5_audit::emitStopWithStack([](const char* line) { Msg("%s", line); }, token);
    FATAL("R5 native-only: unsupported UI caller: %s", token ? token : "unknown");
    std::abort();
}

// Keep the metadata needed by the portable capture, but do not execute the
// legacy pass: no D3D11 state object, shader, constant buffer or draw call.
// set_Textures updates the active atlas and invokes only the CPU metadata bind;
// actual resource submission remains in the native presenter.
inline void bindShaderMetadata(Shader* shader)
{
    if (!shader)
        unsupported("ui_shader_missing");
    ShaderElement* const element = shader->E[0]._get();
    if (!element || element->passes.empty())
        unsupported("ui_shader_element_missing");
    SPass* const pass = element->passes[0]._get();
    if (!pass)
        unsupported("ui_shader_pass_missing");
    if (pass->T)
        RCache.set_Textures(pass->T);
}
} // namespace level_ui_native
