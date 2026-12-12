#pragma once
#include <d3d11.h>
struct CHW {
    enum { IMM_CTX_ID = 0 };
    ID3D11Device* pDevice = nullptr;
    ID3D11DeviceContext* context = nullptr;
    ID3D11DeviceContext* get_context(int) const { return context; }
};
extern CHW HW;
