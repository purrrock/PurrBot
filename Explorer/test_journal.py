import tempfile
import unittest

from journal import Journal


def box(name, score=0.5):
    return [0, 0, 10, 10, score, 0, name]


class JournalTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        self.j = Journal(self.dir.name)

    def feed(self, place, boxes, n=3):
        return [c for _ in range(n) for c in self.j.add(place, boxes)]

    def test_confirmation(self):
        self.feed("зал", [box("Sock")], 2)
        self.assertEqual(self.j.items, [])
        self.assertEqual(len(self.feed("зал", [box("Sock")], 1)), 1)

    def test_no_duplicates_and_count(self):
        self.feed("зал", [box("Chair"), box("Chair", 0.8)], 6)
        self.assertEqual([(i["count"], i["score"]) for i in self.j.items], [(2, 0.8)])

    def test_places_are_separate(self):
        self.feed("зал", [box("Bed")], 2)
        self.feed("спальня", [box("Bed")], 2)
        self.assertEqual(self.j.items, [])

    def test_doubt_edit_reload(self):
        self.feed("зал", [box("Bear")])
        self.assertTrue(self.j.items[0]["doubt"])
        self.j.edit(1, label="игрушечная мышь")
        again = Journal(self.dir.name)
        self.assertEqual(again.items[0]["label"], "игрушечная мышь")
        self.assertFalse(again.items[0]["doubt"])


if __name__ == "__main__":
    unittest.main()
