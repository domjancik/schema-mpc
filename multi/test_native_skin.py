import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from stack_skin import COMPACT, StackSkin


class NativeSkinTest(unittest.TestCase):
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
