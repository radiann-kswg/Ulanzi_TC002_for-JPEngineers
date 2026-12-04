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
