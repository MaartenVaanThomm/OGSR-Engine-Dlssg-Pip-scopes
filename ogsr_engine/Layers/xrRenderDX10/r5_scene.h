#pragma once
#include <d3d11.h>

namespace r5 {
extern bool yardActive;
extern unsigned yardFrame;
extern bool yardTest, yardBench;
extern wchar_t samplePath[1024];
void configureYard();
void prepareSample();
void resetYard11();
HRESULT yard11(ID3D11Device*, ID3D11DeviceContext*, IDXGISwapChain*, UINT);
HRESULT pixels11(ID3D11Device*, ID3D11DeviceContext*, IDXGISwapChain*, const wchar_t*);
}
