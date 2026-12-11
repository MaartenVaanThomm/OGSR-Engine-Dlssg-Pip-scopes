=====================================================================
  S.T.A.L.K.E.R. OGSR - Weapon Attachment Menu (v1.3)
  Szybka wymiana dodatkow broni w locie (styl S.T.A.L.K.E.R. 2)
=====================================================================

TRYB BEZKONFLIKTOWY (WARSTWA): gamedata\ nie nadpisuje zadnych plikow bazowych ani innych modow.

WYMAGANIA:
  - S.T.A.L.K.E.R.: Shadow of Chernobyl na silniku OGSR-Engine (x64)
  - 100% mod skryptowy (Lua) - NIE wymaga modyfikacji ani rekompilacji XR_3DA.exe.
  - W pelni kompatybilny z True 3D PiP Scopes oraz NVIDIA DLSS-G.

ZAWARTOSC WARSTWY:
  gamedata\scripts\wpn_attach_menu.script   - glowny modul UI i logiki montazu/demontazu
  gamedata\config\misc\wpn_attach_menu.ltx  - ustawienia domyslne (klawisz, tryb, dzwieki)
  Hook_WpnAttachMenu.ps1 / .bat             - bezpieczny, bezkonfliktowy instalator 1-linijkowego hooka
  Unhook_WpnAttachMenu.ps1                  - czyste usuniecie hooka przy odinstalowaniu warstwy

INSTALACJA JAKO WARSTWA NA BUILD MODDINGOWY:
  1. Skopiuj folder "gamedata" z tej paczki na wierzch swojego buildu moddingowego
     (albo dodaj caly folder jako oddzielna warstwe w Mod Organizer 2 / JSGME / OvGME).
  2. Podepnij 1-linijkowy hook startowy (WYBIERZ JEDNA Z METOD):
     a) Automatycznie (1 klik): wypakuj paczke do katalogu gry i uruchom Hook_WpnAttachMenu.bat.
     b) Z wlasnego skryptu budujacego modpack:
        powershell -NoProfile -ExecutionPolicy Bypass -File "Hook_WpnAttachMenu.ps1" -GameRoot "<KATALOG_GRY>"
     c) Recznie (np. w MO2): dopisz ponizsza linijke w on_add_actor(actor) w _custom_ext.script
        (lub po db.add_actor(self.object) w bind_stalker.script):
        if wpn_attach_menu then wpn_attach_menu.start() end

STEROWANIE W GRZE:
  - Przytrzymaj [B] z bronia w rekach -> otwiera taktyczne karty dodatkow wokol broni:
      GORA  [1] Celownik (ze strzalkami < / > lub Q / E przy wielu celownikach)
      LEWO  [2] Tlumik (nie zaslania modelu 3D broni po prawej stronie)
      DOL   [3] Granatnik
  - LPM na karcie lub klawisze 1 / 2 / 3 -> montaz / demontaz / podmiana dodatku z plecaka.
  - Na dolnym pasku okna znajduja sie przyciski:
      [Klawisz: B]   - zmiana klawisza wywolania w locie (zapisuje do save i .ltx)
      [Tryb: Trzymaj / Przelacz] - przelaczanie miedzy przytrzymaniem a kliknieciem

KONFIGURACJA (gamedata\config\misc\wpn_attach_menu.ltx):
  key         = DIK_B     ; dowolny kod DIK_keys (np. DIK_B, DIK_T, DIK_J, DIK_V)
  hold_mode   = true      ; true = przytrzymanie, false = przelacznik
  play_sounds = true      ; dzwieki montazu/demontazu dodatkow
  show_empty  = false     ; false = ukrywa nieobslugiwane sloty danej broni

Build stamp : 20261210_0001
Script SHA256: F1FBB0F73E544817601B8BC8931DD98148E96D54F73ED17C40C42DF2D85543E6
