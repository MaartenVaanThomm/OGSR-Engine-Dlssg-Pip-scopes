"""Source-level shadow producer contract for the offline vanilla Cordon path.

GPT-6.2 Sol (Codex), December 2026. This census covers the listed blenders
and R4's VS naming rule. It does not establish which assets reach them.
Particle passes and the unconditional Screen_SET stub are negative cases
in the C++ test. Neither is a supported mesh caster.
"""

import re
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
LAYERS = ROOT / "ogsr_engine/Layers"
BLENDERS = (
    "xrRender/Blender_BmmD.cpp",
    "xrRender/Blender_tree.cpp",
    "xrRender/Blender_Model_EbB.cpp",
    "xrRenderPC_R4/blender_deffer_model.cpp",
    "xrRenderPC_R4/blender_deffer_aref.cpp",
    "xrRenderPC_R4/blender_deffer_flat.cpp",
)
SHADOW_CASES = {"SE_R2_SHADOW", "SE_R2_SHADOW_LIGHTS"}
TREE_CASE = BLENDERS[1]
MODEL_VS = {"shadow_direct_model", "shadow_direct_model_aref"}
KNOWN_REJECTED = {
    ("shadow_direct_tree_s_aref", "shadow_direct_base_aref"),
    # Skinning mode -1 leaves the resource name unsuffixed.
    ("shadow_direct_model", "dumb"),
    ("shadow_direct_model_aref", "shadow_direct_base_aref"),
}

STRING = r'"(?:\\.|[^"\\])*"'
CPP_TEXT = re.compile(rf"""{STRING}|'(?:\\.|[^'\\])*'|//[^\n]*|/\*[\s\S]*?\*/""")
BRACE = re.compile(rf"""{STRING}|'(?:\\.|[^'\\])*'|[{{}}]""")
CASE = re.compile(r"\b(?:case\s+(\w+)|default)\s*:")
PASS = re.compile(r"\b(r_\w*Pass|uber_\w+)\s*\(")


def active_cpp(source):
    return CPP_TEXT.sub(
        lambda match: " " if match[0].startswith("/") else match[0], source
    )


def body_after(source, signature):
    depth = 1
    for token in BRACE.finditer(source, signature.end()):
        if token[0] == "{":
            depth += 1
        elif token[0] == "}":
            depth -= 1
            if depth == 0:
                return source[signature.end():token.start()]
    raise AssertionError("Unterminated C++ body")


def shadow_cases(source):
    for switch in re.finditer(r"\bswitch\s*\(\s*C\.iElement\s*\)\s*\{", source):
        body = body_after(source, switch)
        labels = list(CASE.finditer(body))
        for index, label in enumerate(labels):
            if label[1] in SHADOW_CASES:
                end = labels[index + 1].start() if index + 1 < len(labels) else len(body)
                yield label[1], body[label.end():end]


def literal_pairs(body):
    if "tess_shadow" in body:
        raise AssertionError("Active tess_shadow reference in a shadow producer")
    pairs = set()
    for call in PASS.finditer(body):
        args = re.match(
            rf'\s*({STRING})\s*,\s*({STRING})\s*,\s*(?:TRUE|FALSE)\b',
            body[call.end():],
        )
        if call[1] != "r_Pass" or not args:
            raise AssertionError(f"Unrecognized shadow pass near {body[call.start():][:100]!r}")
        pairs.add((args[1][1:-1], args[2][1:-1]))
    return pairs


class TestShadowProducers(unittest.TestCase):
    def source(self, path):
        return active_cpp((LAYERS / path).read_text(encoding="utf-8-sig"))

    def tree_pairs(self, source, body):
        # Resolve the shared oBlend condition on both stages. A Cartesian
        # product of the four VS names and two PS names would add false pairs.
        selection = re.search(
            rf'if\s*\(oNotAnTree\.value\)\s*\{{\s*tvs\s*=\s*{STRING};\s*'
            rf'if\s*\(oBlend\.value\)\s*tvs_s\s*=\s*({STRING});\s*'
            rf'else\s*tvs_s\s*=\s*({STRING});\s*\}}\s*'
            rf'else\s*\{{\s*tvs\s*=\s*{STRING};\s*'
            rf'if\s*\(oBlend\.value\)\s*tvs_s\s*=\s*({STRING});\s*'
            rf'else\s*tvs_s\s*=\s*({STRING});\s*\}}',
            source,
        )
        self.assertIsNotNone(selection, "Review the tree VS selection")
        self.assertEqual(len(re.findall(r"\btvs_s\s*=(?!=)", source)), 4)
        self.assertRegex(
            body,
            rf'^\s*if\s*\(oBlend\.value\)\s*\{{\s*C\.r_Pass\(\s*tvs_s,\s*{STRING},'
            rf'[^{{}}]*\}}\s*else\s*\{{\s*C\.r_Pass\(\s*tvs_s,\s*{STRING},',
            "Review the tree PS selection",
        )
        self.assertEqual(len(re.findall(r"\btvs_s\b", body)), 2)
        pairs = set()
        for offset in (0, 2):
            vertices = iter(selection.groups()[offset:offset + 2])
            resolved = re.sub(r"\btvs_s\b", lambda _: next(vertices), body)
            pairs.update(literal_pairs(resolved))
        return pairs

    def model_suffixes(self):
        source = self.source("xrRenderDX10/dx10ResourceManager_Resources.cpp")
        signature = re.search(r"\bCResourceManager::_CreateVS\([^)]*\)\s*\{", source)
        self.assertIsNotNone(signature)
        body = body_after(source, signature)
        self.assertRegex(
            body,
            r'^\s*xr_string res_name = _name;\s*'
            r'if\s*\(Render->shader_option_skinning\(\) >= 0\)\s*'
            r'res_name \+= "_" \+ std::to_string\(Render->shader_option_skinning\(\)\);\s*'
            r'LPCSTR name = res_name\.c_str\(\);',
        )
        self.assertRegex(body, r"\b_vs->set_name\(name\)")
        skeleton = self.source("xrRender/SkeletonX.cpp")
        modes = set(re.findall(r"->shader_option_skinning\(\s*([^)]*?)\s*\)", skeleton))
        self.assertEqual(modes, {"-1", "0", "1", "2", "3", "4"})
        return {f"_{mode}" if int(mode) >= 0 else "" for mode in modes}

    def census(self, sources):
        helper = self.source("xrRender/uber_deffer.cpp")
        signature = re.search(r"\bvoid uber_shadow\([^)]*\)\s*\{", helper)
        self.assertIsNotNone(signature)
        flat_body = body_after(helper, signature)

        pairs = set()
        for path, source in sources.items():
            cases = list(shadow_cases(source))
            self.assertEqual({label for label, _ in cases}, SHADOW_CASES, path)
            for _, body in cases:
                if not body.strip():  # Shared body after adjacent case labels.
                    continue
                if path == TREE_CASE:
                    pairs.update(self.tree_pairs(source, body))
                else:
                    if path == BLENDERS[-1]:
                        body, count = re.subn(
                            r'\buber_shadow\(\s*C\s*,\s*"base"\s*\)\s*;',
                            lambda _: flat_body,
                            body,
                        )
                        self.assertEqual(count, 1, "Review the flat shadow helper call")
                    pairs.update(literal_pairs(body))

        suffixes = self.model_suffixes()
        return {
            (vertex + suffix, pixel)
            for vertex, pixel in pairs
            for suffix in (suffixes if vertex in MODEL_VS else {""})
        }

    def assert_cpp_coverage(self, census):
        source = active_cpp((ROOT / "tests/test_level_shadow_pairs.cpp").read_text(encoding="utf-8-sig"))
        table = re.search(r"\bExpected\s+pairs\[\]\s*=\s*\{(.*?)\};", source, re.S)
        self.assertIsNotNone(table, "Review the layout of the C++ positive pair table")
        supported = set(re.findall(r'\{\s*"([^"]+)"\s*,\s*"([^"]+)"\s*,\s*Kind::', table[1]))
        self.assertEqual(census - KNOWN_REJECTED, supported, "Shadow producer and C++ pair census differ")
        self.assertEqual(census & KNOWN_REJECTED, KNOWN_REJECTED)
        negative = source.split("TEST(LevelShadowPairs, RejectsUnsupportedAndMalformedNames)", 1)
        self.assertEqual(len(negative), 2)
        for index, name in enumerate(("vertices", "pixels")):
            array = re.search(rf'\b{name}\[\]\s*=\s*\{{(.*?)\}};', negative[1], re.S)
            self.assertIsNotNone(array)
            required = {pair[index] for pair in KNOWN_REJECTED}
            actual = {value[1:-1] for value in re.findall(STRING, array[1])}
            self.assertEqual(required - actual, set(), f"Missing C++ rejection {name}")

    def test_source_census_matches_cpp_cases(self):
        # A new producer in another translation unit must also be inventoried.
        covered = set(BLENDERS) | {"xrRender/uber_deffer.cpp"}
        for path in LAYERS.rglob("*.cpp"):
            relative = path.relative_to(LAYERS).as_posix()
            source = path.read_bytes()
            if b'"shadow_direct_' in source:
                self.assertIn(relative, covered, "Review new shadow shader declarations")
            if "blender" in path.stem.lower() and b"SE_R2_SHADOW" in source:
                self.assertIn(relative, set(BLENDERS) | {"xrRender/Blender_Particle.cpp"})
        self.assert_cpp_coverage(self.census({path: self.source(path) for path in BLENDERS}))

    def test_added_pair_fails_coverage(self):
        sources = {path: self.source(path) for path in BLENDERS}
        path = BLENDERS[0]
        anchor = 'C.r_Pass("shadow_direct_terrain", "shadow_direct_base",'
        self.assertIn(anchor, sources[path])
        sources[path] = sources[path].replace(
            anchor, 'C.r_Pass("shadow_direct_added", "dumb", FALSE);\n        ' + anchor, 1
        )
        with self.assertRaisesRegex(AssertionError, "shadow_direct_added"):
            self.assert_cpp_coverage(self.census(sources))


if __name__ == "__main__":
    unittest.main()
