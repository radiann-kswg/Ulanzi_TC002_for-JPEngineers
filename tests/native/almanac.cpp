#include "../../firmware/screen.h"
#include <cassert>
using namespace tc;

void weatherScroll(time_t utc) {
    Clock clock;
    clock.clockScroll=true;
    clock.clockScrollTargets=allClockScrollTargets;
    clock.nav.page[3]=2;
    clock.feed.generated=utc;
    const auto& rows=clock.feed.pages[3][3];
    for (int n=0;n<8;++n) clock.feed.pages[3][3].push_back({utc,std::to_string(n),false});
    clock.feed.weatherKinds={"place","","temp","humidity","pressure","high","low","air"};
    assert(!clock.rotateClockPage(0));
    assert(clock.rotateClockPage(15000,true) && clock.nav.page[3]==3);
    Glyph fallback{'?',8,7,{127},0};
    Font font{&fallback,1};
    Millis now=15000;
    for (size_t n=0;n<rows.size();++n) {
        auto view=screen(clock,now,utc);
        assert(view.main==rows[n].text && view.servicePage==-1 && !view.weatherKind.empty());
        if (n==1) assert(view.weatherKind=="cloud");
        auto dwell=paint(view,font,font,font,0).advanceAfter;
        assert(dwell>=3600);
        now+=dwell;
        assert(!clock.rotateClockPage(now));
        if (n+1<rows.size()) {
            assert(!clock.rotateClockPage(now,true));
            assert(clock.autoBrowse(now));
        }
    }
    assert(clock.rotateClockPage(now,true) && clock.nav.page[3]==0 && clock.selection==0);

    clock.nav.page[3]=3;
    clock.clockScrollTargets=1u<<3;
    assert(!clock.rotateClockPage(now+15000,true) && clock.autoBrowse(now+15000));
    clock.clockScrollTargets=(1u<<3)|1u;
    assert(!clock.rotateClockPage(now+15100));
    clock.command(Action::Minus,now+15200);
    clock.command(Action::Minus,now+15300);
    assert(clock.selection==rows.size()-1);
    assert(!clock.rotateClockPage(now+15300));
    assert(!clock.rotateClockPage(now+30100,true));
    assert(clock.rotateClockPage(now+30300,true));

    Clock missing;
    missing.clockScroll=true;
    missing.clockScrollTargets=(1u<<3)|1u;
    missing.nav.page[3]=3;
    assert(screen(missing,0,0).main=="未取得");
    assert(!missing.rotateClockPage(0) && !missing.rotateClockPage(14999));
    assert(missing.rotateClockPage(15000) && missing.nav.page[3]==0);
}

int main() {
    const time_t utc=1704034800;
    weatherScroll(utc);
    Clock clock;
    clock.nav.page[3]=2;
    clock.feed.hasLocation=true;
    clock.feed.latitude=34.754974; clock.feed.longitude=134.390354;
    auto date=screen(clock,0,utc);
    assert(date.calendarPanel==0 && date.main=="1/1");
    assert(clock.autoBrowse(4500));
    auto sunrise=screen(clock,4500,utc);
    assert(sunrise.calendarPanel==1 && sunrise.main!="--:--" && sunrise.sub==date.sub);
    assert(clock.autoBrowse(9000));
    auto sunset=screen(clock,9000,utc);
    assert(sunset.calendarPanel==2 && sunset.main>sunrise.main);
    assert(clock.autoBrowse(13500) && clock.selection==0);
    clock.feed.holidays={{20240101,540,"日本","元日"},{20231231,-300,"US","New Year's Eve"}};
    clock.checkedAt=utc;
    assert(clock.itemCount()==4);
    clock.selection=3;
    auto holiday=screen(clock,13500,utc);
    assert(holiday.calendarHoliday && holiday.main=="日本 元日");
    Glyph holidayGlyph{'?',8,7,{127},0};
    Font holidayFont{&holidayGlyph,1};
    assert(paint(holiday,holidayFont,holidayFont,holidayFont,0).advanceAfter>=4500);
    clock.world.base=-300;
    assert(clock.itemCount()==5);
    clock.selection=4;
    assert(screen(clock,13500,utc).main=="US New Year's Eve");
    clock.world.base=540;
    clock.feed.holidays.clear();
    clock.selection=0;
    Frame waxing,waning;
    moonDisk(waxing,7.38); moonDisk(waning,22.15);
    assert(waxing.pixels[(3*52+44)*3]>waxing.pixels[(3*52+40)*3]);
    assert(waning.pixels[(3*52+44)*3]<waning.pixels[(3*52+40)*3]);

    clock.feed.generated=utc;
    clock.nav.page[3]=3;
    clock.feed.pages[3][3]={{utc,"長い地名をゆっくり表示",false},{utc,"晴れ",false}};
    clock.feed.weatherKinds={"place","sun"};
    auto first=screen(clock,14000,utc);
    assert(first.weatherKind=="place");
    Glyph fallback{'?',8,7,{127},0};
    Font font{&fallback,1};
    assert(paint(first,font,font,font,0).advanceAfter>3600);
    assert(clock.autoBrowse(20000) && screen(clock,20000,utc).weatherKind=="sun");
    clock.command(Action::Minus,20100);
    assert(clock.selection==0 && !screen(clock,20100,utc).automatic && clock.entered==20100);
    clock.command(Action::Busy,20200);
    assert(!clock.autoBrowse(30000) && clock.selection==0);
}
