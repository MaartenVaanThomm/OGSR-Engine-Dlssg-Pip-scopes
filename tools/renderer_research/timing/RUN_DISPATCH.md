# Sun dispatch runner

Author: gpt-6.1-terra

PowerShell 7: `./tools/renderer_research/timing/run_dispatch.ps1 -Game <disposable-install> -Output <new-directory> -Revision <40-hex-revision> -ExeHash <64-hex-SHA256> -Mode control` (or `cpu-detail`). The default is read-only dry run; add `-Execute` to run. The output parent must exist outside the installation and the installation must contain `.r4-disposable`. Stop all xrEngine processes first. The runner uses the installed executable as-is and rejects a hash mismatch; the revision is a caller-supplied label, not independently verified.

The runner creates `inline.ltx` by changing the single `r_mt_sun_draw on` line to off byte-for-byte, then runs warmups `0s 0i` followed by `1a 1b 2b 2a 3a 3b 4b 4a 5a 5b` serially. It archives logs, bench CSVs, end profiles and metadata in the format consumed by `python -B tools/renderer_research/timing/sun_pairs.py <output> --mode <mode>`. Run that reporter to validate the completed measurements; the runner only checks output uniqueness and the logged CSV path.

It saves `original-user_ogsr.ltx` in the output before modifying the active profile and restores it in `finally`. A crash, power loss, forced termination, or filesystem failure can bypass restoration; recover from that copy manually. The marker and reparse checks reduce accidental damage but are not a security boundary or lock against concurrent changes. Input hashes and a content hash are checked between runs, not continuously; an external writer can race these checks. Existing logs and replay files remain in the install, and a failed run leaves a partial output directory. The script does not copy or restore the executable. See [SUN_PAIRS.md](SUN_PAIRS.md) for interpretation and measurement limits.
