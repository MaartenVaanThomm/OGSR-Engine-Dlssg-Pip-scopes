"""Emit private test overlays from the tracked R4 sources without editing a game."""
import argparse
import hashlib
from pathlib import Path

SOURCE = Path(__file__).resolve().parents[3] / "Game/Resources_SoC_1.0006/gamedata/shaders/r3"
GEOMETRY = (b"float4 hpos : SV_Position;", b"float3 w_P : POSITION0;", b"float3 v_P : POSITION1;")


def variant(data, stage):
    if stage not in ("vs", "gs", "ps"):
        raise ValueError("unexpected shader stage")
    for field in ((b"float2 reticle_tc;",) if stage == "ps" else GEOMETRY):
        if data.count(field) != 1 or b"precise " + field in data:
            raise ValueError(f"{stage} declaration changed: {field!r}")
        data = data.replace(field, b"precise " + field)
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="a new directory outside the game")
    args = parser.parse_args()
    outputs = {}
    for stage in ("vs", "gs", "ps"):
        path = SOURCE / ("3dss_reticle." + stage)
        outputs[path.name] = variant(path.read_bytes(), stage)
    args.output.mkdir(exist_ok=False)
    for name, data in outputs.items():
        with (args.output / name).open("xb") as stream:
            stream.write(data)
        print(hashlib.sha256(data).hexdigest(), name)


if __name__ == "__main__":
    main()
