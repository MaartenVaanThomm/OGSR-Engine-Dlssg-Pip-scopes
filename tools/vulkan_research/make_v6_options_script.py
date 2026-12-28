"""Interactive Vulkan V6 options run: one actor-update hook that changes settings and waits for frames after
each change. check_v6_options.py reads the result from the game log. Loose override for a disposable install.
usage: make_v6_options_script.py <the install's bind_stalker.script> <output scripts directory> <part R|A|B1|B2|G> <ltx>...
       make_v6_options_script.py --list <ltx>...     (prints the video entries and the values each is set to)
The restore value of a setting is its line in the first ltx that has one. Part R is the level restart alone, run
first. N7OPT_FROM=<entry> skips the entries
before it (to resume after a lost picture).
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker B
"""
import os
import re
import sys
from pathlib import Path

# Vanilla's actor update; the loose scripts of other installs keep this head.
ANCHOR = re.compile(rb'function actor_binder:update\(delta\)\s+object_binder\.update\(self, delta\)')
BOOL = None  # on/off
# Every video options_item of ui_mm_opt.xml (tabs "video" and "video advanced"):
# (entry, values offered or BOOL, XML depend, how). Slider values are the two ends of the console range.
# Value lists are from xrRender_console.cpp / xr_ioc_cmd.cpp; None as "how" means the run changes it.
ENTRIES = [
    ('ssfx_gamma', ['0.5', '1.5'], '', None),
    ('ssfx_saturation', ['0.5', '1.5'], '', None),
    ('ssfx_exposure', ['0.5', '1.5'], '', None),
    ('r_fps_lock', ['fpslock60', 'fpslock120', 'fpslock144', 'fpslock240', 'nofpslock'], '', None),
    ('fov', ['5', '140'], '', None),
    ('hud_fov', ['0.1', '1'], '', None),
    ('r__smap_cascade0_size', ['1024x1024', '1536x1536', '2048x2048', '2560x2560', '3072x3072', '4096x4096'], '', None),
    ('cam_inert', ['0', '0.99'], '', None),
    ('r2_sun_details', BOOL, '', None),
    ('r2_sun_lumscale', ['-1', '3'], '', None),
    ('r2_sun_lumscale_amb', ['0', '3'], '', None),
    ('r2_sun_lumscale_hemi', ['0', '3'], '', None),
    ('r__tf_mipbias', ['-3', '3'], '', None),
    ('r2_tonemap', BOOL, '', None),
    ('r2_tonemap_middlegray', ['0', '2'], '', None),
    ('rs_vis_distance', ['0.4', '1.1'], '', None),
    ('r__geometry_lod', ['0.5', '3'], '', None),
    ('r__dyn_opt_dist', ['100', '1000'], '', None),
    ('r__detail_density', ['0.2', '0.9'], '', None),
    ('r__detail_radius', ['70', '300'], '', None),
    ('r__detail_scale', ['0.7', '1.5'], '', None),
    ('r__tf_aniso', ['1', '16'], '', None),
    ('r2_sun_quality', ['st_opt_low', 'st_opt_medium', 'st_opt_high', 'st_opt_ultra', 'st_opt_extreme'], '', None),
    ('r3_dynamic_wet_surfaces', BOOL, '', None),
    ('r3_volumetric_smoke', BOOL, '', None),
    ('r2_slight_fade', ['0.2', '2'], '', None),
    ('ai_use_torch_dynamic_lights', BOOL, '', None),
    ('r2_ls_squality', ['0.5', '3'], '', None),
    ('ssfx_wpn_dof_2', ['0', '1'], '', None),
    ('r2_mblur', ['0', '1'], '', None),
    ('r_3dss_scale_factor', ['1', '2.5'], '', None),
    ('r2_rain_drops', BOOL, '', None),
    ('r2_mask', BOOL, '', None),
    ('r_lens_flare', BOOL, '', None),
    ('r2_visor_refl', BOOL, '', None),
    ('g_actor_shadow', BOOL, '', None),
    ('r_sslr_enable', BOOL, '', None),
    ('r_terrain_parallax_enable', BOOL, '', 'part A (switched in play, on at level load, reload)'),
    ('r_mt_texload', BOOL, '', None),
    ('vid_mode', ['1920x1080', '1280x720'], '', None),  # two of the display's list
    ('r_aa_mode', ['st_opt_off', 'st_opt_dlss', 'st_opt_fsr3', 'st_opt_taa', 'st_opt_smaa'], 'vid', None),
    ('r_aa_dlss_quality', ['st_opt_dlaa', 'st_opt_dlss_quality', 'st_opt_dlss_balanced', 'st_opt_dlss_performance',
                           'st_opt_dlss_ultra_performance'], 'vid', None),
    ('r_aa_dlss_preset', ['st_opt_dlss_default', 'st_opt_dlss_f', 'st_opt_dlss_j', 'st_opt_dlss_k',
                          'st_opt_dlss_l', 'st_opt_dlss_m'], 'vid', None),
    ('r_aa_fsr3_quality', ['st_opt_fsr3_native_aa', 'st_opt_fsr3_quality', 'st_opt_fsr3_balanced',
                           'st_opt_fsr3_performance', 'st_opt_fsr3_ultra_performance'], 'vid', None),
    ('r_aa_cas', ['0', '1'], 'vid', None),
    ('rs_v_sync', BOOL, 'vid', None),
    ('r_sunshafts_mode', ['st_opt_off', 'volumetric', 'ss_ogse', 'ss_manowar', 'combined_ogse',
                          'combined_manowar'], 'vid', None),
    ('g_dof_reload', BOOL, 'vid', None),
    ('g_dof_zoom', BOOL, 'vid', None),
    ('r2_mblur_enable', BOOL, 'vid', None),
    ('r2_volumetric_lights', BOOL, 'vid', None),
    ('r4_enable_tessellation', BOOL, 'vid', None),
    ('r2_steep_parallax', BOOL, '', None),
    ('r2_detail_bump', BOOL, '', None),
    ('_preset', ['Minimum', 'Low', 'High', 'Extreme'], '', None),
    ('texture_lod', [], 'restart', 'not run: depend="restart"'),
    ('r_ao_mode', ['st_gtao', 'st_ssdo'], 'restart', 'not run: depend="restart"'),
    ('r2_ssao', ['st_opt_off', 'st_opt_low', 'st_opt_medium', 'st_opt_high'], 'restart',
     'not run: depend="restart" (part A sets it in play for ambient_occlusion)'),
    ('r3_msaa_alphatest', [], 'restart', 'not run: depend="restart"; no console command in this build'),
    ('r3_msaa', [], 'vid', 'no console command in this build'),
    ('r3_msaa_opt', [], 'vid', 'no console command in this build'),
    ('r2_soft_water', [], 'vid', 'no console command in this build'),
    ('r2_soft_particles', [], 'vid', 'no console command in this build'),
    ('rs_refresh_60hz', [], 'vid', 'no console command in this build'),
    ('r2_sun', [], '', 'no console command in this build'),
    ('r1_detail_textures', [], '', 'no console command in this build'),
    ('r2_sun_near', [], '', 'no console command in this build'),
    ('r2_sun_far', [], '', 'no console command in this build'),
    ('r2_sun_near_border', [], '', 'no console command in this build'),
    ('g_3d_scopes_fps_factor', [], '', 'no console command in this build'),
    ('renderer', [], '', 'not run: the menu does not create this control'),
    ('rs_fullscreen', BOOL, '', 'not run: exclusive fullscreen takes the screen from the owner'),
    ('rs_always_active', BOOL, '', 'not run: off pauses a background window, the run would stall'),
]
# Their shaders are compiled at level load, so each value also needs a save load to show.
RELOAD = {'r4_enable_tessellation', 'r2_steep_parallax', 'r2_detail_bump'}
LAST = ['r4_enable_tessellation', 'r2_steep_parallax', 'r2_detail_bump', '_preset']

# Part A: (label, commands on, commands off). Each switches one refused name on in play and off again.
TOGGLES = [
    ('ssfx_lut', ['ssfx_lut (0.5,0,0,0)'], ['ssfx_lut (0,0,0,0)']),
    ('visor', ['r2_visor_refl_control on', 'r2_visor_refl on'], ['r2_visor_refl', 'r2_visor_refl_control']),
    ('gas_mask', ['r2_mask_control on', 'r2_mask on'], ['r2_mask', 'r2_mask_control']),
    ('night_vision', ['r_pnv_mode 1'], ['r_pnv_mode 0']),
    ('heat_vision', ['r_pnv_mode 2'], ['r_pnv_mode 0']),
    ('rain_drops', ['r2_rain_drops_control on', 'r2_rain_drops on'], ['r2_rain_drops', 'r2_rain_drops_control']),
    ('motion_blur', ['r2_mblur_enable on'], ['r2_mblur_enable']),
    ('sky_debanding', ['ssfx_sky_debanding on'], ['ssfx_sky_debanding']),
    ('indirect_light', ['ssfx_indirect_light on'], ['ssfx_indirect_light']),
    ('old_style_flare', ['r_lens_flare on', 'r_lens_flare_mode old_style_flare'], ['r_lens_flare_mode', 'r_lens_flare']),
    ('sun_details', ['r2_sun_details on'], ['r2_sun_details']),
    ('volumetric_lights', ['r2_volumetric_lights on'], ['r2_volumetric_lights']),
    ('sunshafts_volumetric', ['r_sunshafts_mode volumetric'], ['r_sunshafts_mode']),
    ('sunshafts_manowar', ['r_sunshafts_mode ss_manowar'], ['r_sunshafts_mode']),
    ('anti_aliasing', ['r_aa_mode st_opt_taa'], ['r_aa_mode']),
    ('ambient_occlusion', ['r2_ssao st_opt_low'], ['r2_ssao']),
    ('ssfx_shadows', ['ssfx_shadows_enable on'], ['ssfx_shadows_enable']),
    ('ssfx_sss', ['ssfx_sss_enable on'], ['ssfx_sss_enable']),
    # On in the baseline: switched off first, so that the name stops and appears again.
    ('volumetric_smoke', ['r3_volumetric_smoke off'], ['r3_volumetric_smoke']),
    ('height_fog_off', ['ssfx_height_fog off'], ['ssfx_height_fog on']),
]


def read_ltx(paths):
    values = {}
    for path in paths:
        for line in Path(path).read_text(encoding='utf-8', errors='replace').splitlines():
            name, _, value = line.partition(' ')
            if value:
                values.setdefault(name, value.strip())
    return values


def original(values, name):
    # A command without its value (TOGGLES "off") means: back to the baseline, off when the ltx has no line.
    return values.get(name, 'off')


def full(values, command):
    return command if ' ' in command else f'{command} {original(values, command)}'


def offered(values, name, choices):
    if choices is BOOL:
        return ['off' if original(values, name) == 'on' else 'on']
    same = original(values, name)
    def equal(value):
        try:
            return float(value) == float(same)
        except ValueError:
            return value == same
    return [value for value in choices if not equal(value)]


def steps(part, values, start=''):
    out = [('wait', '', 20), ('cmd', 'g_god on', 1), ('save', 'save n7opt', 8)]

    def entry(name):
        out.append(('mark', name, 0))

    def cmd(command, seconds=4):
        out.append(('cmd', command, seconds))

    def load():
        out.append(('load', 'start server(n7opt/single/alife/load) client(localhost)', 10))

    if part == 'R':
        entry('level_restart')
        load()
    elif part == 'G':
        # Started with rs_detail off in the run's ltx.
        def density(value):
            cmd(f'r__detail_density {value}', 6)
        entry('grass_off_at_start')
        out.append(('read', 'rs_detail', 6))
        cmd('rs_detail on', 6)
        entry('grass_off_in_play')
        cmd('rs_detail off', 6)
        cmd('rs_detail on', 6)
        entry('grass_fraction')
        cmd('ssfx_grass_interactive (1, 8.5, 2000, 1)', 6)
        cmd(f"ssfx_grass_interactive {original(values, 'ssfx_grass_interactive')}", 6)
        entry('grass_density')
        density('0.2')
        density(original(values, 'r__detail_density'))
    elif part == 'A':
        for name, on, off in TOGGLES:
            entry(name)
            for command in on:
                cmd(full(values, command))
            for command in off:
                cmd(full(values, command))
        # The modes the night-vision key would reach need an outfit; the variable is set instead.
        entry('pnv_modes')
        for mode in ('1', '2', '3', '0'):
            cmd(f'r_pnv_mode {mode}', 6)
        entry('parallax_in_play')
        cmd('r_terrain_parallax_enable on', 6)
        cmd('r_terrain_parallax_enable off', 6)
        entry('parallax_at_load')
        cmd('r_terrain_parallax_enable on')
        load()
        cmd('r_terrain_parallax_enable off', 6)
        load()
    else:
        table = {e[0]: e for e in ENTRIES if e[3] is None}
        if part == 'B1':
            names = [n for n, e in table.items() if e[2] == '' and n not in LAST and n != 'vid_mode']
        else:
            names = ['vid_mode'] + [n for n, e in table.items() if e[2] == 'vid' and n not in LAST] + LAST
        if start:
            names = names[names.index(start):]
        for name in names:
            _, choices, depend, _ = table[name]
            entry(name)
            vid = depend == 'vid' or name in ('vid_mode', '_preset')
            targets = offered(values, name, choices)
            # A preset changes many settings and is not undone; Default goes last.
            back = ['Default'] if name == '_preset' else [original(values, name)]
            for value in targets + back:
                # vid_restart follows vid_mode on the next update: a pause between them is play time.
                cmd(f'{name} {value}', 0 if name == 'vid_mode' else 2 if vid else 4)
                if vid:
                    out.append(('vid', 'vid_restart', 6))
                if name in RELOAD:
                    load()
        if part == 'B1' and not start:
            entry('texture_filter')
            for name, value in (('r__tf_aniso', '4'), ('r__tf_mipbias', '-1')):
                cmd(f'{name} {value}', 6)
            for name in ('r__tf_aniso', 'r__tf_mipbias'):
                cmd(f'{name} {original(values, name)}', 6)
    out.append(('quit', 'quit', 0))
    return out


HOOK = '''
local n7_flag = "_appdata_\\\\n7opt.flag"
local n7_steps = {
%s
}
local n7_i, n7_t0, n7_n, n7_entry = nil, nil, 0, "start"
local function n7_read()
	local f = io.open(n7_flag, "r")
	if not f then return 1 end
	local s = f:read("*l")
	f:close()
	return tonumber(s) or 1
end
local function n7_write(i)
	local f = io.open(n7_flag, "w")
	f:write(tostring(i))
	f:close()
end
-- The entry a state loaded mid-entry belongs to.
local function n7_entry_at(i)
	for k = i, 1, -1 do
		if n7_steps[k][1] == "mark" then return n7_steps[k][2] end
	end
	return "start"
end
-- r_terrain_parallax_enable read again around the restart of the entry that depends on it.
local function n7_reread(at)
	if n7_entry == "parallax_at_load" then
		local name = "r_terrain_parallax_enable"
		log1("N7OPT reread " .. n7_entry .. " " .. at .. " " .. name .. " " .. tostring(get_console():get_string(name)))
	end
end
-- One actor update per frame. A step acts once and then lasts its seconds and at least 10 updates.
function n7_game_step()
	if not n7_i then
		n7_i = n7_read()
		n7_entry = n7_entry_at(n7_i)
		-- A state created by a load still owes that step its wait.
		if n7_i > 1 and n7_steps[n7_i - 1] and n7_steps[n7_i - 1][1] == "load" then
			n7_t0, n7_n, n7_i = os.clock(), 0, n7_i - 1
			log1("N7OPT loaded " .. n7_entry)
			n7_reread("after_upload")
		end
	end
	local step = n7_steps[n7_i]
	if not step then return end
	local kind, text, seconds = step[1], step[2], step[3]
	if not n7_t0 then
		n7_t0, n7_n = os.clock(), 0
		if kind == "mark" then
			n7_entry = text
			log1("N7OPT entry " .. text)
		elseif kind == "read" then
			log1("N7OPT read " .. n7_entry .. " " .. text)
		elseif kind == "load" then
			-- A save load on the same level keeps the loaded level, and with it the shaders it was built
			-- with. Leaving and starting it again rebuilds them.
			log1("N7OPT load " .. n7_entry)
			n7_write(n7_i + 1)
			get_console():execute("disconnect")
			n7_reread("before_start")
			get_console():execute(text)
			return
		elseif kind ~= "wait" then
			if kind == "quit" then log1("N7OPT done") else log1("N7OPT set " .. n7_entry .. " " .. text) end
			n7_write(n7_i + 1)
			get_console():execute(text)
		end
	end
	n7_n = n7_n + 1
	if seconds > 0 and (os.clock() - n7_t0 < seconds or n7_n < 10) then return end
	-- What the console holds now: the check that the command really changed the setting.
	if kind == "cmd" or kind == "read" then
		local name = string.match(text, "^%%S+")
		log1("N7OPT value " .. n7_entry .. " " .. name .. " " .. tostring(get_console():get_string(name)))
	end
	n7_i, n7_t0 = n7_i + 1, nil
	n7_write(n7_i)
end
'''


def hook(sequence):
    return HOOK % '\n'.join(f'\t{{"{kind}", "{text}", {seconds}}},' for kind, text, seconds in sequence)


def patch(script, code):
    """The actor script with the hook put first and called once per actor update."""
    found = list(ANCHOR.finditer(script))
    if len(found) != 1:
        raise ValueError('bind_stalker.script: actor_binder:update anchor not found exactly once')
    end = found[0].end()
    # Hook first: vanilla can end in "/** ... /**/", which our LuaJIT never closes (lj_lex.c), so text after it is not run.
    return code + b'\r\n' + script[:end] + b'\r\n\tn7_game_step()' + script[end:]


def listing(values):
    lines = ['| entry | depend | restore value | values set | how |', '|---|---|---|---|---|']
    for name, choices, depend, how in ENTRIES:
        shown = 'on/off' if choices is BOOL else ', '.join(offered(values, name, choices)) if choices else '-'
        lines.append(f'| {name} | {depend or "-"} | {values.get(name, "-")} | {shown} | {how or "run"} |')
    return '\n'.join(lines)


def main(argv):
    if argv[1] == '--list':
        print('Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker B\n')
        print(listing(read_ltx(argv[2:])))
        return
    source, out_dir, part, *ltx = argv[1:]
    script = Path(source).read_bytes()
    code = hook(steps(part, read_ltx(ltx), os.environ.get('N7OPT_FROM', ''))).encode()
    Path(out_dir, 'bind_stalker.script').write_bytes(patch(script, code))
    Path(out_dir, 'n7opt_hook.lua').write_bytes(code)


if __name__ == '__main__':
    main(sys.argv)
