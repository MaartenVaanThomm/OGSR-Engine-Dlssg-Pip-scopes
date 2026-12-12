#pragma once
#include "format.h"
#include <string>

namespace frozen {
// Immediate contexts only. Captures one VB, one viewport, optional scissor, VS/PS
// and optional GS, Texture2D SRVs/RTVs/DSV, and no UAVs or shader classes.
// Multisampling, stream output, tessellation, predication and unsupported formats
// are rejected. Readback is synchronous and limited to 256 MiB per resource.
// Bindings must remain unchanged between capture, DrawIndexed and after.
bool capture(ID3D11DeviceContext*, UINT count, UINT start, INT base, Draw&, std::string& error);
bool after(ID3D11DeviceContext*, Draw&, std::string& error);
}
