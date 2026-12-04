#include "../../firmware/feed.h"
#include <cassert>
#include <sstream>
int main() {
    tc::Feed f;
    std::istringstream ok("TC002/1\nat\t123\nplace\t35\t139\t東京\nweekday\tweekend_holiday\n"
                          "holiday\t2026-11-23\t540\t日本\t勤労感謝の日\n"
                          "row\t2\t1\t0\t未取得\nevent\t125\tid\t予定\nEND\n");
    assert(tc::readFeed(ok,f) && f.events.size()==1 && f.pages[2][1][0].stamp==0);
    assert(f.weekday==tc::WeekdayColoring::WeekendHoliday && f.holidays.size()==1);
    assert(f.holidays[0].date==20261123 && f.holidays[0].offset==540);
    assert(f.display.flags()==7);
    for (auto text : {"row\t0\t8\t1\tbad","place\tnan\t99\ta","row\t-1\t0\t1\tbad",
                      "weekday\tunknown","holiday\t2026-13-40\t900\tJP\tbad","END\nextra",
                      "row\t3\t7\t0\tdisplay/1=32","row\t3\t7\t0\tdisplay/1=bad"}) {
        std::istringstream bad(std::string("TC002/1\nat\t400\n")+text+"\nEND\n");
        assert(!tc::readFeed(bad,f) && f.generated==123);
    }
    std::istringstream options("TC002/1\nat\t130\nrow\t3\t7\t0\tdisplay/1=26\nEND\n");
    assert(tc::readFeed(options,f) && f.display.flags()==26 && f.pages[3][7].empty());
    assert(!f.display.showLocation && f.display.showPressure && !f.display.showWind &&
           f.display.showSolarClock && f.display.showSolarTerm);
    std::istringstream partial("TC002/1\nat\t150\nEND\n");
    assert(tc::readFeed(partial,f) && f.place=="東京" && f.latitude==35 && f.display.flags()==26);
}
