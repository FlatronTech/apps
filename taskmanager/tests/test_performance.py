"""The Performance page updates its tiles and figures in place.

A Repeater given a list that is built again each second throws its
delegates away and makes them again. A new graph has nothing to show until
its first paint, one frame later, so the disk, network and GPU tiles went
blank for a frame at every reading.
"""
import re
import unittest
from pathlib import Path

SRC = Path(__file__).resolve().parent.parent / "src"


class Performance(unittest.TestCase):
    def setUp(self):
        self.page = (SRC / "PerformancePage.qml").read_text()
        self.models = re.findall(r"^\s*model:\s*(.+?)\s*$", self.page, re.M)

    def test_repeaters_take_a_model_or_a_count(self):
        self.assertTrue(self.models)
        for model in self.models:
            ok = re.fullmatch(r"page\.performance\.\w+List", model) or re.search(r"\.length(\s*\*\s*\d+)?$", model)
            self.assertTrue(ok, f"a Repeater rebuilt every reading: model: {model}")

    def test_device_tiles_use_the_list_models(self):
        for name in ("diskList", "adapterList", "gpuList"):
            self.assertIn(f"model: page.performance.{name}", self.page)
        header = (SRC / "performancemodel.h").read_text()
        for name in ("diskList", "adapterList", "gpuList"):
            self.assertRegex(header, rf"Q_PROPERTY\(QAbstractItemModel \*{name} READ \w+ CONSTANT\)")

    def test_one_graph_per_logical_processor_is_an_option_kept_between_runs(self):
        main = (SRC / "Main.qml").read_text()
        self.assertRegex(main, r"property bool perCore:\s*false")
        self.assertIn("perCore: prefs.perCore", main)
        self.assertIn("onPerCoreToggled: (on) => prefs.perCore = on", main)
        # the processors' histories are only kept while the grid shows
        self.assertRegex(self.page, r"property:\s*\"trackCores\"")
        self.assertIn("model: page.performance.coreHistories.length", self.page)
        header = (SRC / "performancemodel.h").read_text()
        self.assertIn("Q_PROPERTY(QVariantList coreHistories", header)
        self.assertIn("Q_PROPERTY(bool trackCores", header)

    def test_the_single_graph_stays_when_the_option_is_off(self):
        self.assertRegex(self.page, r"id: bigGraph[\s\S]*?visible: !page\.coresShown")

    def test_a_card_with_no_reading_shows_no_scale_and_no_empty_graph(self):
        # a "100%" with no graph under it reads as a card that is fully busy
        self.assertRegex(self.page, r"readonly property bool measured: !gpu \|\| gpu\.busy >= 0")
        scale = self.page.index('"@label the top of a graph"')
        row = self.page.rindex("RowLayout {", 0, scale)
        self.assertIn("visible: page.measured", self.page[row:scale])
        self.assertRegex(self.page, r"id: bigGraph[\s\S]*?visible: !page\.coresShown && page\.measured")
        self.assertIn("measured: device.busy >= 0", self.page)
        tile = self.page[self.page.index("component Tile:"):]
        self.assertRegex(tile, r"Graph \{[^}]*visible: tile\.measured")

    def test_a_long_card_name_is_shortened_on_its_own_line(self):
        # Qt does not shorten a text that has a line break in it
        self.assertNotRegex(self.page, r"detail: device\.busy[^\n]*\\n")
        self.assertIn('reading: device.busy >= 0 ? Fmt.percent(device.busy) : ""', self.page)

    def test_memory_the_driver_does_not_give_is_left_out(self):
        facts = self.page[self.page.index("readonly property var facts:"):]
        gpu = facts[facts.index("if (gpu)"):facts.index("return []")]
        self.assertIn("gpu.vramTotal > 0", gpu)
        self.assertNotIn("—", gpu)


if __name__ == "__main__":
    unittest.main()
