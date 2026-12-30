#pragma once

// User settings the Vulkan route refuses by name, and what the interactive preview does with them.
// Standard library only. Authors: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace vk_refused
{
// Set while the loaded level has the near-terrain shaders built for parallax ("deffer_terrain_high*").
// A settings change does not rebuild them; loading a level does.
inline bool terrainHighLoaded = false;

// A collected pass with a near-terrain parallax shader: the load and the frame ask for none of its
// stages (the view is refused by name instead), and the level is marked as holding high terrain.
// levelBegin() clears the mark before the load reaches its passes. Claude Sonnet 5.6 (Claude Code).
inline bool skipHighTerrain(std::string_view ps, bool collecting)
{
    if (!collecting || !ps.starts_with("deffer_terrain_high"))
        return false;
    terrainHighLoaded = true;
    return true;
}

// r_terrain_parallax_enable (VF-4): near terrain then needs four height maps and a parallax loop
// the Vulkan route lacks, so the frame would be drawn flat with the wrong depth. Tested every frame,
// in replay and interactive runs alike. Drawing it: N8.
inline const char* terrainSetting(bool terrainParallax, bool highLoaded = false)
{
    if (terrainParallax)
        return "terrain_parallax";
    return highLoaded ? "terrain_parallax_reload" : nullptr;
}

// The near-terrain refusal of one view. It drops the view only while high terrain is loaded:
// with low terrain alone the picture is right but for the next level's parallax.
// refuse(name, drops) is the view's gate; returns the name to reject the view with, or nullptr.
template <class Refuse> const char* terrainRefusal(bool terrainParallax, bool highLoaded, Refuse&& refuse)
{
    const char* name = terrainSetting(terrainParallax, highLoaded);
    return name && refuse(name, highLoaded) ? name : nullptr;
}

// The preview's failure rows: one when the token appears or changes, not one per view.
class ChangeLog
{
public:
    bool changed(const std::string& token)
    {
        if (token == last_)
            return false;
        last_ = token;
        return true;
    }
    void clear() { last_.clear(); }

private:
    std::string last_;
};

// What one view does with the names that are on. A replay refuses on any of them. The interactive
// preview draws the view and logs the name, except for a name whose picture would be wrong: it drops
// that view. Both kinds can be on together, so a drawn name never hides a dropping one.
class Gate
{
public:
    void begin(bool interactive)
    {
        interactive_ = interactive;
        now_.clear();
        drop_ = nullptr;
    }
    // True: the caller refuses the view with this name (replay).
    bool refuse(const char* name, bool drops = false)
    {
        if (!interactive_)
            return true;
        now_.push_back(name);
        if (drops && !drop_)
            drop_ = name;
        return false;
    }
    // The first dropping name of this view, nullptr: draw it.
    const char* dropName() const { return drop_; }

    // Once per view: log(name, true) when a name appears, log(name, false) when it stops.
    // Main and PiP views share a name, so aiming in and out does not repeat its lines.
    template <class Log> void finish(bool pip, Log&& log, bool terrainOnly = false)
    {
        const unsigned bit = pip ? 2u : 1u;
        // No PiP view since the last main view: the lens is closed, its names are over.
        const unsigned gone = !pip && !pipSeen_ ? 3u : bit;
        pipSeen_ = pip;
        for (const char* name : now_)
        {
            unsigned& views = active_[name];
            if (!views)
                log(name, true);
            views |= bit;
        }
        for (auto it = active_.begin(); it != active_.end();)
        {
            // The early terrain refusal never evaluated the other settings.
            if (terrainOnly && it->first != "terrain_parallax" && it->first != "terrain_parallax_reload")
            {
                ++it;
                continue;
            }
            bool here = false;
            for (const char* name : now_)
                here = here || it->first == name;
            it->second &= ~(here ? gone & ~bit : gone);
            if (it->second)
                ++it;
            else
            {
                log(it->first.c_str(), false);
                it = active_.erase(it);
            }
        }
    }

private:
    std::map<std::string, unsigned> active_; // name -> views it is on in
    std::vector<const char*> now_;
    const char* drop_ = nullptr;
    bool interactive_ = false, pipSeen_ = false;
};
}
