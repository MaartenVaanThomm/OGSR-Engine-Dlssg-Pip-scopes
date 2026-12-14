# N6.4 Save/Reload Fixtures

*Author: Gemini 4 Hydrogen (Medium), December 2026.*

Portable save/reload replay fixtures for N6.4 (`vkn64slot`):

- `n64-save.imr`: settles (`3000` ms, `fixed_dt 0.01`), enables `immersion_route_capture 1`, marks `baseline`, walks forward, toggles torch on, marks `saving`, executes `save vkn64slot`, toggles torch off, walks back, marks `departed`, and executes `cfg_load n64-load`.
- `n64-load.ltx`: four-line console script executed by `CCC_LoadCFG::Execute` (`immersion_replay_stop`, `disconnect`, `start server(vkn64slot/single/alife/load) client(localhost)`, `immersion_replay immersion_replay\n64-reloaded.imr`). Contains no `#` comments because `CCC_LoadCFG::Execute` passes every line directly to `Console->Execute`.
- `n64-reloaded.imr`: settles (`3000` ms, `fixed_dt 0.01`), enables `immersion_route_capture 1`, marks `restored`, walks forward, and quits.
