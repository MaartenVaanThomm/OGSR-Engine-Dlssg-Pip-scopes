// N8 M4 A12: rows for settings native ignores (leads 350 D, 354; OPTIONS-350) and the
// once-per-value memory of all R5OMIT setting and limit rows. std only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#pragma once

#include <cstdio>
#include <map>
#include <string>

namespace level_setting_rows {

// A row is due when its condition is met and either it was not met at the last check or
// its value changed. reset() at level load makes every active row due again.
class Seen {
public:
    bool due(const char* name, bool active, const std::string& value) {
        const auto it = rows.find(name);
        if (!active) {
            if (it != rows.end())
                rows.erase(it);
            return false;
        }
        if (it != rows.end() && it->second == value)
            return false;
        rows[name] = value;
        return true;
    }
    void reset() { rows.clear(); }

private:
    std::map<std::string, std::string, std::less<>> rows;
};

// Current values of the silent commands. The defaults below are the compiled ones
// (xrRender_console.cpp); enum tests are made by the caller.
struct Silent {
    bool dlssg = false;            // r_dlssg is not off
    const char* dlssgMode = "2x";  // its console token
    bool sunDetails = false;       // r2_sun_details
    float grassShadows[4] = {0, 0, 50, 0};
    float bloomThreshold = 1e-5f, bloomThresholdDefault = 1e-5f;
    float bloomSpeed = 100;
    float parallaxRange = 60;
    bool smapLowLod = false;
    bool wireframe = false;
    int anisoSmap = 1;
    bool tessellation = false;
    bool dlssSelected = false, fsr3Selected = false; // r_aa_mode
    unsigned dlssQuality = 0, fsr3Quality = 0, dlssPreset = 0;
    bool dlssQualityNative = true, fsr3QualityNative = true, dlssPresetDefault = true;
    float scale3dss = 1;
    bool hudRaindrops = true; // ssfx_hud_raindrops
    float hudDrops1[4] = {3, 1, 1, 50}, hudDrops2[4] = {50, 50, 0.75f, 2};
};

inline std::string text(double a) {
    char b[32];
    std::snprintf(b, sizeof(b), "%g", a);
    return b;
}
inline std::string text4(const float (&v)[4]) {
    return text(v[0]) + "," + text(v[1]) + "," + text(v[2]) + "," + text(v[3]);
}
inline bool differs(const float (&v)[4], float a, float b, float c, float d) {
    return v[0] != a || v[1] != b || v[2] != c || v[3] != d;
}

// row(command, active, value): one call per command, always, so an inactive one is forgotten.
template <class Row>
void silent(const Silent& s, Row&& row) {
    row("r_dlssg", s.dlssg, std::string(s.dlssgMode));
    row("r2_sun_details", s.sunDetails, std::string("on"));
    row("ssfx_grass_shadows", differs(s.grassShadows, 0, 0, 50, 0), text4(s.grassShadows));
    row("r2_ls_bloom_threshold", s.bloomThreshold != s.bloomThresholdDefault, text(s.bloomThreshold));
    row("r2_ls_bloom_speed", s.bloomSpeed != 100, text(s.bloomSpeed));
    row("r2_parallax_range", s.parallaxRange != 60, text(s.parallaxRange));
    row("r2_smap_low_lod", s.smapLowLod, std::string("on"));
    row("r4_wireframe", s.wireframe, std::string("on"));
    row("r__tf_aniso_smap", s.anisoSmap != 1, text(s.anisoSmap));
    row("r4_enable_tessellation", s.tessellation, std::string("on"));
    row("r_aa_dlss_quality", s.dlssSelected && !s.dlssQualityNative, text(s.dlssQuality));
    row("r_aa_fsr3_quality", s.fsr3Selected && !s.fsr3QualityNative, text(s.fsr3Quality));
    row("r_aa_dlss_preset", s.dlssSelected && !s.dlssPresetDefault, text(s.dlssPreset));
    row("r_3dss_scale_factor", s.dlssSelected && s.scale3dss != 1, text(s.scale3dss));
    row("ssfx_hud_drops_1", s.hudRaindrops && differs(s.hudDrops1, 3, 1, 1, 50), text4(s.hudDrops1));
    row("ssfx_hud_drops_2", s.hudRaindrops && differs(s.hudDrops2, 50, 50, 0.75f, 2), text4(s.hudDrops2));
}

} // namespace level_setting_rows
