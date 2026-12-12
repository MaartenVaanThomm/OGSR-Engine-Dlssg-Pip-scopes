#pragma once
struct ID3D11DeviceContext;
namespace r4freeze {
void configure(bool valid, bool light, bool pip) noexcept;
void rejectLight() noexcept;
bool before(ID3D11DeviceContext*, unsigned frame, unsigned ordinal, bool eligible,
    unsigned count, unsigned start, int base, bool light = false) noexcept;
void after(ID3D11DeviceContext*) noexcept;
void finish() noexcept;
}
