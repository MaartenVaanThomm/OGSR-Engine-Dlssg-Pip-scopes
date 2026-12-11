# Install_WpnAttachMenu_v2_1.ps1
# Aktualizacja v2.1 moda "Menu Dodatkow Broni w Locie":
#   - Dynamiczne sledzenie 3D punktow broni przez kafelki (koniec lufy, srodek lufy, spust/kolba) + cienki lacznik
#   - Usuniety prompt "Kliknij, aby..." -> jeszcze smuklejsze, podluzne kafelki (46 px)
#   - Naglowki: [1] TLUMIK, [2] GRANATNIK, [3] CELOWNIK
#   - Male ikony rowniez dla dodatkow zintegrowanych (tlumik; NATO = M203/SUSAT, Uklad Warszawski = GP-25 Koster/PSO-1)
#   - Dyskretna zebatka ustawien w prawym dolnym rogu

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
$backupDir = Join-Path $repo ("Backups\WpnAttachMenu_v2_1_" + $stamp)
New-Item -ItemType Directory -Path $backupDir -Force | Out-Null

Copy-Item -LiteralPath $extPath -Destination (Join-Path $backupDir "_custom_ext.script") -Force
if (Test-Path -LiteralPath $modPath) { Copy-Item -LiteralPath $modPath -Destination (Join-Path $backupDir "wpn_attach_menu.script") -Force }
if (Test-Path -LiteralPath $cfgPath) { Copy-Item -LiteralPath $cfgPath -Destination (Join-Path $backupDir "wpn_attach_menu.ltx") -Force }

$restoreCode = @"
# Restore_Backup.ps1 - Przywraca stan sprzed aktualizacji WpnAttachMenu v2.1 ($stamp)
`$ErrorActionPreference = "Stop"
`$src = Split-Path -Parent `$MyInvocation.MyCommand.Path
Copy-Item -LiteralPath (Join-Path `$src "_custom_ext.script") -Destination "$extPath" -Force
if (Test-Path -LiteralPath (Join-Path `$src "wpn_attach_menu.script")) { Copy-Item -LiteralPath (Join-Path `$src "wpn_attach_menu.script") -Destination "$modPath" -Force }
if (Test-Path -LiteralPath (Join-Path `$src "wpn_attach_menu.ltx"))    { Copy-Item -LiteralPath (Join-Path `$src "wpn_attach_menu.ltx")    -Destination "$cfgPath" -Force }
Write-Host "[OK] Przywrocono backup sprzed WpnAttachMenu v2.1 ($stamp)." -ForegroundColor Yellow
"@
[System.IO.File]::WriteAllText((Join-Path $backupDir "Restore_Backup.ps1"), ($restoreCode -replace "`r?`n", "`r`n"), [System.Text.Encoding]::ASCII)
Write-Host "[BACKUP] Zapisano w: $backupDir" -ForegroundColor Cyan

# 2. Konfiguracja misc\wpn_attach_menu.ltx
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

# 3. Zapis wpn_attach_menu.script (v2.1) z polskimi znakami w Windows-1250
$luaTemplate = @'
-- wpn_attach_menu.script (v2.1 - Crysis 2 3D Tracked Anchors + Compact Bars + Integrated Icons)
-- Menu szybkiej wymiany dodatkow broni w locie dla OGSR-Engine
-- Nowosci v2.1:
--   - Dynamiczne sledzenie 3D modelu broni przez kafelki (get_hud_attach_anchor z silnika C++):
--       [1] T{L}UMIK    -> koniec lufy (z cienkim lacznikiem do punktu 3D na broni)
--       [2] GRANATNIK   -> srodek lufy z lekkim offsetem ku srodkowi broni
--       [3] CELOWNIK    -> okolice spustu / poczatek kolby
--   - Usunieto prompt "Kliknij, aby zalozyc/zdjac" -> smukle, podluzne kafelki (46 px wysokosci)
--   - Ikony dodatkow rowniez dla broni ze zintegrowanym tlumikiem / granatnikiem / celownikiem:
--       NATO (FT-2000, LR-300, SIG, L85, G36...) -> M203 / SUSAT
--       Uklad Warszawski (Tunder/Groza, VAL, VSS, AK...) -> GP-25 Koster / PSO-1
--   - Prawy dolny rog: dyskretna ikonka zebatki rozwijajaca ustawienia klawisza i trybu.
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
-- Pomocniki gry: dzwieki, nazwy, ikony (NATO vs Uklad Warszawski), ramki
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

-- Rozpoznaje standard broni: NATO (true) vs Uklad Warszawski (false)
local function is_nato_weapon(wsect)
	local sini = system_ini()
	if not sini or not wsect or not sini:section_exist(wsect) then return false end

	-- 1. Najbardziej pewne: kaliber granatnika (m209 = NATO, vog = Uklad Warszawski)
	if sini:line_exist(wsect, "grenade_class") then
		local gc = string.lower(sini:r_string(wsect, "grenade_class") or "")
		if string.find(gc, "m209", 1, true) then return true end
		if string.find(gc, "vog", 1, true) then return false end
	end

	-- 2. Kaliber amunicji glownej
	if sini:line_exist(wsect, "ammo_class") then
		local ac = string.lower(sini:r_string(wsect, "ammo_class") or "")
		if string.find(ac, "5.56", 1, true) or string.find(ac, "7.62x51", 1, true)
		   or string.find(ac, "11.43", 1, true) or string.find(ac, "9x19", 1, true) then
			return true
		end
		if string.find(ac, "5.45", 1, true) or string.find(ac, "9x39", 1, true)
		   or string.find(ac, "7.62x39", 1, true) or string.find(ac, "7.62x54", 1, true)
		   or string.find(ac, "9x18", 1, true) then
			return false
		end
	end

	-- 3. Fallback po nazwie sekcji
	local low = string.lower(wsect)
	local nato_kw = { "fn2000", "ft2000", "f2000", "lr300", "sig", "l85", "g36", "mp5", "colt", "beretta", "usp", "ups", "hpsa", "walther", "m4", "scar" }
	for _, kw in ipairs(nato_kw) do
		if string.find(low, kw, 1, true) then return true end
	end
	return false
end

-- Dobiera odpowiednia ikonke z ui_icon_equipment dla zintegrowanego dodatku (status == 1)
local function get_integrated_icon_section(wsect, kind)
	local sini = system_ini()
	local nato = is_nato_weapon(wsect)

	local pref = nil
	if kind == "silencer" then
		pref = "wpn_addon_silencer"
	elseif kind == "launcher" then
		pref = nato and "wpn_addon_grenade_launcher_m203" or "wpn_addon_grenade_launcher"
	elseif kind == "scope" then
		pref = nato and "wpn_addon_scope_susat" or "wpn_addon_scope"
	end

	if pref and sini and sini:section_exist(pref) and sini:line_exist(pref, "inv_grid_x") then
		return pref
	end
	return nil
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

local function move_border4(b, x, y, w, h)
	local t = b.thick
	b.top:SetWndPos(x, y)
	b.bot:SetWndPos(x, y + h - t)
	b.left:SetWndPos(x, y + t)
	b.right:SetWndPos(x + w - t, y + t)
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

-- Rysuje ostra, minimalistyczna ikonke zebatki z pikseli CUIStatic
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

	add_bar(0, 0, 4, 18, col_fg)
	add_bar(0, 0, 18, 4, col_fg)
	add_bar(-5, -5, 4, 4, col_fg)
	add_bar( 5, -5, 4, 4, col_fg)
	add_bar(-5,  5, 4, 4, col_fg)
	add_bar( 5,  5, 4, 4, col_fg)
	add_bar(0, 0, 12, 12, col_fg)
	add_bar(0, 0, 6, 6, col_hole)

	return parts
end

local function set_gear_glyph_color(parts, col_fg, col_hole)
	for _, p in ipairs(parts) do
		p.st:SetColor(p.is_hole and col_hole or col_fg)
	end
end

-- Zbiera 3 sloty w kolejnosci Crysis 2:
--   [1] T{L}UMIK    (koniec lufy)
--   [2] GRANATNIK   (srodek lufy z lekkim offsetem ku srodkowi broni)
--   [3] CELOWNIK    (okolice spustu / poczatek kolby)
local function inspect_weapon_addons(wpn_obj, pending_consumed)
	local wsect = wpn_obj:section()
	local res = {
		wpn_obj  = wpn_obj,
		wpn_sect = wsect,
		wpn_name = get_item_display_name(wsect),
		slots    = {},
	}

	local ok_w, w  = safe_call(wpn_obj, "get_weapon")
	local ok_m, wm = safe_call(wpn_obj, "get_weapon_m")
	if not ok_w or not w or not ok_m or not wm then
		return nil
	end

	local sini = system_ini()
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

	-- [1] T{L}UMIK
	local sil_slot = {
		id              = "silencer",
		hotkey          = "1",
		title           = "T{L}UMIK",
		status          = w.silencer_status or 0,
		attached        = false,
		attached_s      = nil,
		integrated_icon = get_integrated_icon_section(wsect, "silencer"),
		candidates      = {},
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

	-- [2] GRANATNIK
	local gl_slot = {
		id              = "launcher",
		hotkey          = "2",
		title           = "GRANATNIK",
		status          = w.grenade_launcher_status or 0,
		attached        = false,
		attached_s      = nil,
		integrated_icon = get_integrated_icon_section(wsect, "launcher"),
		candidates      = {},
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

	-- [3] CELOWNIK
	local scope_slot = {
		id              = "scope",
		hotkey          = "3",
		title           = "CELOWNIK",
		status          = w.scope_status or 0,
		attached        = false,
		attached_s      = nil,
		integrated_icon = get_integrated_icon_section(wsect, "scope"),
		candidates      = {},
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
-- Okno UI: smukle paski Crysis 2 sledzace punkty 3D broni + zebatka ustawien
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
	self.tracked_once     = false

	self:Init(0, 0, 1024, 768)
	self:SetFont(GetFontLetterica16Russian())

	-- Odblokuj wylacznie ruch (WASD/kucanie/skok/sprint) + poza Crysis 2 w jednej rece
	pcall(function() self:SetAllowMovement(true) end)
	pcall(function() self:SetWeaponInspectPose(true) end)

	self:BuildLayout()
	self:RefreshUI(true)
	self:UpdateTracking(true)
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
		c.lead_line:SetColor(c.bd_hover)
		c.lead_dot:SetColor(c.bd_hover)
	else
		c.frame:SetColor(c.bg_norm)
		set_border4_color(c.border, c.bd_norm)
		c.accent:SetColor(c.ac_norm)
		c.num_bg:SetColor(c.bg_norm)
		set_border4_color(c.num_bd, c.bd_norm)
		c.lead_line:SetColor(c.bd_norm)
		c.lead_dot:SetColor(c.bd_norm)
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
	self.kx = kx

	-- Smukle, podluzne kafelki bez zbednego promptu "Kliknij..." (46 px wysokosci!)
	local card_w  = math.floor(236 * kx + 0.5)
	local card_h  = 46
	local num_w   = math.floor(24 * kx + 0.5)
	local num_h   = 24
	local num_gap = math.floor(5 * kx + 0.5)
	local lead_w  = math.floor(22 * kx + 0.5)

	-- Pozycje startowe / fallback (natychmiast przejmowane przez sledzenie 3D modelu broni!)
	local fallback_pos = {
		[1] = { x = math.floor(455 - card_w - num_w - num_gap), y = 165 },
		[2] = { x = math.floor(555 - card_w - num_w - num_gap), y = 285 },
		[3] = { x = math.floor(705 - card_w - num_w - num_gap), y = 465 },
	}

	local tex_bg  = "ui_frame_03_back"
	local tex_bar = "ui_button_ordinary_e"

	for idx = 1, 3 do
		local pos = fallback_pos[idx]
		local icon_w = math.floor(44 * kx + 0.5)
		local aw     = math.floor(20 * kx + 0.5)
		local ah     = 24

		local c = {
			x           = pos.x,
			y           = pos.y,
			cur_x       = pos.x,
			cur_y       = pos.y,
			w           = card_w,
			h           = card_h,
			num_w       = num_w,
			num_h       = num_h,
			num_gap     = num_gap,
			lead_w      = lead_w,
			aw          = aw,
			ah          = ah,
			icon_rel_x  = 6,
			icon_rel_y  = 19,
			icon_w      = icon_w,
			icon_h      = 24,
			icon_off_x  = 6,
			icon_off_y  = 19,
			text_rel_x  = icon_w + 11,
			text_w      = card_w - icon_w - 16,
			has_icon    = false,
			visible     = true,
			interactive = false,
			hovered     = false,
			bg_norm     = GetARGB(215, 148, 156, 166),
			bg_hover    = GetARGB(242, 212, 220, 230),
			bd_norm     = GetARGB(185, 125, 138, 152),
			bd_hover    = GetARGB(255, 228, 240, 252),
			ac_norm     = GetARGB(208, 82, 94, 108),
			ac_hover    = GetARGB(242, 118, 136, 154),
		}

		-- Tlo prostokatnego paska
		c.frame = make_rect_static(self, pos.x, pos.y, card_w, card_h, tex_bg, c.bg_norm)

		-- Cienki gorny pasek naglowka (16 px)
		c.accent = make_rect_static(self, pos.x + 1, pos.y + 1, card_w - 2, 16, tex_bar, c.ac_norm)

		-- Cienka 4-krawedziowa ramka (1 px)
		c.border = make_border4(self, pos.x, pos.y, card_w, card_h, 1, tex_bar, c.bd_norm)

		-- Naglowek slotu po lewej ("T{L}UMIK", "GRANATNIK", "CELOWNIK")
		c.title = CUIStatic()
		c.title:SetAutoDelete(true)
		c.title:Init(pos.x + 7, pos.y + 1, card_w - 14, 15)
		c.title:SetFont(GetFontLetterica16Russian())
		c.title:SetTextColor(255, 244, 248, 255)
		c.title:SetTextAlign(CGameFont.alLeft)
		self:AttachChild(c.title)

		-- Status po prawej stronie naglowka
		c.badge = CUIStatic()
		c.badge:SetAutoDelete(true)
		c.badge:Init(pos.x + 7, pos.y + 1, card_w - 14, 15)
		c.badge:SetFont(GetFontLetterica16Russian())
		c.badge:SetTextColor(255, 255, 232, 150)
		c.badge:SetTextAlign(CGameFont.alRight)
		self:AttachChild(c.badge)

		-- Mala ikonka dodatku (z ui\ui_icon_equipment)
		c.icon = CUIStatic()
		c.icon:SetAutoDelete(true)
		c.icon:Init(pos.x + c.icon_rel_x, pos.y + c.icon_rel_y, c.icon_w, c.icon_h)
		c.icon:InitTexture("ui\\ui_icon_equipment")
		c.icon:SetStretchTexture(true)
		c.icon:Show(false)
		self:AttachChild(c.icon)

		-- Pojedyncza, czytelna linia nazwy dodatku (zero zbednego "Kliknij, aby...")
		c.name = CUIStatic()
		c.name:SetAutoDelete(true)
		c.name:Init(pos.x + c.text_rel_x, pos.y + 23, c.text_w, 17)
		c.name:SetFont(GetFontLetterica16Russian())
		c.name:SetTextColor(255, 242, 246, 252)
		c.name:SetTextAlign(CGameFont.alLeft)
		self:AttachChild(c.name)

		-- Crysis-style numer slotu [1]/[2]/[3] od strony broni
		local nx = pos.x + card_w + num_gap
		local ny = math.floor(pos.y + (card_h - num_h) * 0.5)
		c.num_bg = make_rect_static(self, nx, ny, num_w, num_h, tex_bg, c.bg_norm)
		c.num_bd = make_border4(self, nx, ny, num_w, num_h, 1, tex_bar, c.bd_norm)
		c.num_lbl = CUIStatic()
		c.num_lbl:SetAutoDelete(true)
		c.num_lbl:Init(nx, ny + 3, num_w, num_h - 3)
		c.num_lbl:SetFont(GetFontLetterica18Russian())
		c.num_lbl:SetTextColor(255, 248, 252, 255)
		c.num_lbl:SetTextAlign(CGameFont.alCenter)
		c.num_lbl:SetText(tostring(idx))
		self:AttachChild(c.num_lbl)

		-- Cienka linia-lacznik + punkt kotwiczny na modelu 3D broni
		c.lead_line = make_rect_static(self, nx + num_w + 1, math.floor(pos.y + card_h * 0.5), lead_w, 1, tex_bar, c.bd_norm)
		c.lead_line:Show(false)
		c.lead_dot = make_rect_static(self, nx + num_w + lead_w, math.floor(pos.y + card_h * 0.5) - 2, math.max(3, math.floor(4 * kx + 0.5)), 4, tex_bar, c.bd_norm)
		c.lead_dot:Show(false)

		-- Klikalny obszar pokrywajacy caly pasek + jego znacznik numeru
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

		-- Strzalki "<" i ">" dla slotu [3] CELOWNIK (widoczne tylko przy wielu celownikach)
		if idx == 3 then
			local py = math.floor(pos.y + (card_h - ah) * 0.5)
			local px_prev = pos.x - aw - math.floor(4 * kx)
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

			local px_next = nx + num_w + math.floor(4 * kx)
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

	-- Komunikat gdy bron nie ma zadnych slotow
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

-- Plynnie przesuwa cala karte przez SetWndPos (bez resetowania tekstur, OriginalRect ani hover!)
function CUIWpnAttachMenu:MoveCardTo(idx, x, y, anchor_x, anchor_y)
	local c = self.cards[idx]
	local rx = math.floor(x + 0.5)
	local ry = math.floor(y + 0.5)
	c.cur_x = x
	c.cur_y = y
	c.x = rx
	c.y = ry

	c.frame:SetWndPos(rx, ry)
	c.accent:SetWndPos(rx + 1, ry + 1)
	move_border4(c.border, rx, ry, c.w, c.h)
	c.title:SetWndPos(rx + 7, ry + 1)
	c.badge:SetWndPos(rx + 7, ry + 1)
	c.icon:SetWndPos(rx + c.icon_off_x, ry + c.icon_off_y)
	c.name:SetWndPos(rx + (c.has_icon and c.text_rel_x or 8), ry + 23)

	local nx = rx + c.w + c.num_gap
	local ny = math.floor(ry + (c.h - c.num_h) * 0.5)
	c.num_bg:SetWndPos(nx, ny)
	move_border4(c.num_bd, nx, ny, c.num_w, c.num_h)
	c.num_lbl:SetWndPos(nx, ny + 3)
	c.btn:SetWndPos(rx, ry)

	if idx == 3 and c.btn_prev and c.btn_next then
		local py = math.floor(ry + (c.h - c.ah) * 0.5)
		local px_prev = rx - c.aw - math.floor(4 * self.kx)
		local px_next = nx + c.num_w + math.floor(4 * self.kx)
		c.btn_prev:SetWndPos(px_prev, py)
		move_border4(c.btn_prev_bd, px_prev, py, c.aw, c.ah)
		c.btn_next:SetWndPos(px_next, py)
		move_border4(c.btn_next_bd, px_next, py, c.aw, c.ah)
	end

	-- Cienki poziomy lacznik + kropka w punkcie 3D broni (jesli aktywne sledzenie 3D)
	if c.visible and anchor_x and anchor_y then
		local line_start = nx + c.num_w + 1
		local line_len = math.floor(anchor_x - line_start)
		local mid_y = math.floor(ry + c.h * 0.5)
		if line_len >= 4 and line_len <= 110 and math.abs(anchor_y - mid_y) <= 44 then
			c.lead_line:SetWndPos(line_start, mid_y)
			c.lead_line:SetWndSize(line_len, 1)
			c.lead_line:Show(true)
			local dot_w = math.max(3, math.floor(4 * self.kx + 0.5))
			c.lead_dot:SetWndPos(math.floor(anchor_x - dot_w * 0.5), math.floor(anchor_y - 2))
			c.lead_dot:Show(true)
		else
			c.lead_line:Show(false)
			c.lead_dot:Show(false)
		end
	else
		c.lead_line:Show(false)
		c.lead_dot:Show(false)
	end
end

-- Aktualizuje pozycje kafelkow na podstawie rzutowanych punktow 3D z silnika (get_hud_attach_anchor)
function CUIWpnAttachMenu:UpdateTracking(snap)
	if type(get_hud_attach_anchor) ~= "function" then return end

	local targets = {}
	local anchors = {}
	local any_valid = false

	for idx = 1, 3 do
		local c = self.cards[idx]
		if c and c.visible then
			local ok, pt = pcall(get_hud_attach_anchor, idx)
			if ok and pt and pt.x and pt.y and pt.x > 40 and pt.x < 990 and pt.y > 20 and pt.y < 740 then
				any_valid = true
				anchors[idx] = { x = pt.x, y = pt.y }
				local total_w = c.w + c.num_gap + c.num_w
				local tx = pt.x - c.lead_w - total_w
				local ty = pt.y - c.h * 0.5

				-- Bezpieczne granice ekranu (z rezerwa na minimape po lewej na dole i zebatke po prawej na dole)
				local min_x = 16
				local max_x = 1024 - total_w - 28
				if tx < min_x then tx = min_x end
				if tx > max_x then tx = max_x end

				local min_y = 32
				local max_y = 664 - c.h
				if ty < min_y then ty = min_y end
				if ty > max_y then ty = max_y end

				targets[idx] = { x = tx, y = ty }
			end
		end
	end

	if not any_valid then return end

	-- Zapobieganie nachodzeniu widocznych kafelkow w pionie (np. na krotkich pistoletach / bullpupach)
	local vis_list = {}
	for idx = 1, 3 do
		if targets[idx] then
			table.insert(vis_list, idx)
		end
	end
	local min_sep = 56
	for i = 2, #vis_list do
		local prev_t = targets[vis_list[i - 1]]
		local curr_t = targets[vis_list[i]]
		if curr_t.y < prev_t.y + min_sep then
			curr_t.y = prev_t.y + min_sep
		end
	end
	-- Jesli dolny kafelek zostal wypchniety zbyt nisko, podnies cala grupe do gory
	if #vis_list > 0 then
		local last_t = targets[vis_list[#vis_list]]
		local max_y = 664 - self.cards[1].h
		if last_t.y > max_y then
			local shift = last_t.y - max_y
			for _, idx in ipairs(vis_list) do
				targets[idx].y = math.max(28, targets[idx].y - shift)
			end
		end
	end

	local elapsed = time_global() - self.open_time
	local base_alpha = (snap or not self.tracked_once) and 1.0 or ((elapsed < 380) and 0.36 or 0.14)

	for _, idx in ipairs(vis_list) do
		local c = self.cards[idx]
		local t = targets[idx]
		local a = anchors[idx]
		-- Gdy kursor jest na kafelku, mocno wytlumiamy ruch od biegu, zeby kafelek nie uciekal spod myszy!
		local alpha = (c.hovered and not snap) and 0.04 or base_alpha
		local nx = c.cur_x + (t.x - c.cur_x) * alpha
		local ny = c.cur_y + (t.y - c.cur_y) * alpha
		if snap or not self.tracked_once or math.abs(nx - c.cur_x) > 0.35 or math.abs(ny - c.cur_y) > 0.35 then
			self:MoveCardTo(idx, nx, ny, a.x, a.y)
		end
	end

	self.tracked_once = true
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

function CUIWpnAttachMenu:SetCardIcon(c, section, alpha)
	local grid = get_icon_grid(section)
	if not grid then
		c.has_icon = false
		c.icon:Show(false)
		c.name:SetWndPos(c.x + 8, c.y + 23)
		c.name:SetTextAlign(CGameFont.alCenter)
		return
	end
	local kx = self.kx
	local px_w = grid.w * 50
	local px_h = grid.h * 50
	local draw_w = px_w * kx
	local draw_h = px_h
	local scale = math.min(c.icon_w / math.max(draw_w, 1), c.icon_h / math.max(draw_h, 1))
	if scale > 0.48 then scale = 0.48 end
	local fw = math.max(8, math.floor(draw_w * scale + 0.5))
	local fh = math.max(8, math.floor(draw_h * scale + 0.5))
	c.icon_off_x = math.floor(c.icon_rel_x + (c.icon_w - fw) * 0.5)
	c.icon_off_y = math.floor(c.icon_rel_y + (c.icon_h - fh) * 0.5)
	c.has_icon = true

	c.icon:Init(c.x + c.icon_off_x, c.y + c.icon_off_y, fw, fh)
	c.icon:InitTexture("ui\\ui_icon_equipment")
	c.icon:SetStretchTexture(true)
	set_orig_rect(c.icon, grid.x * 50, grid.y * 50, px_w, px_h)
	c.icon:SetColor(GetARGB(alpha or 255, 255, 255, 255))
	c.icon:Show(true)

	c.name:SetWndPos(c.x + c.text_rel_x, c.y + 23)
	c.name:SetTextAlign(CGameFont.alLeft)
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

		show_border4(c.border, visible)
		c.frame:Show(visible)
		c.accent:Show(visible)
		c.title:Show(visible)
		c.badge:Show(visible)
		c.name:Show(visible)
		c.num_bg:Show(visible)
		show_border4(c.num_bd, visible)
		c.num_lbl:Show(visible)
		c.btn:Show(visible and (slot.status == 2))
		if not visible then
			c.lead_line:Show(false)
			c.lead_dot:Show(false)
		end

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
			c.name:SetTextColor(175, 154, 160, 168)
			self:SetCardIcon(c, nil, 0)
		elseif slot.status == 1 then
			-- Dodatek zintegrowany na stale: pokazujemy mala ikonke (tlumik / M203 / GP-25 / luneta) + napis Zintegrowany
			c.interactive = false
			c.bg_norm  = GetARGB(212, 144, 156, 168)
			c.bd_norm  = GetARGB(185, 118, 154, 190)
			c.ac_norm  = GetARGB(200, 72, 102, 132)
			c.badge:SetText("STA{L}Y")
			c.badge:SetTextColor(255, 205, 230, 255)
			c.name:SetText("Zintegrowany")
			c.name:SetTextColor(238, 214, 228, 244)
			self:SetCardIcon(c, slot.integrated_icon, 225)
		else
			local is_sel_attached = (slot.attached and sel and sel.sect == slot.attached_s)
			local disp_sect = (sel and sel.sect) or slot.attached_s

			if is_sel_attached then
				-- ZALOZONY (bursztynowy akcent)
				c.interactive = true
				c.bg_norm  = GetARGB(220, 158, 164, 170)
				c.bg_hover = GetARGB(244, 222, 212, 196)
				c.bd_norm  = GetARGB(235, 235, 162, 54)
				c.bd_hover = GetARGB(255, 255, 214, 108)
				c.ac_norm  = GetARGB(228, 196, 126, 36)
				c.ac_hover = GetARGB(252, 230, 156, 54)
				c.badge:SetText("ZA{L}O{Z}ONY")
				c.badge:SetTextColor(255, 255, 244, 202)
				c.name:SetText(get_item_display_name(disp_sect))
				c.name:SetTextColor(255, 254, 250, 240)
				self:SetCardIcon(c, disp_sect, 255)
			elseif sel and sel.count > 0 then
				-- DOSTEPNY W PLECAKU (zielen gotowosci Crysis)
				c.interactive = true
				c.bg_norm  = GetARGB(220, 150, 164, 160)
				c.bg_hover = GetARGB(244, 198, 232, 218)
				c.bd_norm  = GetARGB(228, 78, 198, 134)
				c.bd_hover = GetARGB(255, 134, 248, 184)
				c.ac_norm  = GetARGB(222, 50, 148, 96)
				c.ac_hover = GetARGB(250, 70, 184, 122)
				local cnt_txt = (sel.count > 1) and ("PLECAK x" .. sel.count) or "W PLECAKU"
				c.badge:SetText(cnt_txt)
				c.badge:SetTextColor(255, 212, 255, 230)
				c.name:SetText(get_item_display_name(sel.sect))
				c.name:SetTextColor(255, 238, 252, 244)
				self:SetCardIcon(c, sel.sect, 245)
			else
				-- BRAK W PLECAKU
				c.interactive = false
				c.bg_norm  = GetARGB(200, 138, 144, 152)
				c.bd_norm  = GetARGB(148, 108, 116, 126)
				c.ac_norm  = GetARGB(178, 82, 90, 100)
				c.badge:SetText("BRAK")
				c.badge:SetTextColor(198, 178, 184, 192)
				c.name:SetText(get_item_display_name(disp_sect))
				c.name:SetTextColor(196, 178, 184, 192)
				self:SetCardIcon(c, disp_sect, 100)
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
	self:UpdateTracking(true)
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

	-- Plynne sledzenie modelu 3D broni na ekranie
	self:UpdateTracking(false)

	-- Opoznione odswiezenie po przetworzeniu GE_DESTROY / spawn dodatku przez silnik
	if self.refresh_at > 0 and now >= self.refresh_at then
		self.refresh_at = 0
		self:RefreshUI(false)
	end
end

function CUIWpnAttachMenu:OnKeyboard(dik, keyboard_action)
	CUIScriptWnd.OnKeyboard(self, dik, keyboard_action)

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
Write-Host "[OK] Zaktualizowano $modPath (v2.1, Windows-1250)" -ForegroundColor Green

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

Write-Host "`n=== WpnAttachMenu v2.1 (3D Tracked Crysis 2 Style) GOTOWY! ===" -ForegroundColor Yellow
