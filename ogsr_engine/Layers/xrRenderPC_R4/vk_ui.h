// Native Vulkan loading UI services. GPT-6.2 Sol (Codex), December 2026.
// N5.2 per-cycle UI texture cache retirement by Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 flat UI collector cleanup hook by Gemini 4 Hydrogen (Medium), December 2026.
#pragma once

class IUIRender;
class IUIShader;
class IFontRender;

IUIRender* VkUiRender();
IUIShader* VkCreateShader();
const char* VkShaderTexture(const IUIShader* shader); // shader from VkCreateShader
IFontRender* VkCreateFont();
void VkDestroyShader(IUIShader* shader);
void VkDestroyFont(IFontRender* font);
void VkRetireUiCache();
void VkReleaseUi();
void VkClearFlatUiCache();
