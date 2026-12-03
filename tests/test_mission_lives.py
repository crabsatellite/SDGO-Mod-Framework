import unittest

from manager.mission_lives import mission_title, rule_text


class MissionLivesRules(unittest.TestCase):
    def test_unreadable_title_keeps_its_available_native_label(self):
        self.assertEqual(mission_title("??? ?? H(OGM8)\x00"), "OGM8")
        self.assertEqual(mission_title("燃烧的新都市\x00"), "燃烧的新都市")

    def test_distinct_difficulty_ids_survive_configuration(self):
        first = [88017, 88006, 88010, 88012, 88018]
        second = [88019, 88009, 88011, 88013, 88020]
        original_story = [3226022, 3226023, 3226024, 3226025]
        ids = first + second + original_story
        values = [{"mode_id": id, "lives": index + 1} for index, id in enumerate(ids)]
        parsed = dict(pair.split(":") for pair in rule_text(values, set(ids)).split(","))
        self.assertEqual(parsed, {str(id): str(index + 1) for index, id in enumerate(ids)})
        self.assertEqual(rule_text([], set(ids)), "")

    def test_rejects_invalid_counts_and_unowned_difficulty_ids(self):
        id = 88012
        catalog = {id}
        for lives in (0, -1, 100, True, 2.0, None):
            with self.subTest(lives=lives), self.assertRaises(ValueError):
                rule_text([{"mode_id": id, "lives": lives}], catalog)
        with self.assertRaises(ValueError):
            rule_text([{"mode_id": 88013, "lives": 10}], catalog)
        with self.assertRaises(ValueError):
            rule_text([{"mode_id": id, "lives": 10}] * 2, catalog)

    def test_configuration_is_bounded_for_native_reader(self):
        ids = range(3226022, 3226222)
        with self.assertRaises(ValueError):
            rule_text([{"mode_id": id, "lives": 10} for id in ids], set(ids))
