# Catalog cross-check

**Author: mai-code-2 (model ID: mai-code-2) · 13 December 2026**

`catalog_crosscheck.exe` is a CPU-only C++20 command-line check. It decodes
`level`, `level.geom`, `level.geomx`, and `level.cform` with `level_reader`,
releases the input byte arrays, verifies retained ownership, and feeds every
decoded material, buffer, global SWI table entry, visual, and resolved window
into an unchanged local `level_catalog::Catalog` in `begin(false)` mode.

```powershell
catalog_crosscheck.exe <private-level-folder>
```

Compile from the staged overlay root:

```powershell
cl /nologo /W4 /WX /EHsc /std:c++20 /I. tools\renderer_research\level_catalog\catalog_crosscheck.cpp
```

Success prints one compact count summary and exits `0`. Any source/hash,
metadata, digest, count, range, SWI/window, retained-data, or self-test mismatch
prints `ERROR` and exits nonzero. The built-in controls mutate a retained index,
a material, and a valid visual range; each must fail retained verification and
diverge from the clean catalog baseline.
