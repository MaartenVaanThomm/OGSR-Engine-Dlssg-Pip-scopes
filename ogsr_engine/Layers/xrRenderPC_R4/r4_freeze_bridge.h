#pragma once
struct ID3D11DeviceContext;
namespace r4freeze {
void configure(bool valid, bool light, bool pip, bool lens, bool link, bool motion) noexcept;
void rejectLink() noexcept;
bool beforeSource(ID3D11DeviceContext*, unsigned frame, unsigned count, unsigned start, int base) noexcept;
void rejectLight() noexcept;
bool before(ID3D11DeviceContext*, unsigned frame, unsigned ordinal, bool eligible,
    unsigned count, unsigned start, int base, bool light = false, bool lens = false, bool pipView = false) noexcept;
void after(ID3D11DeviceContext*) noexcept;
bool finish() noexcept;
}
