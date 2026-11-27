import sys
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from lighting.scene_skin import fixture_pages
from stack_skin import COMPACT, StackSkin, stack_qlinks


class Handles(dict):
    def __missing__(self, key):
        self[key] = len(self)
        return self[key]


class NativeSkinTest(unittest.TestCase):
    def test_session_stack_assigns_only_the_first_qlink_page(self):
        bank = (174, 134, 82, 176)
        mapping = stack_qlinks(bank)
        self.assertEqual(list(mapping), [f"Q-Link {index}" for index in range(1, 17)])
        columns = [[mapping[f"Q-Link {idx}"] for idx in (13+col, 9+col, 5+col, 1+col)]
                   for col in range(4)]
        self.assertEqual(columns, [list(bank)] + [[-1] * 4] * 3)

    def test_grouped_ruler_has_one_visibility_gate_per_count_and_keeps_each_label(self):
        controls, definitions = [], []
        skin = StackSkin(controls, definitions, {"version": 2})
        skin.timeline("Property", 181, 1, 10, 2, 3, ((4, 1, 2),), group_labels=True)
        layouts = [control for control in controls
                   if control["componentData"]["name"].startswith("Property labels ")]
        self.assertEqual(len(layouts), 32)
        styles = {item["key"]: item["value"] for item in definitions}
        for count, layout in enumerate(layouts, 1):
            with self.subTest(count=count):
                self.assertIn(f"IndexedEnabling/{count}/33/Parameter 1",
                              layout["bounds"]["additionalInvalidatingHandles"])
                children = styles[layout["componentData"]["type"]]["componentsData"]
                self.assertEqual(len(children), count)
                for index, child in enumerate(children):
                    self.assertNotIn("additionalInvalidatingHandles", child["bounds"])
                    self.assertEqual(child["handle remapping"]["map"][0]["value"], f"Parameter {10+index}")

    def test_numeric_tracks_fit_every_field_and_keep_the_value(self):
        for width, height in ((105, 34), (202, 45), (260, 47), (418, 45)):
            with self.subTest(width=width, height=height):
                definitions = []
                skin = StackSkin([], definitions, {"version": 2})
                skin.numeric("Numeric", (0, 0, width, height), 1)
                children = definitions[-1]["value"]["componentsData"]
                label, track = children
                lx, ly, lw, lh = map(int, label["bounds"]["bounds"].split())
                x, y, w, h = map(int, track["bounds"]["bounds"].split())
                self.assertGreaterEqual(x, lx + lw)
                self.assertGreaterEqual(h, 24)
                self.assertLessEqual(x + w, width)
                self.assertLessEqual(y + h, height)
                self.assertLessEqual(ly + lh, height)

    def test_selected_fixture_highlights_the_entire_row(self):
        handles = Handles()
        definitions = []
        scene, patch = ({"componentDefinition": {"componentsData": []}} for _ in range(2))
        with TemporaryDirectory() as folder:
            fixture_pages(scene, patch, Path(folder), definitions, handles)

        styles = {entry["key"]: entry["value"] for entry in definitions}
        for name, tab in (("Scene", scene), ("Patch", patch)):
            rows = {component["componentData"]["name"]: component
                    for component in tab["componentDefinition"]["componentsData"]}
            for index in range(8):
                with self.subTest(tab=name, fixture=index):
                    ordinary = rows[f"{name} choose fixture {index}"]
                    selected = rows[f"{name} selected fixture {index}"]
                    self.assertEqual(ordinary["bounds"]["bounds"], selected["bounds"]["bounds"])
                    self.assertIn(f"IndexedEnabling/{index}/8/Parameter {handles['Fixture']}",
                                  selected["bounds"]["additionalInvalidatingHandles"])
                    style = styles[selected["componentData"]["type"]]
                    self.assertEqual(style["backgroundData"]["unfocussed"]["colour"], "ff23463a")
                    self.assertTrue(style["ignoreMousePresses"])
                    self.assertEqual(ordinary["handle remapping"], selected["handle remapping"])

    def test_compact_card_reserves_a_title_band_above_feedback(self):
        definitions = []
        skin = StackSkin([], definitions, {"version": 2})
        skin.card(COMPACT, 0, 1, 1, (2, 3, 4), (), activity=5, export_badge=6)
        children = definitions[-1]["value"]["componentsData"]
        title = next(child for child in children if child["componentData"]["type"] == "Label")
        x, y, w, h = map(int, title["bounds"]["bounds"].split())
        self.assertGreaterEqual(w, 90)
        self.assertGreaterEqual(y, COMPACT.top_height)
        self.assertLessEqual(y + h, 41)


if __name__ == "__main__":
    unittest.main()
