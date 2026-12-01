"""无需安装或启动 MySQL 的模拟测试：确认先 commit，再由上层决定 ACK。"""
import unittest
from mysql_store import persist

class FakeCursor:
    def __init__(self, connection):
        self.connection=connection
        self.row=None
    def execute(self, query, params):
        if query.startswith('SELECT'):
            self.row=self.connection.records.get(tuple(params))
        elif query.startswith('INSERT'):
            dev, seq, sampled, received, temp, hum=params
            self.connection.records[(dev,seq)]=(temp,hum,sampled)
            self.connection.events.append('insert')
        else: raise AssertionError('unexpected SQL')
    def fetchone(self): return self.row
    def close(self): pass

class FakeConnection:
    def __init__(self):
        self.records={}
        self.events=[]
    def cursor(self): return FakeCursor(self)
    def commit(self): self.events.append('commit')
    def rollback(self): self.events.append('rollback')

class StoreTest(unittest.TestCase):
    def test_first_insert_then_deduplicate(self):
        conn=FakeConnection()
        self.assertTrue(persist(conn,'imx6ull_01',1,24.9,44.6,None))
        self.assertEqual(conn.events,['insert','commit'])
        self.assertFalse(persist(conn,'imx6ull_01',1,24.9,44.6,None))
        self.assertEqual(len(conn.records),1)
        self.assertEqual(conn.events[-1],'commit')
    def test_same_seq_changed_value_rollback(self):
        conn=FakeConnection()
        persist(conn,'imx6ull_01',1,24.9,44.6,None)
        with self.assertRaises(ValueError):
            persist(conn,'imx6ull_01',1,30,44.6,None)
        self.assertEqual(conn.events[-1],'rollback')

if __name__=='__main__': unittest.main()
