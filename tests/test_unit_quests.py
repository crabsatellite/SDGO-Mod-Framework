import unittest
from owner.units import compiler, indexes, unit_quests


class UnitQuestTests(unittest.TestCase):
    def test_complete_pair_and_global_identity(self):
        row = unit_quests.encode(92001, 20019999, 6, 1120001, "试炼", "完成对局", "结算后领奖")
        record = (51, 92001, row)
        self.assertEqual(indexes.catalog_records(compiler.native_catalog([record]))[92001], (51, row))
        definition = unit_quests.server_definition(row)
        self.assertEqual(definition["MissionID"], 20019999)
        self.assertEqual(definition["NeedCount"], 6)
        self.assertEqual(definition["Reward"], 1120001)
        self.assertEqual(definition["RewardCount"], 1)
        self.assertEqual(definition["Repeat"], 0)
        with self.assertRaises(ValueError):
            compiler.native_catalog([record, record])

    def test_rejects_stale_text_and_unexpected_criteria(self):
        row = unit_quests.encode(92002, 20019999, 6, 1120001, "试炼", "完成对局", "结算后领奖")
        for offset in (4, 5, 6, 112, 119, 144, 146, 151, 155, 1755):
            altered = bytearray(row)
            altered[offset] ^= 1
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                compiler.native_catalog([(51, 92002, bytes(altered))])
        for name in ("", "A"*50, "test"+chr(0)+"name"):
            with self.assertRaises(ValueError):
                unit_quests.encode(92002, 20019999, 6, 1120001, name, "goal", "description")
