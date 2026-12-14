"""Compile the desktop editor's firmware 40 catalog into the standalone CLAP."""
import json
from pathlib import Path

root = Path(__file__).resolve().parents[1]
effects = json.loads((root / "tankpro/effects.json").read_text(encoding="utf-8"))
effects[2] = effects[1]
assert len(effects) == 10 and effects[2][15][0] == "Pitch shifter"
with (root / "build/effect_catalog.h").open("w", encoding="utf-8") as out:
    print("static constexpr Block catalog[]={", file=out)
    for models in effects:
        assert 1 <= len(models) <= 32
        print("    {%d, {" % len(models), file=out)
        for name, knobs in models:
            assert 1 <= len(knobs) <= 12
            print("        {L%s, %d, {" % (json.dumps(name), len(knobs)), file=out)
            for label, low, high, default in knobs:
                assert -100 <= low <= default <= high <= 2000
                print("            {L%s, %d, %d, %d}," % (json.dumps(label), low, high, default), file=out)
            print("        }},", file=out)
        print("    }},", file=out)
    print("};", file=out)

    # Preserve the original pitch envelope at index 0 and CLAP ID 1.
    lanes = []
    for b, models in enumerate(effects):
        for m, (name, knobs) in enumerate(models):
            for k, (label, *_) in enumerate(knobs):
                lane_id = 1 if (b, m, k) == (2, 15, 0) else 2 + (b * 32 + m) * 12 + k
                lanes.append((lane_id, b, m, k))
    # Reserve IDs above the model catalog for preset and bypass commands.
    lanes.append((4096, -1, -1, -1))
    lanes.extend((4097 + b, b, -1, -1) for b in range(len(effects)))
    print("static constexpr Lane lanes[]={", file=out)
    for lane in sorted(lanes):
        print("    {%d, %d, %d, %d}," % lane, file=out)
    print("};", file=out)
