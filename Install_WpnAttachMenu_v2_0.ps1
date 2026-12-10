# Install_WpnAttachMenu_v2_0.ps1
# Aktualizacja v2.0 moda "Menu Dodatkow Broni w Locie" (styl Crysis 2 + Walkable Menu + Zebatka Ustawien).
#
# Zmiany w v2.0:
#   - Kompaktowe, podluzne kafelki (58 px wysokosci) z mala ikonka i bocznymi znacznikami [1] [2] [3]
#   - Kolejnosc i pozycje jak w Crysis 2: [1] LUFA (tlumik), [2] POD LUFA (granatnik), [3] CELOWNIK (luneta)
#   - Brak statystyk po lewej i brak dolnego paska - czysta ikonka zebatki w prawym dolnym rogu rozwijajaca ustawienia
#   - Pelna integracja z patchem silnika C++ (SetAllowMovement + SetWeaponInspectPose)

$ErrorActionPreference = "Stop"

$repo     = "C:\Users\Maarten\OGSR-Fork"
$gameRoot = "E:\SteamLibrary\steamapps\common\STALKER Shadow of Chernobyl"
$scrDir   = Join-Path $gameRoot "gamedata\scripts"
$miscDir  = Join-Path $gameRoot "gamedata\config\misc"
$extPath  = Join-Path $scrDir "_custom_ext.script"
$modPath  = Join-Path $scrDir "wpn_attach_menu.script"
$cfgPath  = Join-Path $miscDir "wpn_attach_menu.ltx"

if (-not (Test-Path -LiteralPath $scrDir))  { throw "Brak katalogu skryptow gry: $scrDir" }
if (-not (Test-Path -LiteralPath $extPath)) { throw "Brak pliku hooka: $extPath" }
if (-not (Test-Path -LiteralPath $miscDir)) { New-Item -ItemType Directory -Path $miscDir -Force | Out-Null }

$encRaw  = [System.Text.Encoding]::GetEncoding(28591)
$enc1250 = [System.Text.Encoding]::GetEncoding(1250)

# 1. Datowany backup + Restore_Backup.ps1
$stamp     = Get-Date -Format "yyyyMMdd_HHmmss"
$backupDir = Join-Path $repo ("Backups\WpnAttachMenu_v2_0_" + $stamp)
New-Item -ItemType Directory -Path $backupDir -Force | Out-Null

Copy-Item -LiteralPath $extPath -Destination (Join-Path $backupDir "_custom_ext.script") -Force
if (Test-Path -LiteralPath $modPath) { Copy-Item -LiteralPath $modPath -Destination (Join-Path $backupDir "wpn_attach_menu.script") -Force }
if (Test-Path -LiteralPath $cfgPath) { Copy-Item -LiteralPath $cfgPath -Destination (Join-Path $backupDir "wpn_attach_menu.ltx") -Force }

$restoreCode = @"
# Restore_Backup.ps1 - Przywraca stan sprzed aktualizacji WpnAttachMenu v2.0 ($stamp)
`$ErrorActionPreference = "Stop"
`$src = Split-Path -Parent `$MyInvocation.MyCommand.Path
Copy-Item -LiteralPath (Join-Path `$src "_custom_ext.script") -Destination "$extPath" -Force
if (Test-Path -LiteralPath (Join-Path `$src "wpn_attach_menu.script")) { Copy-Item -LiteralPath (Join-Path `$src "wpn_attach_menu.script") -Destination "$modPath" -Force }
if (Test-Path -LiteralPath (Join-Path `$src "wpn_attach_menu.ltx"))    { Copy-Item -LiteralPath (Join-Path `$src "wpn_attach_menu.ltx")    -Destination "$cfgPath" -Force }
Write-Host "[OK] Przywrocono backup sprzed WpnAttachMenu v2.0 ($stamp)." -ForegroundColor Yellow
"@
[System.IO.File]::WriteAllText((Join-Path $backupDir "Restore_Backup.ps1"), ($restoreCode -replace "`r?`n", "`r`n"), [System.Text.Encoding]::ASCII)
Write-Host "[BACKUP] Zapisano w: $backupDir" -ForegroundColor Cyan

# 2. Konfiguracja misc\wpn_attach_menu.ltx (zachowuje Twoj klawisz i tryb)
if (-not (Test-Path -LiteralPath $cfgPath)) {
    $cfgContent = @'
; Konfiguracja menu dodatkow broni w locie (wpn_attach_menu.script)
; Mozesz zmieniac klawisz i tryb tutaj albo przez ikonke zebatki w prawym dolnym rogu.
[wpn_attach_menu]
key         = DIK_B
hold_mode   = true
play_sounds = true
show_empty  = false
'@
    [System.IO.File]::WriteAllText($cfgPath, ($cfgContent -replace "`r?`n", "`r`n") + "`r`n", [System.Text.Encoding]::ASCII)
    Write-Host "[OK] Zapisano $cfgPath" -ForegroundColor Green
} else {
    Write-Host "[INFO] Zachowano istniejacy plik konfiguracji: $cfgPath" -ForegroundColor DarkCyan
}

# 3. Zapis wpn_attach_menu.script (v2.0) z polskimi znakami w Windows-1250
$luaTemplate = @'
-- wpn_attach_menu.script (v2.0 - Crysis 2 Style + Walkable Menu + Settings Gear)
-- Menu szybkiej wymiany dodatkow broni w locie dla OGSR-Engine
-- Wspolpracuje z patchem C++ (Apply_CrysisPose_WalkableMenu.ps1):
--   - Odblokowuje WYLACZNIE ruch (WASD, kucanie, skok, sprint) przy zablokowanej kamerze i strzale
--   - Plynna poza broni 3D w stylu Crysis 2 (SetWeaponInspectPose)
--   - Dziala bezpiecznie rowniez bez patcha C++ (dzieki pcall)
-- Uklad w stylu Crysis 2:
--   [1] LUFA (gora, przy wylocie lufy)       -> Tlumik
--   [2] POD LUF{A} (ciut nizej pod lufa)     -> Granatnik
--   [3] CELOWNIK (okolice spustu/komory)     -> Celownik (+ strzalki < > przy wielu celownikach)
--   Prawy dolny rog: dyskretna ikonka zebatki/ustawien rozwijajaca konfiguracje klawisza i trybu.
-- Konfiguracja: gamedata\config\misc\wpn_attach_menu.ltx
-- Hook: gamedata\scripts\_custom_ext.script -> on_add_actor() -> wpn_attach_menu.start()

local CFG_REL_PATH = "misc\\wpn_attach_menu.ltx"
local CFG_SECTION  = "wpn_attach_menu"

local PSTOR_KEY    = "wpn_attach_key"
local PSTOR_HOLD   = "wpn_attach_hold"
local PSTOR_EMPTY  = "wpn_attach_empty"

local cfg = {
	key_name    = "DIK_B",
	key_dik     = DIK_keys.DIK_B,
	hold_mode   = true,
	play_sounds = true,
	show_empty  = false,
}

-- Stany CHudItem / CWeapon (HudItem.h) blokujace montaz w trakcie animacji
local BUSY_STATES = {
	[3]  = true, -- eReload
	[4]  = true, -- eShowing
	[5]  = true, -- eHiding
	[6]  = true, -- eHidden
	[7]  = true, -- eMisfire
	[9]  = true, -- eSwitch (przelaczanie granatnika)
	[13] = true, -- eDeviceSwitch
}

-- Bezpieczna konwersja kodow DIK <-> nazwy klawiszy przez funkcje silnika (DIK_keys jest userdata)
local function resolve_key_name(name)
	if type(name) ~= "string" or name == "" then return nil end
	local ok1, v1 = pcall(function() return DIK_keys[name] end)
	if ok1 and type(v1) == "number" and v1 > 0 then return v1 end
	if keyname_to_dik then
		local ok2, v2 = pcall(keyname_to_dik, name)
		if ok2 and type(v2) == "number" and v2 > 0 then return v2 end
		if string.sub(name, 1, 4) == "DIK_" then
			local base = string.sub(name, 5)
			local ok3, v3 = pcall(keyname_to_dik, "k" .. base)
			if ok3 and type(v3) == "number" and v3 > 0 then return v3 end
			local ok4, v4 = pcall(keyname_to_dik, "k" .. string.lower(base))
			if ok4 and type(v4) == "number" and v4 > 0 then return v4 end
		end
	end
	local num = tonumber(name)
	if num and num > 0 then return num end
	return nil
end

local function dik_to_config_name(dik)
	if not dik or dik <= 0 or dik >= 256 then return nil end
	if dik_to_keyname then
		local ok, kn = pcall(dik_to_keyname, dik)
		if ok and type(kn) == "string" and kn ~= "" then
			local low = string.lower(kn)
			if string.find(low, "mouse") then return nil end
			local clean = string.upper(string.gsub(kn, "^k", ""))
			local cand = "DIK_" .. clean
			local ok2, v2 = pcall(function() return DIK_keys[cand] end)
			if ok2 and v2 == dik then
				return cand
			end
			return kn
		end
	end
	return tostring(dik)
end

local function dik_label(dik, fallback_name)
	if dik and dik > 0 and dik_to_keyname then
		local ok, kn = pcall(dik_to_keyname, dik)
		if ok and type(kn) == "string" and kn ~= "" then
			return string.upper(string.gsub(kn, "^k", ""))
		end
	end
	local n = fallback_name or "DIK_B"
	n = string.gsub(n, "^DIK_", "")
	n = string.gsub(n, "^k", "")
	return string.upper(n)
end

local function is_key_down(dik)
	if not dik or dik <= 0 then return false end
	local v = key_state(dik)
	return v == true or (type(v) == "number" and v ~= 0)
end

local function safe_call(obj, method, ...)
	if not obj then return false, nil end
	local fn = obj[method]
	if type(fn) ~= "function" then return false, nil end
	return pcall(fn, obj, ...)
end

local function get_ui_event(name)
	local ok, val = pcall(function() return ui_events[name] end)
	if ok and val ~= nil then return val end
	return nil
end

local function set_orig_rect(st, x, y, w, h)
	local ok = pcall(function() st:SetOriginalRect(x, y, w, h) end)
	if not ok and Frect then
		pcall(function() st:SetOriginalRect(Frect():set(x, y, x + w, y + h)) end)
	end
end

local function set_v_center(st)
	pcall(function()
		if CGameFont and CGameFont.valCenter then
			st:SetVTextAlign(CGameFont.valCenter)
		end
	end)
end

-- ---------------------------------------------------------------------------
-- Konfiguracja: odczyt/zapis misc\wpn_attach_menu.ltx + pstor aktora
-- ---------------------------------------------------------------------------
local function load_cfg()
	cfg.key_name    = "DIK_B"
	cfg.key_dik     = DIK_keys.DIK_B
	cfg.hold_mode   = true
	cfg.play_sounds = true
	cfg.show_empty  = false

	local ok_ini, ini = pcall(ini_file, CFG_REL_PATH)
	if ok_ini and ini and ini:section_exist(CFG_SECTION) then
		if ini:line_exist(CFG_SECTION, "key") then
			local kn = ini:r_string(CFG_SECTION, "key")
			local kd = resolve_key_name(kn)
			if kd then
				cfg.key_name = kn
				cfg.key_dik  = kd
			end
		end
		if ini:line_exist(CFG_SECTION, "hold_mode") then
			cfg.hold_mode = ini:r_bool(CFG_SECTION, "hold_mode")
		end
		if ini:line_exist(CFG_SECTION, "play_sounds") then
			cfg.play_sounds = ini:r_bool(CFG_SECTION, "play_sounds")
		end
		if ini:line_exist(CFG_SECTION, "show_empty") then
			cfg.show_empty = ini:r_bool(CFG_SECTION, "show_empty")
		end
	end

	if db.actor and xr_logic and xr_logic.pstor_retrieve then
		local pk = xr_logic.pstor_retrieve(db.actor, PSTOR_KEY, nil)
		local pd = resolve_key_name(pk)
		if pd then
			cfg.key_name = pk
			cfg.key_dik  = pd
		end
		local ph = xr_logic.pstor_retrieve(db.actor, PSTOR_HOLD, nil)
		if type(ph) == "number" then
			cfg.hold_mode = (ph ~= 0)
		end
		local pe = xr_logic.pstor_retrieve(db.actor, PSTOR_EMPTY, nil)
		if type(pe) == "number" then
			cfg.show_empty = (pe ~= 0)
		end
	end
end

local function save_cfg()
	if db.actor and xr_logic and xr_logic.pstor_store then
		pcall(xr_logic.pstor_store, db.actor, PSTOR_KEY, cfg.key_name)
		pcall(xr_logic.pstor_store, db.actor, PSTOR_HOLD, cfg.hold_mode and 1 or 0)
		pcall(xr_logic.pstor_store, db.actor, PSTOR_EMPTY, cfg.show_empty and 1 or 0)
	end

	pcall(function()
		if not io or not io.open or not getFS then return end
		local fs = getFS()
		local full_path = fs:update_path("$game_config$", CFG_REL_PATH)
		if not full_path or full_path == "" then return end
		local f = io.open(full_path, "w")
		if not f then return end
		f:write("; Konfiguracja menu dodatkow broni w locie (wpn_attach_menu.script)\n")
		f:write("; Mozesz zmieniac klawisz i tryb tutaj albo przez ikonke zebatki w prawym dolnym rogu.\n")
		f:write("[" .. CFG_SECTION .. "]\n")
		f:write("key         = " .. tostring(cfg.key_name) .. "\n")
		f:write("hold_mode   = " .. (cfg.hold_mode and "true" or "false") .. "\n")
		f:write("play_sounds = " .. (cfg.play_sounds and "true" or "false") .. "\n")
		f:write("show_empty  = " .. (cfg.show_empty and "true" or "false") .. "\n")
		f:close()
	end)
end

-- ---------------------------------------------------------------------------
-- Pomocniki gry: dzwieki, nazwy, ikony, ramki 4-krawedziowe, ikonka zebatki
-- ---------------------------------------------------------------------------
local function play_ui_sound(kind)
	if not cfg.play_sounds then return end
	local candidates = (kind == "attach")
		and { "interface\\inv_attach_addon", "weapons\\generic_checkout" }
		or  { "interface\\inv_detach_addon", "weapons\\generic_checkout" }

	local fs = getFS and getFS() or nil
	for _, snd_path in ipairs(candidates) do
		local exists = true
		if fs then
			exists = (fs:exist("$game_sounds$", snd_path .. ".ogg") ~= nil)
		end
		if exists then
			local ok = pcall(function()
				local snd = sound_object(snd_path)
				if snd and db.actor then
					snd:play_no_feedback(db.actor, sound_object.s2d, 0, vector(), 1.0)
				end
			end)
			if ok then return end
		end
	end
end

local function get_item_display_name(section)
	if not section or section == "" then return "" end
	local sini = system_ini()
	if not sini or not sini:section_exist(section) then return section end
	local key = nil
	if sini:line_exist(section, "inv_name_short") then
		key = sini:r_string(section, "inv_name_short")
	elseif sini:line_exist(section, "inv_name") then
		key = sini:r_string(section, "inv_name")
	end
	if key and key ~= "" then
		local tr = game.translate_string(key)
		if tr and tr ~= "" then return tr end
	end
	return section
end

local function get_icon_grid(section)
	local sini = system_ini()
	if not sini or not section or not sini:section_exist(section) then return nil end
	if not sini:line_exist(section, "inv_grid_x") then return nil end
	return {
		x = sini:r_u32(section, "inv_grid_x"),
		y = sini:r_u32(section, "inv_grid_y"),
		w = sini:r_u32(section, "inv_grid_width"),
		h = sini:r_u32(section, "inv_grid_height"),
	}
end

local function get_aspect_kx()
	local dev = device()
	if not dev or dev.width <= 0 or dev.height <= 0 then return 0.75 end
	local kx = (dev.height / dev.width) * (4.0 / 3.0)
	if kx < 0.45 then kx = 0.45 end
	if kx > 1.20 then kx = 1.20 end
	return kx
end

local function split_csv(str)
	local out = {}
	if not str or str == "" then return out end
	for tok in string.gmatch(str, "[^,%s]+") do
		table.insert(out, tok)
	end
	return out
end

local function get_inv_item_ptr(obj)
	if not obj then return nil end
	local ok, ptr = safe_call(obj, "get_inventory_item")
	if ok and ptr then return ptr end
	return obj
end

local function make_rect_static(parent, x, y, w, h, tex, argb)
	local st = CUIStatic()
	st:SetAutoDelete(true)
	st:Init(x, y, w, h)
	st:InitTexture(tex)
	st:SetStretchTexture(true)
	if argb then
		st:SetColor(argb)
	end
	parent:AttachChild(st)
	return st
end

local function make_border4(parent, x, y, w, h, thick, tex, argb)
	local t = thick or 1
	return {
		thick = t,
		top   = make_rect_static(parent, x,         y,         w, t, tex, argb),
		bot   = make_rect_static(parent, x,         y + h - t, w, t, tex, argb),
		left  = make_rect_static(parent, x,         y + t,     t, math.max(1, h - 2 * t), tex, argb),
		right = make_rect_static(parent, x + w - t, y + t,     t, math.max(1, h - 2 * t), tex, argb),
	}
end

local function set_border4_rect(b, x, y, w, h)
	local t = b.thick
	b.top:Init(x,         y,         w, t)
	b.bot:Init(x,         y + h - t, w, t)
	b.left:Init(x,        y + t,     t, math.max(1, h - 2 * t))
	b.right:Init(x + w - t, y + t,   t, math.max(1, h - 2 * t))
end

local function set_border4_color(b, argb)
	b.top:SetColor(argb)
	b.bot:SetColor(argb)
	b.left:SetColor(argb)
	b.right:SetColor(argb)
end

local function show_border4(b, vis)
	b.top:Show(vis)
	b.bot:Show(vis)
	b.left:Show(vis)
	b.right:Show(vis)
end

-- Rysuje ostra, minimalistyczna ikonke zebatki z pikseli CUIStatic (zero brakujacych glifow i DDS!)
local function make_gear_glyph(parent, bx, by, bw, bh, kx, tex, col_fg, col_hole)
	local cx = bx + bw * 0.5
	local cy = by + bh * 0.5
	local parts = {}
	local function add_bar(ox, oy, w, h, col)
		local rx = math.floor(cx + ox * kx - (w * kx) * 0.5 + 0.5)
		local ry = math.floor(cy + oy - h * 0.5 + 0.5)
		local rw = math.max(1, math.floor(w * kx + 0.5))
		local rh = math.max(1, math.floor(h + 0.5))
		local st = make_rect_static(parent, rx, ry, rw, rh, tex, col)
		table.insert(parts, { st = st, is_hole = (col == col_hole) })
	end

	-- Krzyz zebow (gora/dol, lewo/prawo)
	add_bar(0, 0, 4, 18, col_fg)
	add_bar(0, 0, 18, 4, col_fg)
	-- 4 zeby skosne (przekatne)
	add_bar(-5, -5, 4, 4, col_fg)
	add_bar( 5, -5, 4, 4, col_fg)
	add_bar(-5,  5, 4, 4, col_fg)
	add_bar( 5,  5, 4, 4, col_fg)
	-- Pierscien korpusu zebatki
	add_bar(0, 0, 12, 12, col_fg)
	-- Ciemny otwor w srodku zebatki
	add_bar(0, 0, 6, 6, col_hole)

	return parts
end

local function set_gear_glyph_color(parts, col_fg, col_hole)
	for _, p in ipairs(parts) do
		p.st:SetColor(p.is_hole and col_hole or col_fg)
	end
end

-- Zbiera 3 sloty w kolejnosci Crysis 2:
--   [1] LUFA (tlumik)
--   [2] POD LUFA (granatnik)
--   [3] CELOWNIK (luneta)
local function inspect_weapon_addons(wpn_obj, pending_consumed)
	local res = {
		wpn_obj  = wpn_obj,
		wpn_name = get_item_display_name(wpn_obj:section()),
		slots    = {},
	}

	local ok_w, w  = safe_call(wpn_obj, "get_weapon")
	local ok_m, wm = safe_call(wpn_obj, "get_weapon_m")
	if not ok_w or not w or not ok_m or not wm then
		return nil
	end

	local sini = system_ini()
	local wsect = wpn_obj:section()
	local ok_fl, flags = safe_call(wpn_obj, "get_addon_flags")
	flags = (ok_fl and type(flags) == "number") and flags or 0

	local scope_list = {}
	local scope_seen = {}
	local function add_scope_sect(s)
		if s and s ~= "" and not scope_seen[s] and sini:section_exist(s) then
			scope_seen[s] = true
			table.insert(scope_list, s)
		end
	end
	if w.scope_status == 2 then
		local ok_sn, sn = pcall(function() return w.scope_name end)
		if ok_sn and sn then add_scope_sect(sn) end
		if sini:line_exist(wsect, "scope_names") then
			for _, s in ipairs(split_csv(sini:r_string(wsect, "scope_names"))) do
				add_scope_sect(s)
			end
		end
	end

	local sil_sect = nil
	if w.silencer_status == 2 then
		local ok_s, s = pcall(function() return w.silencer_name end)
		if ok_s and s and s ~= "" then sil_sect = s end
	end

	local gl_sect = nil
	if w.grenade_launcher_status == 2 then
		local ok_g, g = pcall(function() return w.grenade_launcher_name end)
		if ok_g and g and g ~= "" then gl_sect = g end
	end

	local now = time_global()
	local bag_by_sect = {}
	if db.actor then
		db.actor:iterate_inventory(function(_, item)
			if not item then return end
			local id = item:id()
			if pending_consumed and pending_consumed[id] and pending_consumed[id] > now then
				return
			end
			local s = item:section()
			if not bag_by_sect[s] then
				bag_by_sect[s] = {}
			end
			table.insert(bag_by_sect[s], item)

			if w.scope_status == 2 then
				local ok_is, is_sc = safe_call(item, "is_scope")
				if ok_is and is_sc and not scope_seen[s] then
					local iptr = get_inv_item_ptr(item)
					local ok_ca, can_a = safe_call(wm, "can_attach_addon", iptr)
					if ok_ca and can_a then
						add_scope_sect(s)
					end
				end
			end
		end, db.actor)
	end

	-- [1] LUFA -> Tlumik
	local sil_slot = {
		id         = "silencer",
		hotkey     = "1",
		title      = "LUFA",
		status     = w.silencer_status or 0,
		attached   = false,
		attached_s = nil,
		candidates = {},
	}
	if sil_slot.status == 2 and sil_sect then
		local ok_cd, can_d = safe_call(wm, "can_detach_addon", sil_sect)
		if (ok_cd and can_d) or (bit_and(flags, 4) ~= 0) then
			sil_slot.attached   = true
			sil_slot.attached_s = sil_sect
		end
		local list = bag_by_sect[sil_sect]
		local cnt  = list and #list or 0
		table.insert(sil_slot.candidates, {
			sect  = sil_sect,
			count = cnt,
			obj   = (cnt > 0) and list[1] or nil,
		})
	end

	-- [2] POD LUFA -> Granatnik
	local gl_slot = {
		id         = "launcher",
		hotkey     = "2",
		title      = "POD LUF{A}",
		status     = w.grenade_launcher_status or 0,
		attached   = false,
		attached_s = nil,
		candidates = {},
	}
	if gl_slot.status == 2 and gl_sect then
		local ok_cd, can_d = safe_call(wm, "can_detach_addon", gl_sect)
		if (ok_cd and can_d) or (bit_and(flags, 2) ~= 0) then
			gl_slot.attached   = true
			gl_slot.attached_s = gl_sect
		end
		local list = bag_by_sect[gl_sect]
		local cnt  = list and #list or 0
		table.insert(gl_slot.candidates, {
			sect  = gl_sect,
			count = cnt,
			obj   = (cnt > 0) and list[1] or nil,
		})
	end

	-- [3] CELOWNIK -> Luneta
	local scope_slot = {
		id         = "scope",
		hotkey     = "3",
		title      = "CELOWNIK",
		status     = w.scope_status or 0,
		attached   = false,
		attached_s = nil,
		candidates = {},
	}
	if scope_slot.status == 2 then
		local ok_sn, cur_sn = pcall(function() return w.scope_name end)
		if ok_sn and cur_sn and cur_sn ~= "" then
			local ok_cd, can_d = safe_call(wm, "can_detach_addon", cur_sn)
			if (ok_cd and can_d) or (bit_and(flags, 1) ~= 0) then
				scope_slot.attached   = true
				scope_slot.attached_s = cur_sn
			end
		end
		for _, s in ipairs(scope_list) do
			local list = bag_by_sect[s]
			local cnt  = list and #list or 0
			table.insert(scope_slot.candidates, {
				sect  = s,
				count = cnt,
				obj   = (cnt > 0) and list[1] or nil,
			})
		end
	end

	res.slots[1] = sil_slot
	res.slots[2] = gl_slot
	res.slots[3] = scope_slot
	return res
end

-- ---------------------------------------------------------------------------
-- Okno UI w stylu Crysis 2: kompaktowe podluzne paski + zebatka ustawien
-- ---------------------------------------------------------------------------
local active_wnd   = nil
local wait_release = false
local started      = false

class "CUIWpnAttachMenu" (CUIScriptWnd)

function CUIWpnAttachMenu:__init() super()
	self.open_time        = time_global()
	self.closing          = false
	self.settings_open    = false
	self.rebinding        = false
	self.rebind_armed_at  = 0
	self.refresh_at       = 0
	self.cooldown_until   = 0
	self.pending_consumed = {}
	self.slot_sel_idx     = { [1] = 1, [2] = 1, [3] = 1 }
	self.cards            = {}
	self.btn_hovers       = {}
	self.data             = nil

	self:Init(0, 0, 1024, 768)
	self:SetFont(GetFontLetterica16Russian())

	-- Odblokuj wylacznie ruch (WASD/kucanie/skok/sprint) + uruchom plynna poze Crysis 2 w silniku C++
	pcall(function() self:SetAllowMovement(true) end)
	pcall(function() self:SetWeaponInspectPose(true) end)

	self:BuildLayout()
	self:RefreshUI(true)
end

function CUIWpnAttachMenu:__finalize()
end

function CUIWpnAttachMenu:BindHover(ctrl_name, on_change)
	local ev_in  = get_ui_event("STATIC_FOCUS_RECEIVED")
	local ev_out = get_ui_event("STATIC_FOCUS_LOST")
	if ev_in then
		pcall(function()
			self:AddCallback(ctrl_name, ev_in, function() on_change(true) end, self)
		end)
	end
	if ev_out then
		pcall(function()
			self:AddCallback(ctrl_name, ev_out, function() on_change(false) end, self)
		end)
	end
end

function CUIWpnAttachMenu:ApplyCardVisualState(idx)
	local c = self.cards[idx]
	if not c or not c.visible then return end
	if c.hovered and c.interactive then
		c.frame:SetColor(c.bg_hover)
		set_border4_color(c.border, c.bd_hover)
		c.accent:SetColor(c.ac_hover)
		c.num_bg:SetColor(c.ac_hover)
		set_border4_color(c.num_bd, c.bd_hover)
	else
		c.frame:SetColor(c.bg_norm)
		set_border4_color(c.border, c.bd_norm)
		c.accent:SetColor(c.ac_norm)
		c.num_bg:SetColor(c.bg_norm)
		set_border4_color(c.num_bd, c.bd_norm)
	end
end

function CUIWpnAttachMenu:ApplySmallBtnVisual(key)
	local bh = self.btn_hovers[key]
	if not bh then return end
	if bh.active then
		bh.btn:SetColor(GetARGB(240, 215, 142, 46))
		set_border4_color(bh.border, GetARGB(255, 255, 212, 118))
	elseif bh.hovered then
		bh.btn:SetColor(GetARGB(235, 128, 158, 186))
		set_border4_color(bh.border, GetARGB(255, 210, 232, 252))
	else
		bh.btn:SetColor(GetARGB(210, 74, 88, 104))
		set_border4_color(bh.border, GetARGB(195, 138, 156, 174))
	end
end

function CUIWpnAttachMenu:ApplyGearVisual()
	if self.settings_open then
		self.gear_bg:SetColor(GetARGB(235, 185, 122, 38))
		set_border4_color(self.gear_bd, GetARGB(255, 255, 212, 118))
		set_gear_glyph_color(self.gear_glyph, GetARGB(255, 255, 248, 232), GetARGB(255, 78, 52, 20))
	elseif self.gear_hovered then
		self.gear_bg:SetColor(GetARGB(230, 120, 146, 172))
		set_border4_color(self.gear_bd, GetARGB(255, 215, 234, 252))
		set_gear_glyph_color(self.gear_glyph, GetARGB(255, 245, 250, 255), GetARGB(255, 42, 52, 64))
	else
		self.gear_bg:SetColor(GetARGB(195, 62, 72, 84))
		set_border4_color(self.gear_bd, GetARGB(175, 132, 148, 165))
		set_gear_glyph_color(self.gear_glyph, GetARGB(225, 210, 222, 234), GetARGB(240, 28, 34, 42))
	end
end

function CUIWpnAttachMenu:BuildLayout()
	local kx = get_aspect_kx()

	-- Kompaktowe, podluzne kafelki jak w Crysis 2 (ok. 3x nizsze niz w v1.3!)
	local card_w    = math.floor(242 * kx + 0.5)
	local card_h    = 58
	local compact_h = 40
	local num_w     = math.floor(26 * kx + 0.5)
	local num_h     = 26
	local num_gap   = math.floor(6 * kx + 0.5)

	-- Kolejnosc i pozycje po przekatnej wzdluz pochylonej broni (jak na zrzucie Crysis 2):
	--   [1] LUFA (gora, obok wylotu lufy)
	--   [2] POD LUFA (ciut nizej i lekko w prawo, pod lufa)
	--   [3] CELOWNIK (dol-prawo, w okolicach komory/spustu/kolby)
	local positions = {
		[1] = { x = math.floor(468 - card_w - num_w - num_gap), y = 144 },
		[2] = { x = math.floor(542 - card_w - num_w - num_gap), y = 304 },
		[3] = { x = math.floor(676 - card_w - num_w - num_gap), y = 528 },
	}

	local tex_bg  = "ui_frame_03_back"
	local tex_bar = "ui_button_ordinary_e"

	for idx = 1, 3 do
		local pos = positions[idx]
		local c   = {
			x           = pos.x,
			y           = pos.y,
			w           = card_w,
			h           = card_h,
			compact_h   = compact_h,
			num_w       = num_w,
			num_h       = num_h,
			num_gap     = num_gap,
			visible     = true,
			interactive = false,
			hovered     = false,
			bg_norm     = GetARGB(215, 148, 156, 166),
			bg_hover    = GetARGB(240, 210, 218, 228),
			bd_norm     = GetARGB(180, 120, 134, 148),
			bd_hover    = GetARGB(255, 225, 236, 248),
			ac_norm     = GetARGB(205, 82, 94, 108),
			ac_hover    = GetARGB(240, 118, 136, 154),
		}

		-- Tlo prostokatnego paska
		c.frame = make_rect_static(self, pos.x, pos.y, card_w, card_h, tex_bg, c.bg_norm)

		-- Cienki gorny pasek naglowka (17 px)
		c.accent = make_rect_static(self, pos.x + 1, pos.y + 1, card_w - 2, 17, tex_bar, c.ac_norm)

		-- Cienka 4-krawedziowa ramka (1 px)
		c.border = make_border4(self, pos.x, pos.y, card_w, card_h, 1, tex_bar, c.bd_norm)

		-- Naglowek slotu po lewej ("LUFA", "POD LUFA", "CELOWNIK")
		c.title = CUIStatic()
		c.title:SetAutoDelete(true)
		c.title:Init(pos.x + 7, pos.y + 1, card_w - 14, 16)
		c.title:SetFont(GetFontLetterica16Russian())
		c.title:SetTextColor(255, 240, 246, 252)
		c.title:SetTextAlign(CGameFont.alLeft)
		self:AttachChild(c.title)

		-- Status po prawej stronie naglowka ("ZALOZONY" / "PLECAK" / "STALY")
		c.badge = CUIStatic()
		c.badge:SetAutoDelete(true)
		c.badge:Init(pos.x + 7, pos.y + 1, card_w - 14, 16)
		c.badge:SetFont(GetFontLetterica16Russian())
		c.badge:SetTextColor(255, 255, 228, 145)
		c.badge:SetTextAlign(CGameFont.alRight)
		self:AttachChild(c.badge)

		-- Mala ikonka dodatku po lewej stronie dolnego wiersza (jak w Crysis 2!)
		local icon_w = math.floor(48 * kx + 0.5)
		c.icon_box = {
			x = pos.x + 6,
			y = pos.y + 23,
			w = icon_w,
			h = 28,
		}
		c.icon = CUIStatic()
		c.icon:SetAutoDelete(true)
		c.icon:Init(c.icon_box.x, c.icon_box.y, c.icon_box.w, c.icon_box.h)
		c.icon:InitTexture("ui\\ui_icon_equipment")
		c.icon:SetStretchTexture(true)
		c.icon:Show(false)
		self:AttachChild(c.icon)

		-- Nazwa dodatku obok malej ikonki
		local text_x = pos.x + icon_w + 11
		local text_w = card_w - icon_w - 16
		c.text_x = text_x
		c.text_w = text_w

		c.name = CUIStatic()
		c.name:SetAutoDelete(true)
		c.name:Init(text_x, pos.y + 21, text_w, 17)
		c.name:SetFont(GetFontLetterica16Russian())
		c.name:SetTextColor(255, 238, 242, 248)
		c.name:SetTextAlign(CGameFont.alLeft)
		self:AttachChild(c.name)

		-- Dyskretna podpowiedz akcji pod nazwa
		c.hint = CUIStatic()
		c.hint:SetAutoDelete(true)
		c.hint:Init(text_x, pos.y + 38, text_w, 16)
		c.hint:SetFont(GetFontLetterica16Russian())
		c.hint:SetTextColor(215, 176, 190, 204)
		c.hint:SetTextAlign(CGameFont.alLeft)
		self:AttachChild(c.hint)

		-- Crysis-style numer slotu [1]/[2]/[3] po prawej stronie (od strony broni)
		local nx = pos.x + card_w + num_gap
		local ny = math.floor(pos.y + (card_h - num_h) * 0.5)
		c.num_bg = make_rect_static(self, nx, ny, num_w, num_h, tex_bg, c.bg_norm)
		c.num_bd = make_border4(self, nx, ny, num_w, num_h, 1, tex_bar, c.bd_norm)
		c.num_lbl = CUIStatic()
		c.num_lbl:SetAutoDelete(true)
		c.num_lbl:Init(nx, ny + 4, num_w, num_h - 4)
		c.num_lbl:SetFont(GetFontLetterica18Russian())
		c.num_lbl:SetTextColor(255, 245, 250, 255)
		c.num_lbl:SetTextAlign(CGameFont.alCenter)
		c.num_lbl:SetText(tostring(idx))
		self:AttachChild(c.num_lbl)

		-- Klikalny obszar pokrywajacy pasek + jego znacznik numeru
		c.btn = CUIButton()
		c.btn:SetAutoDelete(true)
		c.btn:Init(pos.x, pos.y, card_w + num_gap + num_w, card_h)
		local btn_name = "btn_slot_" .. idx
		self:AttachChild(c.btn)
		self:Register(c.btn, btn_name)
		self:AddCallback(btn_name, ui_events.BUTTON_CLICKED, function()
			self:OnSlotAction(idx)
		end, self)
		self:BindHover(btn_name, function(hov)
			c.hovered = hov
			self:ApplyCardVisualState(idx)
		end)

		-- Kompaktowe strzalki "<" i ">" dla slotu [3] CELOWNIK (widoczne tylko przy wielu celownikach)
		if idx == 3 then
			local aw = math.floor(22 * kx + 0.5)
			local ah = 28
			local py = math.floor(pos.y + (card_h - ah) * 0.5)

			local px_prev = pos.x - aw - math.floor(5 * kx)
			c.btn_prev = CUIButton()
			c.btn_prev:SetAutoDelete(true)
			c.btn_prev:Init(px_prev, py, aw, ah)
			c.btn_prev:InitTexture(tex_bar)
			c.btn_prev:SetStretchTexture(true)
			c.btn_prev:SetText("<")
			c.btn_prev:SetFont(GetFontLetterica16Russian())
			c.btn_prev:SetTextColor(255, 245, 248, 252)
			c.btn_prev:SetTextAlign(CGameFont.alCenter)
			set_v_center(c.btn_prev)
			c.btn_prev:Show(false)
			self:AttachChild(c.btn_prev)
			c.btn_prev_bd = make_border4(self, px_prev, py, aw, ah, 1, tex_bar, GetARGB(200, 160, 178, 196))
			show_border4(c.btn_prev_bd, false)
			self:Register(c.btn_prev, "btn_scope_prev")
			self:AddCallback("btn_scope_prev", ui_events.BUTTON_CLICKED, function()
				self:CycleScope(-1)
			end, self)
			self.btn_hovers["prev"] = { btn = c.btn_prev, border = c.btn_prev_bd, hovered = false, active = false }
			self:BindHover("btn_scope_prev", function(hov)
				self.btn_hovers["prev"].hovered = hov
				self:ApplySmallBtnVisual("prev")
			end)
			self:ApplySmallBtnVisual("prev")

			local px_next = nx + num_w + math.floor(5 * kx)
			c.btn_next = CUIButton()
			c.btn_next:SetAutoDelete(true)
			c.btn_next:Init(px_next, py, aw, ah)
			c.btn_next:InitTexture(tex_bar)
			c.btn_next:SetStretchTexture(true)
			c.btn_next:SetText(">")
			c.btn_next:SetFont(GetFontLetterica16Russian())
			c.btn_next:SetTextColor(255, 245, 248, 252)
			c.btn_next:SetTextAlign(CGameFont.alCenter)
			set_v_center(c.btn_next)
			c.btn_next:Show(false)
			self:AttachChild(c.btn_next)
			c.btn_next_bd = make_border4(self, px_next, py, aw, ah, 1, tex_bar, GetARGB(200, 160, 178, 196))
			show_border4(c.btn_next_bd, false)
			self:Register(c.btn_next, "btn_scope_next")
			self:AddCallback("btn_scope_next", ui_events.BUTTON_CLICKED, function()
				self:CycleScope(1)
			end, self)
			self.btn_hovers["next"] = { btn = c.btn_next, border = c.btn_next_bd, hovered = false, active = false }
			self:BindHover("btn_scope_next", function(hov)
				self.btn_hovers["next"].hovered = hov
				self:ApplySmallBtnVisual("next")
			end)
			self:ApplySmallBtnVisual("next")
		end

		self.cards[idx] = c
	end

	-- Dyskretny komunikat tylko gdy bron nie ma zadnych slotow (ukryty w normalnym trybie)
	local nw_w = math.floor(270 * kx + 0.5)
	self.lbl_none = CUIStatic()
	self.lbl_none:SetAutoDelete(true)
	self.lbl_none:Init(math.floor(512 - nw_w * 0.5), 372, nw_w, 22)
	self.lbl_none:SetFont(GetFontLetterica16Russian())
	self.lbl_none:SetTextColor(215, 215, 220, 228)
	self.lbl_none:SetTextAlign(CGameFont.alCenter)
	self.lbl_none:SetText("Ta bro{n} nie obs{l}uguje dodatk{o}w")
	self.lbl_none:Show(false)
	self:AttachChild(self.lbl_none)

	-- -----------------------------------------------------------------------
	-- Prawy dolny rog: mala ikonka zebatki + rozwijany panel ustawien
	-- -----------------------------------------------------------------------
	local gw = math.floor(32 * kx + 0.5)
	local gh = 30
	local gx = 1024 - gw - math.floor(16 * kx + 0.5)
	local gy = 768 - gh - 14

	self.gear_hovered = false
	self.gear_bg    = make_rect_static(self, gx, gy, gw, gh, tex_bg, GetARGB(195, 62, 72, 84))
	self.gear_bd    = make_border4(self, gx, gy, gw, gh, 1, tex_bar, GetARGB(175, 132, 148, 165))
	self.gear_glyph = make_gear_glyph(self, gx, gy, gw, gh, kx, tex_bar, GetARGB(225, 210, 222, 234), GetARGB(240, 28, 34, 42))

	self.btn_gear = CUIButton()
	self.btn_gear:SetAutoDelete(true)
	self.btn_gear:Init(gx, gy, gw, gh)
	self:AttachChild(self.btn_gear)
	self:Register(self.btn_gear, "btn_gear")
	self:AddCallback("btn_gear", ui_events.BUTTON_CLICKED, self.OnGearClick, self)
	self:BindHover("btn_gear", function(hov)
		self.gear_hovered = hov
		self:ApplyGearVisual()
	end)
	self:ApplyGearVisual()

	-- Ukryty panel ustawien pojawiajacy sie nad zebatka po kliknieciu
	local pw = math.floor(236 * kx + 0.5)
	local ph = 132
	local px = 1024 - pw - math.floor(16 * kx + 0.5)
	local py = gy - ph - 8

	self.cfg_bg  = make_rect_static(self, px, py, pw, ph, tex_bg, GetARGB(235, 135, 144, 154))
	self.cfg_hdr = make_rect_static(self, px + 1, py + 1, pw - 2, 18, tex_bar, GetARGB(215, 76, 92, 110))
	self.cfg_bd  = make_border4(self, px, py, pw, ph, 1, tex_bar, GetARGB(215, 155, 175, 196))

	self.cfg_title = CUIStatic()
	self.cfg_title:SetAutoDelete(true)
	self.cfg_title:Init(px + 8, py + 2, pw - 16, 16)
	self.cfg_title:SetFont(GetFontLetterica16Russian())
	self.cfg_title:SetTextColor(255, 240, 246, 252)
	self.cfg_title:SetTextAlign(CGameFont.alLeft)
	self.cfg_title:SetText("USTAWIENIA MENU")
	self:AttachChild(self.cfg_title)

	local bw = pw - 16
	local bh = 24
	local bx = px + 8

	-- Przycisk 1: zmiana klawisza
	local y1 = py + 24
	self.btn_rebind = CUIButton()
	self.btn_rebind:SetAutoDelete(true)
	self.btn_rebind:Init(bx, y1, bw, bh)
	self.btn_rebind:InitTexture(tex_bar)
	self.btn_rebind:SetStretchTexture(true)
	self.btn_rebind:SetFont(GetFontLetterica16Russian())
	self.btn_rebind:SetTextColor(255, 248, 250, 255)
	self.btn_rebind:SetTextAlign(CGameFont.alCenter)
	set_v_center(self.btn_rebind)
	self:AttachChild(self.btn_rebind)
	self.btn_rebind_bd = make_border4(self, bx, y1, bw, bh, 1, tex_bar, GetARGB(200, 150, 170, 190))
	self:Register(self.btn_rebind, "btn_rebind")
	self:AddCallback("btn_rebind", ui_events.BUTTON_CLICKED, self.OnRebindClick, self)
	self.btn_hovers["rebind"] = { btn = self.btn_rebind, border = self.btn_rebind_bd, hovered = false, active = false }
	self:BindHover("btn_rebind", function(hov)
		self.btn_hovers["rebind"].hovered = hov
		self:ApplySmallBtnVisual("rebind")
	end)

	-- Przycisk 2: tryb Trzymaj / Przelacz
	local y2 = py + 52
	self.btn_mode = CUIButton()
	self.btn_mode:SetAutoDelete(true)
	self.btn_mode:Init(bx, y2, bw, bh)
	self.btn_mode:InitTexture(tex_bar)
	self.btn_mode:SetStretchTexture(true)
	self.btn_mode:SetFont(GetFontLetterica16Russian())
	self.btn_mode:SetTextColor(255, 248, 250, 255)
	self.btn_mode:SetTextAlign(CGameFont.alCenter)
	set_v_center(self.btn_mode)
	self:AttachChild(self.btn_mode)
	self.btn_mode_bd = make_border4(self, bx, y2, bw, bh, 1, tex_bar, GetARGB(200, 150, 170, 190))
	self:Register(self.btn_mode, "btn_mode")
	self:AddCallback("btn_mode", ui_events.BUTTON_CLICKED, self.OnModeClick, self)
	self.btn_hovers["mode"] = { btn = self.btn_mode, border = self.btn_mode_bd, hovered = false, active = false }
	self:BindHover("btn_mode", function(hov)
		self.btn_hovers["mode"].hovered = hov
		self:ApplySmallBtnVisual("mode")
	end)

	-- Przycisk 3: pokazywanie pustych slotow
	local y3 = py + 80
	self.btn_empty = CUIButton()
	self.btn_empty:SetAutoDelete(true)
	self.btn_empty:Init(bx, y3, bw, bh)
	self.btn_empty:InitTexture(tex_bar)
	self.btn_empty:SetStretchTexture(true)
	self.btn_empty:SetFont(GetFontLetterica16Russian())
	self.btn_empty:SetTextColor(255, 248, 250, 255)
	self.btn_empty:SetTextAlign(CGameFont.alCenter)
	set_v_center(self.btn_empty)
	self:AttachChild(self.btn_empty)
	self.btn_empty_bd = make_border4(self, bx, y3, bw, bh, 1, tex_bar, GetARGB(200, 150, 170, 190))
	self:Register(self.btn_empty, "btn_empty")
	self:AddCallback("btn_empty", ui_events.BUTTON_CLICKED, self.OnEmptyClick, self)
	self.btn_hovers["empty"] = { btn = self.btn_empty, border = self.btn_empty_bd, hovered = false, active = false }
	self:BindHover("btn_empty", function(hov)
		self.btn_hovers["empty"].hovered = hov
		self:ApplySmallBtnVisual("empty")
	end)

	-- Podpowiedz na dole panelu ustawien
	self.cfg_hint = CUIStatic()
	self.cfg_hint:SetAutoDelete(true)
	self.cfg_hint:Init(px + 6, py + 110, pw - 12, 16)
	self.cfg_hint:SetFont(GetFontLetterica16Russian())
	self.cfg_hint:SetTextColor(215, 185, 198, 212)
	self.cfg_hint:SetTextAlign(CGameFont.alCenter)
	self.cfg_hint:SetText("Kliknij z{e}batk{e}, aby zapisa{c}")
	self:AttachChild(self.cfg_hint)

	self:SetSettingsVisible(false)
end

function CUIWpnAttachMenu:SetSettingsVisible(vis)
	self.settings_open = vis
	if not vis then
		self.rebinding = false
	end
	self.cfg_bg:Show(vis)
	self.cfg_hdr:Show(vis)
	show_border4(self.cfg_bd, vis)
	self.cfg_title:Show(vis)
	self.btn_rebind:Show(vis)
	show_border4(self.btn_rebind_bd, vis)
	self.btn_mode:Show(vis)
	show_border4(self.btn_mode_bd, vis)
	self.btn_empty:Show(vis)
	show_border4(self.btn_empty_bd, vis)
	self.cfg_hint:Show(vis)
	self:UpdateSettingsPanel()
	self:ApplyGearVisual()
end

function CUIWpnAttachMenu:UpdateSettingsPanel()
	local ktxt = dik_label(cfg.key_dik, cfg.key_name)
	if self.rebinding then
		self.btn_rebind:SetText("Naci{s}nij klawisz...")
		self.btn_hovers["rebind"].active = true
		self.cfg_hint:SetText("Naci{s}nij nowy klawisz (ESC = anuluj)")
	else
		self.btn_rebind:SetText("Klawisz: " .. ktxt)
		self.btn_hovers["rebind"].active = false
		self.cfg_hint:SetText("Kliknij z{e}batk{e}, aby zamkn{a}{c}")
	end
	self.btn_mode:SetText(cfg.hold_mode and "Tryb: Trzymaj" or "Tryb: Prze{l}{a}cz")
	self.btn_empty:SetText(cfg.show_empty and "Puste sloty: Poka{z}" or "Puste sloty: Ukryj")
	self:ApplySmallBtnVisual("rebind")
	self:ApplySmallBtnVisual("mode")
	self:ApplySmallBtnVisual("empty")
end

function CUIWpnAttachMenu:SetCardGeometry(c, is_compact)
	local y = is_compact and math.floor(c.y + (c.h - c.compact_h) * 0.5) or c.y
	local h = is_compact and c.compact_h or c.h

	c.frame:Init(c.x, y, c.w, h)
	c.accent:Init(c.x + 1, y + 1, c.w - 2, 17)
	set_border4_rect(c.border, c.x, y, c.w, h)
	c.title:Init(c.x + 7, y + 1, c.w - 14, 16)
	c.badge:Init(c.x + 7, y + 1, c.w - 14, 16)

	local nx = c.x + c.w + c.num_gap
	local ny = math.floor(y + (h - c.num_h) * 0.5)
	c.num_bg:Init(nx, ny, c.num_w, c.num_h)
	set_border4_rect(c.num_bd, nx, ny, c.num_w, c.num_h)
	c.num_lbl:Init(nx, ny + 4, c.num_w, c.num_h - 4)
	c.btn:Init(c.x, y, c.w + c.num_gap + c.num_w, h)

	if is_compact then
		c.name:Init(c.x + 8, y + 20, c.w - 16, 17)
		c.name:SetTextAlign(CGameFont.alCenter)
	else
		c.name:Init(c.text_x, y + 21, c.text_w, 17)
		c.name:SetTextAlign(CGameFont.alLeft)
		c.hint:Init(c.text_x, y + 38, c.text_w, 16)
		c.hint:SetTextAlign(CGameFont.alLeft)
	end
end

function CUIWpnAttachMenu:SetCardIcon(c, section, alpha)
	local grid = get_icon_grid(section)
	if not grid then
		c.icon:Show(false)
		return
	end
	local kx = get_aspect_kx()
	local px_w = grid.w * 50
	local px_h = grid.h * 50
	local draw_w = px_w * kx
	local draw_h = px_h
	local scale = math.min(c.icon_box.w / math.max(draw_w, 1), c.icon_box.h / math.max(draw_h, 1))
	if scale > 0.55 then scale = 0.55 end
	local fw = math.max(8, math.floor(draw_w * scale + 0.5))
	local fh = math.max(8, math.floor(draw_h * scale + 0.5))
	local fx = math.floor(c.icon_box.x + (c.icon_box.w - fw) * 0.5)
	local fy = math.floor(c.icon_box.y + (c.icon_box.h - fh) * 0.5)

	c.icon:Init(fx, fy, fw, fh)
	c.icon:InitTexture("ui\\ui_icon_equipment")
	c.icon:SetStretchTexture(true)
	set_orig_rect(c.icon, grid.x * 50, grid.y * 50, px_w, px_h)
	c.icon:SetColor(GetARGB(alpha or 255, 255, 255, 255))
	c.icon:Show(true)
end

function CUIWpnAttachMenu:RefreshUI(reset_sel)
	local actor = db.actor
	local wpn_obj = actor and actor:active_item() or nil
	if not wpn_obj or not safe_call(wpn_obj, "is_weapon_magazined") then
		self:CloseMenu()
		return
	end

	local data = inspect_weapon_addons(wpn_obj, self.pending_consumed)
	if not data then
		self:CloseMenu()
		return
	end
	self.data = data

	local visible_count = 0

	for idx = 1, 3 do
		local slot = data.slots[idx]
		local c    = self.cards[idx]

		local cand_count = #slot.candidates
		if reset_sel or self.slot_sel_idx[idx] < 1 or self.slot_sel_idx[idx] > cand_count then
			self.slot_sel_idx[idx] = 1
			if slot.attached and slot.attached_s then
				for ci, cand in ipairs(slot.candidates) do
					if cand.sect == slot.attached_s then
						self.slot_sel_idx[idx] = ci
						break
					end
				end
			else
				for ci, cand in ipairs(slot.candidates) do
					if cand.count > 0 then
						self.slot_sel_idx[idx] = ci
						break
					end
				end
			end
		end

		local sel = (cand_count > 0) and slot.candidates[self.slot_sel_idx[idx]] or nil
		c.title:SetText(slot.title)

		local visible = true
		if slot.status == 0 and not cfg.show_empty then
			visible = false
		end
		c.visible = visible
		if visible then visible_count = visible_count + 1 end

		local is_compact = (slot.status == 1) or (slot.status == 0)
		self:SetCardGeometry(c, is_compact)

		show_border4(c.border, visible)
		c.frame:Show(visible)
		c.accent:Show(visible)
		c.title:Show(visible)
		c.badge:Show(visible)
		c.name:Show(visible)
		c.hint:Show(visible and not is_compact)
		c.num_bg:Show(visible)
		show_border4(c.num_bd, visible)
		c.num_lbl:Show(visible)
		c.btn:Show(visible and (slot.status == 2))

		if idx == 3 and c.btn_prev and c.btn_next then
			local show_arrows = visible and (slot.status == 2) and (cand_count > 1)
			c.btn_prev:Show(show_arrows)
			c.btn_next:Show(show_arrows)
			show_border4(c.btn_prev_bd, show_arrows)
			show_border4(c.btn_next_bd, show_arrows)
		end

		if not visible then
			c.interactive = false
			c.icon:Show(false)
		elseif slot.status == 0 then
			c.interactive = false
			c.bg_norm  = GetARGB(185, 128, 134, 142)
			c.bd_norm  = GetARGB(130, 92, 100, 110)
			c.ac_norm  = GetARGB(160, 74, 80, 88)
			c.badge:SetText("BRAK")
			c.badge:SetTextColor(180, 162, 168, 176)
			c.name:SetText("Nieobs{l}ugiwany")
			c.name:SetTextColor(170, 150, 156, 165)
			c.icon:Show(false)
		elseif slot.status == 1 then
			c.interactive = false
			c.bg_norm  = GetARGB(208, 140, 152, 164)
			c.bd_norm  = GetARGB(180, 114, 148, 184)
			c.ac_norm  = GetARGB(195, 70, 98, 126)
			c.badge:SetText("STA{L}Y")
			c.badge:SetTextColor(255, 200, 226, 250)
			c.name:SetText("Zintegrowany")
			c.name:SetTextColor(232, 205, 220, 236)
			c.icon:Show(false)
		else
			local is_sel_attached = (slot.attached and sel and sel.sect == slot.attached_s)
			local disp_sect = (sel and sel.sect) or slot.attached_s

			if is_sel_attached then
				-- ZALOZONY (bursztynowy / taktyczny akcent)
				c.interactive = true
				c.bg_norm  = GetARGB(218, 154, 160, 166)
				c.bg_hover = GetARGB(242, 218, 208, 192)
				c.bd_norm  = GetARGB(235, 232, 158, 52)
				c.bd_hover = GetARGB(255, 255, 210, 105)
				c.ac_norm  = GetARGB(225, 192, 122, 34)
				c.ac_hover = GetARGB(250, 226, 152, 52)
				c.badge:SetText("ZA{L}O{Z}ONY")
				c.badge:SetTextColor(255, 255, 242, 198)
				c.name:SetText(get_item_display_name(disp_sect))
				c.name:SetTextColor(255, 252, 248, 236)
				c.hint:SetText("Kliknij, aby zdj{a}{c}")
				c.hint:SetTextColor(245, 242, 200, 122)
				self:SetCardIcon(c, disp_sect, 255)
			elseif sel and sel.count > 0 then
				-- DOSTEPNY W PLECAKU (zielen gotowosci Crysis)
				c.interactive = true
				c.bg_norm  = GetARGB(218, 148, 162, 158)
				c.bg_hover = GetARGB(242, 196, 228, 214)
				c.bd_norm  = GetARGB(225, 76, 196, 132)
				c.bd_hover = GetARGB(255, 132, 246, 182)
				c.ac_norm  = GetARGB(220, 48, 144, 94)
				c.ac_hover = GetARGB(248, 68, 180, 120)
				local cnt_txt = (sel.count > 1) and ("PLECAK x" .. sel.count) or "W PLECAKU"
				c.badge:SetText(cnt_txt)
				c.badge:SetTextColor(255, 208, 255, 226)
				c.name:SetText(get_item_display_name(sel.sect))
				c.name:SetTextColor(255, 234, 250, 242)
				c.hint:SetText(slot.attached and "Kliknij, aby podmieni{c}" or "Kliknij, aby za{l}o{z}y{c}")
				c.hint:SetTextColor(240, 174, 244, 200)
				self:SetCardIcon(c, sel.sect, 245)
			else
				-- BRAK W PLECAKU
				c.interactive = false
				c.bg_norm  = GetARGB(198, 136, 142, 150)
				c.bd_norm  = GetARGB(145, 104, 112, 122)
				c.ac_norm  = GetARGB(175, 80, 88, 98)
				c.badge:SetText("BRAK")
				c.badge:SetTextColor(195, 174, 180, 188)
				c.name:SetText(get_item_display_name(disp_sect))
				c.name:SetTextColor(188, 168, 174, 182)
				c.hint:SetText("Brak w plecaku")
				c.hint:SetTextColor(175, 154, 162, 170)
				self:SetCardIcon(c, disp_sect, 90)
			end
		end

		self:ApplyCardVisualState(idx)
	end

	self.lbl_none:Show(visible_count == 0)
	self:UpdateSettingsPanel()
end

function CUIWpnAttachMenu:CycleScope(delta)
	if not self.data then return end
	local slot = self.data.slots[3]
	if not slot or #slot.candidates <= 1 then return end
	local n = #slot.candidates
	local cur = self.slot_sel_idx[3] or 1
	cur = cur + delta
	if cur < 1 then cur = n end
	if cur > n then cur = 1 end
	self.slot_sel_idx[3] = cur
	self:RefreshUI(false)
end

function CUIWpnAttachMenu:OnSlotAction(idx)
	if self.rebinding then return end
	local now = time_global()
	if now < self.cooldown_until then return end

	local actor = db.actor
	local wpn_obj = actor and actor:active_item() or nil
	if not wpn_obj then self:CloseMenu() return end

	local ok_st, st = safe_call(wpn_obj, "get_hud_item_state")
	if ok_st and st and BUSY_STATES[st] then
		return
	end

	local data = inspect_weapon_addons(wpn_obj, self.pending_consumed)
	if not data then self:CloseMenu() return end
	self.data = data

	local slot = data.slots[idx]
	if not slot or slot.status ~= 2 then return end

	local ok_m, wm = safe_call(wpn_obj, "get_weapon_m")
	if not ok_m or not wm then return end

	local sel = slot.candidates[self.slot_sel_idx[idx]]
	local is_sel_attached = (slot.attached and sel and sel.sect == slot.attached_s)

	if is_sel_attached then
		local ok_det, det_res = safe_call(wm, "detach_addon", slot.attached_s, true)
		if ok_det and det_res ~= false then
			play_ui_sound("detach")
			self.cooldown_until = now + 220
			self.refresh_at     = now + 130
			self:RefreshUI(false)
		end
	elseif sel and sel.obj then
		if slot.attached and slot.attached_s then
			safe_call(wm, "detach_addon", slot.attached_s, true)
		end
		local iptr = get_inv_item_ptr(sel.obj)
		local ok_att, att_res = safe_call(wm, "attach_addon", iptr, true)
		if ok_att and att_res ~= false then
			self.pending_consumed[sel.obj:id()] = now + 600
			play_ui_sound("attach")
			self.cooldown_until = now + 220
			self.refresh_at     = now + 130
			self:RefreshUI(false)
		end
	end
end

function CUIWpnAttachMenu:OnGearClick()
	if self.settings_open then
		save_cfg()
		self:SetSettingsVisible(false)
		-- Jesli w trybie Trzymaj puscilismy juz klawisz w trakcie konfiguracji, zamknij plynnie menu
		if cfg.hold_mode and not is_key_down(cfg.key_dik) then
			self:CloseMenu()
		end
	else
		self:SetSettingsVisible(true)
	end
end

function CUIWpnAttachMenu:OnRebindClick()
	if self.rebinding then
		self.rebinding = false
	else
		self.rebinding = true
		self.rebind_armed_at = time_global() + 180
	end
	self:UpdateSettingsPanel()
end

function CUIWpnAttachMenu:OnModeClick()
	cfg.hold_mode = not cfg.hold_mode
	save_cfg()
	self:UpdateSettingsPanel()
end

function CUIWpnAttachMenu:OnEmptyClick()
	cfg.show_empty = not cfg.show_empty
	save_cfg()
	self:RefreshUI(false)
end

function CUIWpnAttachMenu:CloseMenu()
	if self.closing then return end
	self.closing = true
	self.rebinding = false
	self.settings_open = false
	if is_key_down(cfg.key_dik) then
		wait_release = true
	end
	active_wnd = nil
	local ok = pcall(function() level.start_stop_menu(self, true) end)
	if not ok then
		pcall(function() self:GetHolder():start_stop_menu(self, true) end)
	end
end

function CUIWpnAttachMenu:Update()
	CUIScriptWnd.Update(self)
	if self.closing then return end

	local now = time_global()
	local actor = db.actor
	if not actor or not actor:alive() then
		self:CloseMenu()
		return
	end

	-- W trybie "Trzymaj" zamyka po puszczeniu klawisza (chyba ze otwarto panel ustawien zebatka)
	if cfg.hold_mode and not self.rebinding and not self.settings_open and (now - self.open_time) > 100 then
		if not is_key_down(cfg.key_dik) then
			self:CloseMenu()
			return
		end
	end

	-- Opoznione odswiezenie po przetworzeniu GE_DESTROY / spawn dodatku przez silnik
	if self.refresh_at > 0 and now >= self.refresh_at then
		self.refresh_at = 0
		self:RefreshUI(false)
	end
end

function CUIWpnAttachMenu:OnKeyboard(dik, keyboard_action)
	CUIScriptWnd.OnKeyboard(self, dik, keyboard_action)

	-- Tryb przypisywania nowego klawisza pochlania wszystkie klawisze
	if self.rebinding then
		if keyboard_action == ui_events.WINDOW_KEY_PRESSED and time_global() >= self.rebind_armed_at then
			if dik == DIK_keys.DIK_ESCAPE then
				self.rebinding = false
				self:UpdateSettingsPanel()
				return true
			end
			local new_name = dik_to_config_name(dik)
			if new_name then
				cfg.key_dik  = dik
				cfg.key_name = new_name
				self.rebinding = false
				wait_release = true
				save_cfg()
				self:UpdateSettingsPanel()
			end
		end
		return true
	end

	if keyboard_action == ui_events.WINDOW_KEY_RELEASED then
		if cfg.hold_mode and not self.settings_open and dik == cfg.key_dik then
			self:CloseMenu()
			return true
		end
		-- Zwracamy false, zeby puszczenie WASD / Ctrl / Shift przeszlo czysto do silnika!
		return false
	elseif keyboard_action == ui_events.WINDOW_KEY_PRESSED then
		if dik == DIK_keys.DIK_ESCAPE then
			if self.settings_open then
				save_cfg()
				self:SetSettingsVisible(false)
				if cfg.hold_mode and not is_key_down(cfg.key_dik) then
					self:CloseMenu()
				end
			else
				self:CloseMenu()
			end
			return true
		elseif not cfg.hold_mode and not self.settings_open and dik == cfg.key_dik and (time_global() - self.open_time) > 160 then
			self:CloseMenu()
			return true
		elseif dik == DIK_keys.DIK_1 then
			self:OnSlotAction(1)
			return true
		elseif dik == DIK_keys.DIK_2 then
			self:OnSlotAction(2)
			return true
		elseif dik == DIK_keys.DIK_3 then
			self:OnSlotAction(3)
			return true
		elseif dik == DIK_keys.DIK_LEFT then
			self:CycleScope(-1)
			return true
		elseif dik == DIK_keys.DIK_RIGHT then
			self:CycleScope(1)
			return true
		end
	end

	-- Zwracamy false dla pozostalych klawiszy -> CUIDialogWnd przepusci WYLACZNIE WASD/kucanie/skok/sprint
	return false
end

-- ---------------------------------------------------------------------------
-- Glowna petla monitorujaca klawisz (bez kolizji z callback.on_key_press)
-- ---------------------------------------------------------------------------
local was_down = false

local function can_open_menu()
	local actor = db.actor
	if not actor or not actor:alive() then return false end
	if level.main_input_receiver() then return false end
	local ok_z, zoomed = safe_call(actor, "zoom_mode")
	if ok_z and zoomed then return false end
	local item = actor:active_item()
	if not item then return false end
	local ok_w, is_wpn = safe_call(item, "is_weapon_magazined")
	if not ok_w or not is_wpn then return false end
	local ok_st, st = safe_call(item, "get_hud_item_state")
	if ok_st and st and BUSY_STATES[st] then return false end
	return true
end

local function poll_update()
	if not db.actor then return false end

	if active_wnd and active_wnd.closing then
		active_wnd = nil
	end

	local down = is_key_down(cfg.key_dik)
	if wait_release then
		if not down then
			wait_release = false
		end
		was_down = down
		return false
	end

	local pressed = down and not was_down
	was_down = down

	if pressed and not active_wnd then
		if can_open_menu() then
			local wnd = CUIWpnAttachMenu()
			if not wnd.closing then
				active_wnd = wnd
				level.start_stop_menu(wnd, false)
			end
		end
	end

	return false
end

function start()
	load_cfg()
	active_wnd   = nil
	wait_release = false
	was_down     = false
	if started then return end
	started = true
	level.add_call(poll_update, function() end)
end
'@

$plPairs = @(
    @("{a}", [string][char]0x0105), @("{c}", [string][char]0x0107), @("{e}", [string][char]0x0119),
    @("{l}", [string][char]0x0142), @("{n}", [string][char]0x0144), @("{o}", [string][char]0x00F3),
    @("{s}", [string][char]0x015B), @("{x}", [string][char]0x017A), @("{z}", [string][char]0x017C),
    @("{A}", [string][char]0x0104), @("{C}", [string][char]0x0106), @("{E}", [string][char]0x0118),
    @("{L}", [string][char]0x0141), @("{N}", [string][char]0x0143), @("{O}", [string][char]0x00D3),
    @("{S}", [string][char]0x015A), @("{X}", [string][char]0x0179), @("{Z}", [string][char]0x017B)
)

$luaOut = $luaTemplate
foreach ($pair in $plPairs) {
    $luaOut = $luaOut.Replace($pair[0], $pair[1])
}
[System.IO.File]::WriteAllText($modPath, ($luaOut -replace "`r?`n", "`r`n") + "`r`n", $enc1250)
Write-Host "[OK] Zaktualizowano $modPath (v2.0 Crysis 2 style, Windows-1250)" -ForegroundColor Green

# 4. Weryfikacja hooka w _custom_ext.script
$extText = [System.IO.File]::ReadAllText($extPath, $encRaw)
$extEol  = if ($extText.Contains("`r`n")) { "`r`n" } else { "`n" }
if (-not $extText.Contains("wpn_attach_menu.start()")) {
    $anchor = "function on_add_actor(actor)"
    $idx = $extText.IndexOf($anchor, [System.StringComparison]::Ordinal)
    if ($idx -lt 0) { throw "Nie znaleziono funkcji on_add_actor(actor) w $extPath" }
    $insertAt = $idx + $anchor.Length
    $hookLine = $extEol + "`tif wpn_attach_menu then wpn_attach_menu.start() end -- menu dodatkow broni w locie (wpn_attach_menu.script)"
    $extNew = $extText.Substring(0, $insertAt) + $hookLine + $extText.Substring($insertAt)
    [System.IO.File]::WriteAllText($extPath, $extNew, $encRaw)
    Write-Host "[OK] Dodano hook wpn_attach_menu.start() do $extPath" -ForegroundColor Green
} else {
    Write-Host "[OK] Hook w _custom_ext.script juz obecny" -ForegroundColor DarkCyan
}

Write-Host "`n=== WpnAttachMenu v2.0 (Crysis 2 Style) GOTOWY! ===" -ForegroundColor Yellow
