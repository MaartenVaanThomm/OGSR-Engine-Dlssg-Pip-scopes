# Flat shader marker diagnostic

Author: GPT-6.1 Terra.

`deffer_base_flat.ps` is an independent replacement asset for the r3 shader of the same name. Stage it as that shader in a disposable test copy using the existing r3 includes. It preserves the encoded normal, position, material, hemi, velocity and hotness outputs while writing RGBA (17, 103, 229, 191)/255 to RT1. This deliberately changes the rendered material. No other shader asset is required.

Run an ordered twin capture with the exact command-line argument `-r4_marker` alongside the existing twin capture options. For each opaque view's format-28 RT1 readback it logs `R4MARK FRAME VIEW ORIGINAL_COUNT TWIN_COUNT`, comparing exact RGBA bytes, excluding row padding. Unsupported RT1 formats produce an R4TWIN error. The diagnostic requires the normal twin capture; the flag does not enable it.

Run `python -B tools/renderer_research/override/verify.py LOG` for a staged override capture. It requires the complete ordered twin ledger to pass and exactly two ordered marker records, PiP then main, with positive equal original and twin counts in each view. Use `--absent` for a control capture, requiring both counts to be zero in both views. The shader must cover visible pixels in each view; a zero count fails the positive test. Accidental matching colors can affect counts. These checks do not prove which shader produced matching pixels, or verify capture timing and coverage beyond the twin ledger's documented limits.

Run CPU-only tests with `python -B -m unittest discover -s tools/renderer_research/override -p "test_*.py"`.
