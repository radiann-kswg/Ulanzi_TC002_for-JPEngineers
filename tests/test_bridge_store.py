import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
from bridge import manual, store, weather
from bridge.__main__ import push_snapshot

class StoreTest(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.db=store.open_db(Path(self.temp.name)/"test.db")
        self.addCleanup(self.db.close)

    def test_last_good_and_unknown(self):
        store.save(self.db,"x",{"rows":[[0,1,"0 件\nEND"]]},1000,90)
        store.failed(self.db,"x")
        data=store.snapshot(self.db,weather.AKO,1010).decode()
        self.assertIn("old\t0\t1\t1000\t0 件 END\n",data)
        self.assertIn("追加 取得不可",data)

    def test_weekday_setting_and_holidays_reach_device(self):
        store.save(self.db,"holidays",{"holidays":[
            {"date":"2026-11-23","offset":540,"region":"日本","name":"勤労感謝の日"},
            {"date":"2026-11-26","offset":-300,"region":"US","name":"Thanksgiving Day"},
        ]},1000,86400)
        data=store.snapshot(self.db,weather.AKO,1000,"weekend_holiday").decode()
        self.assertIn("weekday\tweekend_holiday\n",data)
        self.assertIn("holiday\t2026-11-23\t540\t日本\t勤労感謝の日\n",data)
        self.assertIn("holiday\t2026-11-26\t-300\tUS\tThanksgiving Day\n",data)
        with self.assertRaisesRegex(ValueError,"weekday"):
            store.snapshot(self.db,weather.AKO,1000,"unknown")

    def test_new_year_holiday_data_is_not_truncated_at_512_rows(self):
        holidays=[{"date":"2027-01-01","offset":offset,"region":"ZZ","name":f"Holiday {n}-{m}"}
                  for n,offset in enumerate(range(-720,841,15)) for m in range(6)]
        store.save(self.db,"holidays",{"holidays":holidays},1000,86400)
        lines=[line for line in store.snapshot(self.db,weather.AKO,1000).decode().splitlines()
               if line.startswith("holiday\t")]
        self.assertGreater(len(lines),512)

    def test_full_multibyte_snapshot_fits_the_receiver(self):
        rows=[[c,p,"島⚓🚢"*25] for c in range(4) for p in range(8) for _ in range(105)]
        store.save(self.db,"large",{"rows":rows},1000,90)
        wire=store.snapshot(self.db,weather.AKO,1000)
        self.assertLessEqual(len(wire),262144)
        self.assertEqual(wire.decode().count("row\t"),3200)

    def test_a_long_repository_does_not_hide_the_ticket_title(self):
        label="release-engineering-"*5+"#421 表示幅を確認"
        store.save(self.db,"github.list",{"rows":[[0,0,label],[0,0,"あ"*300]]},1000,90)
        wire=store.snapshot(self.db,weather.AKO,1000).decode()
        self.assertIn(label,wire)
        self.assertIn("あ"*255+"…\n",wire)

    def test_scheduled_due_and_dedup(self):
        data={"schedules":[[2,"id",1050,"確認"]]}
        for name in ("one","two"):
            store.save(self.db,name,data,1000,300)
        wire=store.snapshot(self.db,weather.AKO,1010).decode()
        self.assertEqual(wire.count("event\t"),1)
        self.assertIn("row\t2\t1",wire)
        self.assertIn("row\t2\t0",store.snapshot(self.db,weather.AKO,1060).decode())

    def test_notification_includes_title_after_long_repository(self):
        label="long-repository-"*4+"#21 完了した作業名"
        store.save(self.db,"github.tickets",{"events":[[1000,"pr-close-21",label]]},1000,90)
        store.save(self.db,"github.alerts",{"events":[[1000,"oldid","PR通知 更新"]]},1000,90)
        wire=store.snapshot(self.db,weather.AKO,1000).decode()
        self.assertIn("event\t1000\tpr-close-21\t"+label+"\n",wire)
        self.assertNotIn("oldid",wire)

    def test_input_edges_across_polls_and_hooks(self):
        for c,source,prefix in ((1,"claude.agents","claude-input-"),(2,"codex.sessions","codex-input-")):
            def put(name,at,state):
                store.save(self.db,name,{"sessionScope":c,"sessions":[["id","テスト",state,at]]},at,90)
            hook=f"hook.{c}.id"
            put(source,1000,"waiting")  # Baseline, then a real request after resuming.
            put(source,1001,"working")
            put(hook,1005,"waiting")
            put(source,1004,"working")  # Poll started before the hook arrived.
            put(source,1006,"waiting")
            put(hook,1007,"waiting")
            put(hook,1008,"working")   # A short wait still reaches the next snapshot.
            put(source,1009,"waiting")
            wire=store.snapshot(self.db,weather.AKO,1010).decode()
            self.assertEqual(wire.count(prefix),2)
            self.assertIn("event\t1005\t"+prefix,wire)
            self.assertIn("event\t1009\t"+prefix,wire)

    def test_slow_repository_poll_delivers_once_at_collection_time(self):
        body={"events":[[1000,"pr-open-1","r#1"]]}
        store.save(self.db,"github.tickets",body,1100,180)
        observed=store.previous(self.db,"github.tickets")
        self.assertIn(b"event\t1100\tpr-open-1",store.snapshot(self.db,weather.AKO,1105))
        store.save(self.db,"github.tickets",observed,1150,180)
        self.assertNotIn(b"pr-open-1",store.snapshot(self.db,weather.AKO,1161))

    @patch("bridge.__main__.publish")
    def test_reconnect_groups_late_github_results_and_keeps_live_notices(self,publish):
        conf={"place":weather.AKO,"weekdayColoring":"all_holidays","adb":"adb"}
        def push(at):
            push_snapshot(self.db,conf,"192.0.2.1",None,at)
            return [line for line in publish.call_args.args[-1].decode().splitlines()
                    if line.startswith("event\t")]

        def save(events,ready,through):
            store.save(self.db,"github.tickets",{"through":through,"events":events},ready,360)

        save([],1000,999)
        self.assertEqual(push(1000),[])
        self.assertEqual(push(1100),[])  # First feed after a bridge restart.
        for at in (1115,1130,1145,1160):
            self.assertEqual(push(at),[])
        save([[1170,"issue-open-old","old Issue",1060],[1170,"pr-open-old","old PR",1090],
              [1170,"pr-open-new","new PR",1110],[1170,"issue-open-new","new Issue",1120]],1170,1169)
        events=push(1175)
        self.assertEqual(len(events),3)
        self.assertIn("event\t1170\tpr-open-new\tnew PR",events)
        self.assertIn("event\t1170\tissue-open-new\tnew Issue",events)
        summary=next(line for line in events if line.endswith("\t1件 / PR作成 1件"))
        self.assertTrue(summary.startswith("event\t1170\tissue-open-"))
        self.assertCountEqual(push(1190),events)

    @patch("bridge.__main__.publish")
    def test_failed_delivery_is_retried_as_one_notice_without_counting_a_sent_notice(self,publish):
        conf={"place":weather.AKO,"weekdayColoring":"all_holidays","adb":"adb"}
        def push(at):
            push_snapshot(self.db,conf,"192.0.2.1",None,at)
            return publish.call_args.args[-1].decode()

        sent=[1000,"action-fail-sent","already delivered"]  # An old cache entry has no occurrence time.
        store.save(self.db,"github.actions",{"events":[sent]},1000,90)
        self.assertIn("action-fail-sent",push(1000))
        store.save(self.db,"github.actions",{"events":[sent,[1010,"action-fail-a","A",1005],
                   [1010,"action-fail-b","B",1006]]},1010,90)
        publish.side_effect=OSError("disconnected")
        with self.assertRaises(OSError):
            push(1015)
        publish.side_effect=None
        wire=push(1030)
        self.assertEqual(wire.count("event\t"),2)
        self.assertIn("action-fail-sent\talready delivered",wire)
        self.assertRegex(wire,r"event\t1010\taction-fail-[a-f0-9]{24}\t2件\n")
        self.assertNotIn("action-fail-a\t",wire)
        self.assertNotIn("action-fail-b\t",wire)
        self.assertEqual(push(1045).splitlines()[4:],wire.splitlines()[4:])

    def test_date_and_amount_separate(self):
        store.save(self.db,"manual.cost",{"fields":{"1.extra":"2 USD"}},1000,30)
        store.save(self.db,"claude",{"fields":{"1.left":"0%"}},1030,45)
        wire=store.snapshot(self.db,weather.AKO,1040).decode()
        self.assertIn("old\t1\t6\t1000\t追加 2 USD",wire)
        self.assertIn("row\t1\t6\t1030\t残 0%",wire)

    def test_window_resets_and_budget_expire_independently(self):
        store.save(self.db,"codex.limits",{"fields":{"2.left":"5h 80% / 7d 12%",
                   "2.budget":"1.5 / 10 cr"},"budgetReset":1200,"resets":{"5h":1800}},1000,600)
        for now,credit in ((1100,"1.5 / 10 cr"),(1200,"取得不可")):
            wire=store.snapshot(self.db,weather.AKO,now).decode()
            self.assertIn("残 5h 80% リセット 1970-01-01T00:30:00Z / 7d 12% リセット ?\n",wire)
            self.assertIn(f"\t2\t6\t{1000 if now<1200 else 0}\t追加 {credit}\n",wire)

    def test_imported_amount_and_reset_reach_the_same_page(self):
        stamp,observations=manual.parse({"provider":"github","observedAt":"2026-11-25T08:00:00Z",
            "remainingPercent":70,"resetsAt":"2026-11-25T18:00:00+09:00",
            "extraSpent":{"amount":0,"budget":20,"currency":"USD","period":"2026-11"}},1800000000)
        for name,body in observations:
            store.save(self.db,name,body,stamp,300)
        wire=store.snapshot(self.db,weather.AKO,stamp).decode()
        self.assertIn(f"old\t0\t6\t{stamp}\t残 70% リセット 2026-11-25T09:00:00Z\n",wire)
        self.assertIn(f"old\t0\t6\t{stamp}\t追加 0 / 20 USD\n",wire)

    def test_empty_code_roster_does_not_claim_cowork_is_empty(self):
        store.save(self.db,"claude.agents",{"sessionScope":1,"sessions":[]},1000,90)
        wire=store.snapshot(self.db,weather.AKO,1001).decode()
        self.assertIn("確認分 作業 0 待ち 0",wire)
        self.assertIn("Cowork 未取得",wire)
