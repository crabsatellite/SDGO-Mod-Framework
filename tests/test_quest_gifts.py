import tempfile
import unittest
from pathlib import Path
from manager import quest_gifts as gifts


class Cursor:
    def __init__(self):
        self.calls = []

    def execute(self, sql, *args):
        self.calls.append((sql,args))
        return self


class TestQuestGifts(unittest.TestCase):
    def test_database_selection_and_template(self):
        with tempfile.TemporaryDirectory() as temp:
            p = Path(temp)/'WorldServer.ini'
            p.write_text('[DB Game]\nDBServerName=localhost\n[DB Member]\nDBServerName=localhost\nDBName=Members')
            self.assertEqual(gifts.member_database(p), 'Members')
            parts = gifts.scripts('Members')
            self.assertEqual(len(parts), 3)
            self.assertIn('[Members].dbo.sp_SendMsgGame', parts[2])
            self.assertIn('EXEC dbo.sp_GiveQuestReward ', parts[2])
            self.assertIn('EXEC dbo.sp_CheckQuestRewardPossible ', parts[1])
            for name in ['Member.Other','Member]','', 'a b']:
                with self.assertRaises(ValueError):
                    gifts.scripts(name)
            p.write_text(p.read_text().replace('localhost','different',1))
            with self.assertRaises(ValueError):
                gifts.member_database(p)

    def test_no_browser_authored_recipient_or_amount(self):
        c = Cursor()
        rows = [dict(id=17, category=1100001, amount=1, count=12, repeat=0, supported=True)]
        gifts.configure_route(c,rows,dict(quest=17,enabled=True))
        self.assertEqual(c.calls[0][1], (1100001,1,12,0,gifts.DISPLAY_TAG + 1100001,17)*2)
        for body in [dict(quest=True,enabled=True),dict(quest=17,enabled=1),
                     dict(quest=17,enabled=True,product=0),dict(quest=19,enabled=True)]:
            with self.assertRaises(ValueError):
                gifts.configure_route(c,rows,body)
        rows[0]['supported']=False
        with self.assertRaises(ValueError):
            gifts.configure_route(c,rows,dict(quest=17,enabled=True))
        gifts.configure_route(c,rows,dict(quest=17,enabled=False))
        self.assertEqual(c.calls[-1][1], (17,))
        self.assertNotIn('Receipt', c.calls[-1][0])
        self.assertNotIn('UserGiftBox', c.calls[-1][0])

    def test_register_only_new_paired_rows(self):
        from owner.units import unit_quests
        definition = unit_quests.server_definition(unit_quests.encode(
            92003, 20019999, 2, 1120002, "试验任务", "完成两场", "领取机体"))
        paired = {92003: dict(definition=definition, unit=12002, title="试验机", goal="完成两场",
                              description="领取机体")}

        class NativeCursor(Cursor):
            def __init__(self, existing=None, ready=True, history=False):
                super().__init__()
                self.replies = iter([existing, (int(ready),), (int(history),)])

            def fetchone(self):
                return next(self.replies)

        for ready, history in [(False, False), (True, True), (True, False)]:
            cursor = NativeCursor(ready=ready, history=history)
            rows = []
            gifts._pair_status(cursor, rows, paired)
            if ready and not history:
                self.assertEqual(rows[0]["pair"], "missing")
                gifts.register_quest(cursor, rows, paired, 92003)
                self.assertIn("INSERT dbo.tbl_QuestInfo", cursor.calls[-1][0])
                self.assertEqual(cursor.calls[-1][1], tuple(definition.values()))
            else:
                self.assertEqual(rows[0]["pair"], "conflict")
                with self.assertRaises(ValueError):
                    gifts.register_quest(cursor, rows, paired, 92003)
        for amount in (1, 2):
            existing = dict(definition, RewardCount=amount)
            rows = [dict(id=92003, supported=True)]
            cursor = NativeCursor(tuple(existing.values()))
            gifts._pair_status(cursor, rows, paired)
            self.assertEqual(rows[0]['pair'], "matched" if amount == 1 else "conflict")
            self.assertEqual(rows[0]['supported'], amount == 1)
            with self.assertRaises(ValueError):
                gifts.register_quest(cursor, rows, paired, 92003)
            self.assertFalse(any("INSERT" in sql for sql, _ in cursor.calls))

    def test_catalog_cross_references_and_overlap(self):
        import struct
        from owner.units import compiler, unit_quests
        unit = bytearray(4976)
        item = bytearray(614)
        struct.pack_into("<I", unit, 0, 12003)
        compiler.wchar(unit, 5, 50, "测试用机体")
        struct.pack_into("<I", item, 0, 1120003)
        struct.pack_into("<I", item, 105, 12003)
        quest = unit_quests.encode(92004, 20019999, 3, 1120003, "试炼", "完成三场", "领取机体")
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp) / "sdgo/mods/unit_catalog"
            (folder / "presets").mkdir(parents=True)
            primary = folder / "catalog.bin"
            presets = folder / "presets/catalog.bin"
            primary.write_bytes(compiler.native_catalog([(51, 92004, quest)]))
            with self.assertRaises(ValueError):
                gifts.paired_quests(temp)
            presets.write_bytes(compiler.native_catalog([(2, 12003, bytes(unit)), (34, 1120003, bytes(item))]))
            self.assertEqual(gifts.paired_quests(temp)[92004]["title"], "测试用机体")
            presets.write_bytes(primary.read_bytes())
            with self.assertRaises(ValueError):
                gifts.paired_quests(temp)
