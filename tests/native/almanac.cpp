#include "../../firmware/screen.h"
#include <cassert>
using namespace tc;

void selectDisplay(Clock& clock,unsigned flags,Millis now) {
    const auto previous=clock.feed.display;
    assert(clock.feed.display.readFlags(flags));
    clock.displayOptionsChanged(now,previous);
}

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

void weatherVisibility(time_t utc) {
    Clock clock;
    clock.feed.generated=utc;
    clock.feed.pages[3][3]={{utc,"東京",false},{utc,"晴れ",false},{utc,"1015 hPa",false},
                            {utc,"20 C",false},{utc,"3 m/s",false}};
    clock.feed.weatherKinds={"place","sun","pressure","temp","wind"};
    clock.nav.page[3]=3;
    assert(clock.itemCount()==5 && screen(clock,0,utc).weatherKind=="place");
    clock.feed.display.showPressure=false;
    assert(clock.itemCount()==4);
    clock.selection=2;
    assert(screen(clock,10,utc).weatherKind=="temp");
    selectDisplay(clock,0,20);
    assert(clock.itemCount()==2 && screen(clock,20,utc).weatherKind=="sun");
    clock.command(Action::Minus,30);
    assert(screen(clock,30,utc).weatherKind=="temp");
    selectDisplay(clock,8,35);
    assert(screen(clock,35,utc).weatherKind=="temp" && clock.entered==30);
    assert(clock.autoBrowse(4000) && screen(clock,4000,utc).weatherKind=="sun");
    clock.clockScroll=true;
    clock.clockScrollTargets=(1u<<3)|1u;
    assert(!clock.rotateClockPage(4000));
    assert(!clock.rotateClockPage(19000,true));
    assert(clock.autoBrowse(19000) && clock.rotateClockPage(23000,true) && clock.nav.page[3]==0);
}

void japaneseClockViews(time_t utc) {
    Clock clock;
    clock.nav.page[3]=2;
    clock.command(Action::Knob,10);
    clock.command(Action::Next,20);
    assert(screen(clock,20,utc).main=="天気");
    clock.command(Action::Previous,30);
    selectDisplay(clock,15,40);
    clock.command(Action::Next,50);
    auto menu=screen(clock,50,utc);
    assert(menu.main=="和時計" && menu.servicePage==3 && menu.menuCount==9);
    clock.command(Action::Center,51);
    assert(clock.clockScroll && screen(clock,51,utc).main=="自動 ON");
    assert(screen(clock,1251,utc).modeScroll);
    clock.command(Action::Center,1252);
    assert(!clock.clockScroll);
    clock.command(Action::Next,1260);
    assert(screen(clock,1260,utc).main=="天気");
    clock.command(Action::Previous,1270);
    clock.command(Action::HoldKnob,1280);
    auto time=screen(clock,1280,utc);
    assert(time.japaneseClock && time.main=="--:--" && time.sub.empty());
    assert(screen(clock,1280,0).main=="時刻待ち");
    clock.feed.hasLocation=true;
    clock.feed.latitude=35.68;
    clock.feed.longitude=139.76;
    selectDisplay(clock,31,1290);
    auto combined=screen(clock,1290,utc);
    assert(combined.japaneseClock && combined.main!="--:--" && combined.sub=="冬至");
    selectDisplay(clock,23,1300);
    auto term=screen(clock,1300,utc);
    assert(term.japaneseClock && term.main.empty() && term.sub=="冬至");
    selectDisplay(clock,7,1310);
    assert(clock.nav.page[3]==1 && !screen(clock,1310,utc).japaneseClock);
}

int main() {
    const time_t utc=1704034800;
    weatherScroll(utc);
    weatherVisibility(utc);
    japaneseClockViews(utc);
    Clock clock;
    clock.nav.page[3]=2;
    clock.feed.hasLocation=true;
    clock.feed.latitude=34.754974; clock.feed.longitude=134.390354;
    auto date=screen(clock,0,utc);
    assert(date.calendarPanel==0 && date.main=="1/1");
    assert(clock.autoBrowse(4500));
    auto sunrise=screen(clock,4500,utc);
    assert(sunrise.calendarPanel==1 && sunrise.main!="--:--" && sunrise.sub==date.sub && sunrise.calendarDayOffset==0);
    auto nextSunrise=screen(clock,4500,utc+12*3600);
    assert(nextSunrise.calendarDayOffset==1 && nextSunrise.main!="--:--");
    assert(clock.autoBrowse(9000));
    auto sunset=screen(clock,9000,utc);
    assert(sunset.calendarPanel==2 && sunset.main>sunrise.main && sunset.calendarDayOffset==0);
    assert(screen(clock,9000,utc+23*3600).calendarDayOffset==1);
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
    moonDisk(waxing,90); moonDisk(waning,270);
    assert(waxing.pixels[(3*52+44)*3]>waxing.pixels[(3*52+40)*3]);
    assert(waning.pixels[(3*52+44)*3]<waning.pixels[(3*52+40)*3]);
    const auto newMoon=screen(clock,13600,1796777520+6*3600);
    const auto fullMoon=screen(clock,13600,1798075680);
    assert(newMoon.moonPhaseDegrees<5 && std::stod(newMoon.sub)<0.4);
    assert(fullMoon.moonPhaseDegrees>=179 && fullMoon.moonPhaseDegrees<=181);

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
