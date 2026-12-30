"""Synthetic data only. No hardware access or real task approvals."""
import json
import os
import sys
import threading
import time
import unittest
import urllib.request
from unittest.mock import patch
sys.path.insert(0,os.path.abspath(os.path.join(os.path.dirname(__file__),"..")))
import daemon
from daemon import BridgeCore, to_serial_frame

class Release351(unittest.TestCase):
    def setUp(self):
        self.c=BridgeCore()

    def frame(self):
        return to_serial_frame(self.c.build_frame())

    def test_identified_waits_and_isolated_read_receipts(self):
        h=self.c.hooks
        a=h.upsert_event("first","Codex","A","waiting","first")
        self.assertTrue(self.c.wake.is_set())
        b=h.upsert_event("next","Codex","B","waiting","second")
        self.assertEqual(a["event"],h.upsert_event("first","Codex","A","waiting")["event"])
        self.assertNotEqual(a["event"],b["event"])
        self.c._latest['agent_plan']={"live":True,"burn_event":{"ts":int(time.time()*1000),"amount":5}}
        seen=set()
        for _ in range(2):
            f=self.frame()
            self.assertEqual((f["mood"],f["sound"]),("waiting","attention"))
            seen.add(f["alert"]["event"])
            self.c._on_device_event({"evt":"ack","id":f["alert"]["event"]})
        self.assertEqual(seen,{a["event"],b["event"]})
        self.assertEqual(2,self.frame()["agents"]["waiting"])
        self.assertFalse(self.frame()["alert"])
        h.upsert_event("first","Codex","A","running")
        new=h.upsert_event("first","Codex","A","waiting")
        self.c._on_device_event({"evt":"ack","id":a["event"]})
        self.assertEqual(self.frame()["alert"]["event"],new["event"])

    def test_wait_age_and_priority(self):
        h=self.c.hooks
        h.upsert_event("long","Codex","agent","waiting")
        h.tasks["long"]["updated_at"]-=1801
        f=self.frame()
        self.assertTrue(f["agents"]["items"][0]["uncertain"])
        self.assertEqual(("none","check"),(f["sound"],f["alert"]["kind"]))
        h.upsert_event("urgent","Codex","b","error")
        self.assertEqual(self.frame()["sound"],"error")
        self.assertEqual(self.frame()["alert"]["tool"],"Codex")

    def test_freshness_is_independent_and_never_replays(self):
        now=int(time.time())
        self.c._latest['weather']={"live":True,"success_ts":now-300,"temp_c":8}
        self.c._latest['agent_plan']={"live":True,"success_ts":now-90,"remaining_amount":123,
                                      "burn_event":{"amount":6,"ts":now*1000}}
        f=self.frame()
        self.assertTrue(f['weather']['live'])
        a=f['agent_plan']
        self.assertTrue(a['stale'] and not a['live'] and a['remaining_amount']==123)
        self.assertFalse(a['burn_event']['ts'])
        self.c._latest['weather'].update(live=False)
        self.assertTrue(self.frame()['weather']['stale'])
        self.c._latest['weather'].update(live=True,success_ts=now-961)
        self.assertTrue(self.frame()['weather']['stale'])
        self.c._latest['weather'].update(success_ts=now)
        self.assertFalse(self.frame()['weather']['stale'])

    def test_event_wakes_before_heartbeat(self):
        c=self.c
        start=threading.Event()
        arrived=threading.Event()
        stop=threading.Event()
        def push(f):
            start.set()
            if f.get("alert"):arrived.set()
        c.serial.send_frame=push
        c.serial.poll_incoming=lambda:None
        t=threading.Thread(target=c._serial_loop,args=(stop,),daemon=True)
        t.start()
        try:
            self.assertTrue(start.wait(1))
            c.hooks.upsert_event("unit","Codex","tests","waiting")
            self.assertTrue(arrived.wait(.4))
        finally:
            stop.set();c.wake.set();t.join(timeout=1)

    def test_printer_reason_fields_and_transition(self):
        p=self.c.printer
        def post(value,**kw):
            self.c._latest['printer']=p.ingest(dict(connected=True,state=value,**kw))
            return self.frame()
        self.assertFalse(post("FINISH")["alert"])
        self.assertFalse(post("PAUSE",stg_cur=16)["alert"])
        for stage,reason in [(5,'gcode'),(6,'runout'),(17,'fault'),(-1,'check')]:
            f=post("PAUSED",stg_cur=stage)
            self.assertEqual(reason,f["printer"]["reason"])
            self.assertEqual(bool(f["alert"]),reason!="gcode")
        f=post("RUNNING",total_layers=200,layer_num=18,temperatures={"nozzle":201.7})
        self.assertEqual((f['printer']['total_layers'],f['printer']['nozzle_c']),(200,202))
        e=post("FINISH")["alert"]
        self.assertEqual((e["page"],e["kind"]),(4,"done"))
        self.assertEqual(post("FINISH")["alert"]["event"],e["event"])
        self.c._on_device_event({"evt":"ack","id":e["event"]})
        self.assertFalse(post("FINISH")["alert"])
        self.assertFalse(p.ingest({"connected":False})["online"])
        self.assertFalse(post("FINISH")["alert"])

    def test_simulator_separation(self):
        c=self.c
        with patch.object(daemon,'core',c),daemon.ThreadingHTTPServer(("127.0.0.1",0),daemon.BridgeHandler) as server:
            w=threading.Thread(target=server.serve_forever,daemon=True)
            w.start()
            try:
                c.hooks.upsert_event("real","Codex","A","waiting")
                for op in ("ack","burn","printer"):
                    req=urllib.request.Request("http://127.0.0.1:%d/api/sim/%s"%(server.server_port,op),b"{}")
                    with urllib.request.urlopen(req,timeout=2) as res:
                        self.assertTrue(json.load(res)['ok'])
                self.assertTrue(self.frame()["alert"])
                self.assertFalse(c.printer.state["online"])
                self.assertFalse(c.agent_plan.last_burn_event)
            finally:server.shutdown();w.join(timeout=2)

if __name__=="__main__":unittest.main()
