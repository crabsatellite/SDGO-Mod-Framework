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
        self.assertEqual(c.calls[0][1], (1100001,1,12,0,1100001,17)*2)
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
