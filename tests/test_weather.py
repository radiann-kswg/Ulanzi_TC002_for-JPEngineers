import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
from bridge import config, weather, store

class WeatherTest(unittest.TestCase):
    def test_roles_arrive_on_wire_without_changing_the_display_label(self):
        data={"current":{"weather_code":95,"temperature_2m":21,"relative_humidity_2m":60,
                          "surface_pressure":1008,"wind_speed_10m":3.2},
              "daily":{"temperature_2m_max":[23],"temperature_2m_min":[13]}}
        with patch("bridge.weather.request",return_value=data) as request:
            result=weather.observe(weather.AKO)
        self.assertEqual(request.call_args.args[1]["wind_speed_unit"], "ms")
        self.assertIn("wind_speed_10m", request.call_args.args[1]["current"])
        with tempfile.TemporaryDirectory() as temp:
            db=store.open_db(Path(temp)/"test.db")
            try:
                store.save(db,"weather",result,1000,900)
                wire=store.snapshot(db,weather.AKO,1000).decode()
                self.assertIn("雷雨\tstorm\n",wire)
                self.assertIn("赤穂市\tplace\n",wire)
                self.assertIn("3.2 m/s\twind\n",wire)
                display=config.display_options({"weather":{"showLocation":False,"showWind":False},
                                                "japaneseClock":{"showSolarTerm":True}})
                wire=store.snapshot(db,weather.AKO,1000,display=display).decode()
                self.assertIn("row\t3\t7\t0\tdisplay/1=18\n",wire)
                self.assertIn("place\t34.754974\t134.390354\t赤穂市\n",wire)
            finally: db.close()

    def test_air_quality_can_be_hidden_without_removing_the_cached_observation(self):
        with tempfile.TemporaryDirectory() as temp:
            db = store.open_db(Path(temp) / "test.db")
            try:
                store.save(db, "weather", {"rows": [[3, 3, "晴れ"], [3, 3, "2.1 m/s"]],
                                           "weatherKinds": ["sun", "wind"]}, 1000, 900)
                with patch("bridge.weather.request", return_value={"current": {"us_aqi": 54}}):
                    air = weather.air(weather.AKO)
                store.save(db, "weather.air", air, 1000, 900)

                for stamp in (1001, 1901):
                    display = config.display_options({"weather": {"showAirQuality": False}})
                    hidden = store.snapshot(db, weather.AKO, stamp, display=display).decode()
                    self.assertNotIn("US AQI", hidden)
                    self.assertIn("晴れ\tsun\n", hidden)
                    self.assertIn("2.1 m/s\twind\n", hidden)
                    self.assertIn("row\t3\t7\t0\tdisplay/1=7\n", hidden)
                    display = config.display_options({})
                    visible = store.snapshot(db, weather.AKO, stamp, display=display).decode()
                    self.assertIn("US AQI 54\tair\n", visible)
                self.assertEqual(store.previous(db, "weather.air"), air)
            finally:
                db.close()
