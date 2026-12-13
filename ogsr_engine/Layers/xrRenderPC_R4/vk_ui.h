// Native Vulkan loading UI services. GPT-6.2 Sol (Codex), December 2026.
#pragma once

class IUIRender;
class IUIShader;
class IFontRender;

IUIRender* VkUiRender();
IUIShader* VkCreateShader();
IFontRender* VkCreateFont();
void VkDestroyShader(IUIShader* shader);
void VkDestroyFont(IFontRender* font);
void VkReleaseUi();
