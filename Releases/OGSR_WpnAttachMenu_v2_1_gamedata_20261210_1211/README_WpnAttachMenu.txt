=====================================================================
  S.T.A.L.K.E.R. OGSR - Weapon Attachment Menu (v2.1 - Crysis 2 Style)
  Szybka wymiana dodatkow broni w locie z 3D sledzeniem punktow broni
=====================================================================

TRYB BEZKONFLIKTOWY (CZYSTA WARSTWA GAMEDATA): brak EXE, zero nadpisywania plikow bazowych.

ZAWARTOSC PACZKI (TYLKO GAMEDATA):
  gamedata\scripts\wpn_attach_menu.script   - glowny modul UI Crysis 2 + logika montazu/demontazu
  gamedata\config\misc\wpn_attach_menu.ltx  - konfiguracja (klawisz, tryb, dzwieki, puste sloty)
  Hook_WpnAttachMenu.ps1 / .bat             - bezpieczny, bezkonfliktowy instalator 1-linijkowego hooka
  Unhook_WpnAttachMenu.ps1                  - czyste usuniecie hooka przy odinstalowaniu warstwy

WSPOLPRACA Z SILNIKIEM (OGSR-Fork C++):
  Paczka nie zawiera XR_3DA.exe. Z silnikiem posiadajacym patch CrysisPose + WalkableMenu (v2.2)
  automatycznie aktywuje:
    - Chodzenie, kucanie, skok i sprint (WASD) podczas otwartego menu (kamera i strzal zablokowane),
    - Plynna jednoreczna poze broni w stylu Crysis 2,
    - Dynamiczne sledzenie 3D modelu broni przez kafelki (get_hud_attach_anchor).
  Na czystym OGSR bez patcha C++ skrypt nadal dziala poprawnie w trybie statycznym (bezpieczny fallback).

INSTALACJA JAKO WARSTWA NA BUILD MODDINGOWY:
  1. Skopiuj folder "gamedata" na wierzch swojego buildu moddingowego
     (lub dodaj folder jako warstwe w Mod Organizer 2 / JSGME / OvGME).
  2. Podepnij 1-linijkowy hook startowy (WYBIERZ JEDNA Z METOD):
     a) Automatycznie (1 klik): wypakuj paczke do katalogu gry i uruchom Hook_WpnAttachMenu.bat.
     b) Z wlasnego skryptu budujacego modpack:
        powershell -NoProfile -ExecutionPolicy Bypass -File "Hook_WpnAttachMenu.ps1" -GameRoot "<KATALOG_GRY>"
     c) Recznie: dopisz w on_add_actor(actor) w _custom_ext.script
        (lub po db.add_actor(self.object) w bind_stalker.script):
        if wpn_attach_menu then wpn_attach_menu.start() end

STEROWANIE I FUNKCJE W GRZE:
  - Przytrzymaj [B] z bronia w rekach -> otwiera kompaktowe paski podpiete do modelu 3D broni:
      [1] TLUMIK    - koniec lufy (ikona rowniez dla zintegrowanych tlumikow)
      [2] GRANATNIK - srodek lufy (dla zintegrowanych: NATO = M203, Uklad Warszawski = GP-25 Koster)
      [3] CELOWNIK  - okolice spustu/komory (strzalki < / > lub klawisze lewo/prawo przy wielu lunetach)
  - LPM na kafelku lub klawisze 1 / 2 / 3 -> montaz / demontaz / podmiana dodatku z plecaka.
  - Ikonka zebatki w prawym dolnym rogu -> rozwija ustawienia (zmiana klawisza, Trzymaj/Przelacz,
    ukrywanie pustych slotow); ponowne klikniecie zebatki zapisuje ustawienia i zamyka panel.

KOMENDY KONSOLI SILNIKA (STROJENIE POZY W LOCIE):
  g_attach_pose_enable   (0/1, domyslnie 1)
  g_attach_pose_onehand  (0/1, domyslnie 1 - lewa reka schodzi poza kadr)
  g_attach_pose_yaw      (domyslnie -44)
  g_attach_pose_pitch    (domyslnie -34)
  g_attach_pose_roll     (domyslnie -24)
  g_attach_pose_x / y / z (domyslnie 0.00 / 0.09 / 0.26)
  g_attach_pose_pivot_z  (domyslnie 0.38)
  g_attach_pose_speed    (domyslnie 8.0)

Build stamp  : 20261210_1211
Script SHA256: 27F5E6BF824C6CDB369909F5003EB8EA76B503EBD4DCCC46009BFAD50C83BDD7
