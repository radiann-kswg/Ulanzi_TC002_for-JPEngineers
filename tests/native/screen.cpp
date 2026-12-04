#include "../../firmware/screen.h"
#include <cassert>
using namespace tc;
static uint32_t rgb(const Frame& frame,int x,int y) {
    const auto* pixel=&frame.pixels[(y*52+x)*3];
    return (uint32_t(pixel[0])<<16) | (uint32_t(pixel[1])<<8) | pixel[2];
}
static void checkListWrap(time_t utc) {
    Clock clock;
    clock.nav.category=0;
    clock.modeScroll=true;
    clock.feed.generated=utc;
    clock.feed.pages[0][0]={{utc,"repo#1 first",false},{utc,"repo#2 middle",false},{utc,"repo#3 last",false}};
    Millis now=0;
    for (Action next:{Action::Next,Action::Plus,Action::Center}) {
        clock.command(Action::Previous,++now);
        assert(screen(clock,now,utc).main=="repo#3 last");
        clock.command(next,++now);
        assert(screen(clock,now,utc).main=="repo#1 first");
    }
    clock.command(Action::Minus,++now);
    assert(screen(clock,now,utc).main=="repo#3 last");
}
static void checkModeScroll(const Font& font,time_t utc) {
    for (int service=0;service<3;++service) {
        Clock clock;
        clock.nav.category=service;
        clock.nav.page[service]=5;
        clock.feed.generated=utc;
        clock.feed.pages[service][6]={{utc,"残 82%",false},{utc,"追加 2 USD",false}};
        assert(!clock.autoBrowse(0));
        clock.command(Action::Knob,50);
        clock.command(Action::Center,100);
        assert(clock.modeScroll && screen(clock,100,utc).main=="自動 ON");
        assert(!clock.autoBrowse(1400));
        assert(rgb(paint(screen(clock,1400,utc),font,font,font,0),11,13)==green);
        clock.command(Action::HoldKnob,1500);
        assert(screen(clock,1500,utc).modeScroll);
        assert(clock.autoBrowse(16500));
        auto quota=screen(clock,16500,utc);
        assert(quota.servicePage==6 && quota.main=="残 82%");
        assert(paint(quota,font,font,font,0).advanceAfter==3600);
        clock.command(Action::Center,16600);
        assert(clock.modeScroll && screen(clock,16600,utc).main=="追加 2 USD");
        clock.alarmActive=true;
        assert(!screen(clock,16950,utc).modeScroll && !clock.autoBrowse(16950));
        clock.alarmActive=false;
        clock.popupActive=true;
        assert(!screen(clock,17000,utc).modeScroll && !clock.autoBrowse(17000));
        clock.command(Action::Busy,17100);
        assert(!clock.autoBrowse(17100));
        clock.command(Action::Busy,17200);
        assert(clock.autoBrowse(32200) && clock.nav.category==service && clock.nav.page[service]==0 && clock.selection==0);

        clock.battery=82;
        clock.ip="192.0.2.10";
        clock.command(Action::Knob,32300);
        clock.command(Action::Previous,32400);
        assert(screen(clock,32400,utc).main=="電池・IP");
        clock.command(Action::HoldKnob,32500);
        assert(screen(clock,32500,utc).main=="82%");
        clock.command(Action::Next,32600);
        assert(screen(clock,32600,utc).main=="192.0.2.10");
        assert(clock.autoBrowse(47600) && clock.nav.category==service && clock.nav.page[service]==0 && clock.selection==0);
        clock.command(Action::Knob,47650);
        clock.command(Action::Center,47700);
        assert(!clock.modeScroll && screen(clock,47700,utc).main=="自動 OFF");
        assert(rgb(paint(screen(clock,48900,utc),font,font,font,0),11,13)==0);
    }

    Clock longSchedule;
    longSchedule.modeScroll=true;
    longSchedule.nav.category=1;
    longSchedule.feed.generated=utc;
    std::string title(120,'X');
    longSchedule.feed.pages[1][0]={{utc,"01/01 12:00 "+title,true}};
    auto schedule=screen(longSchedule,0,utc);
    const int read=TextRun(title,font,font).readTime(developerWidth);
    assert(read>modeScrollInterval);
    assert(paint(schedule,font,font,font,0).advanceAfter==2400+read+3000);
}

static void checkModeScrollAcrossShortcut(time_t utc) {
    Clock clock;
    clock.nav.enabledModes=0;
    clock.command(Action::Knob,0);
    clock.command(Action::Knob,100);
    assert(clock.nav.level==Level::Category && clock.nav.category==3);
    assert(clock.command(Action::Center,200)==Sound::Button);
    assert(clock.modeScrollAcross && !clock.modeScroll);
    assert(screen(clock,200,utc).main=="横断 ON");
    assert(screen(clock,1400,utc).main=="時計");

    clock.command(Action::HoldCenter,1500);
    assert(clock.modeScrollAcross);
    clock.command(Action::Busy,1600);
    clock.command(Action::Center,1700);
    assert(clock.nav.busy && clock.busy.elapsed.running && clock.modeScrollAcross);
    clock.command(Action::Busy,1800);
    assert(clock.command(Action::Center,1900)==Sound::Button);
    assert(!clock.modeScrollAcross && !clock.modeScroll);
    assert(screen(clock,1900,utc).main=="横断 OFF");

    clock.nav.enabledModes=7;
    clock.command(Action::Next,3200);
    clock.command(Action::Knob,3300);
    clock.command(Action::Center,3400);
    assert(clock.nav.category==0 && clock.nav.level==Level::Menu);
    assert(clock.modeScroll && !clock.modeScrollAcross);
    assert(screen(clock,3400,utc).main=="自動 ON");
}

static void checkModeScrollAcross(time_t utc) {
    Clock clock;
    clock.modeScroll=clock.modeScrollAcross=true;
    clock.nav.category=0;
    clock.nav.page={{6,3,4,1}};
    clock.feed.generated=utc;
    clock.feed.pages[0][6]={{utc,"残 82%",false}};
    assert(screen(clock,0,utc).main=="残 82%");
    assert(clock.autoBrowse(15000) && clock.nav.category==1 && clock.nav.page[1]==0);

    clock.nav.enabledModes=5;
    clock.nav.busy=true;
    clock.alarmActive=true;
    clock.popupActive=true;
    clock.selection=3;
    clock.leaveDisabledMode(31000);
    assert(clock.nav.category==2 && clock.nav.page[2]==0 && clock.selection==0 && clock.entered==31000);
    assert(clock.nav.busy && clock.alarmActive && clock.popupActive && !clock.autoBrowse(46000));
    clock.nav.busy=clock.alarmActive=clock.popupActive=false;

    clock.command(Action::Knob,31010);
    clock.command(Action::Previous,31020);
    clock.command(Action::HoldKnob,31030);
    assert(screen(clock,31030,utc).servicePage==7);
    assert(clock.autoBrowse(46030) && clock.nav.category==0 && clock.nav.page[0]==0);
    clock.nav.page[0]=6;
    assert(clock.autoBrowse(61030) && clock.nav.category==2 && clock.nav.page[2]==0);
    clock.nav.enabledModes=1;
    clock.leaveDisabledMode(62000);
    clock.nav.page[0]=6;
    assert(clock.autoBrowse(77000) && clock.nav.category==0 && clock.nav.page[0]==0);

    clock.nav.enabledModes=0;
    clock.leaveDisabledMode(78000);
    assert(clock.nav.category==3 && clock.nav.page[3]==1);
    assert(!screen(clock,78000,utc).modeScroll && !clock.autoBrowse(93000));
}

static void checkClockScroll(const Font& font,time_t utc) {
    Clock clock;
    assert(!clock.clockScroll && clock.clockScrollTargets==7);
    clock.nav.page[3]=0;
    clock.command(Action::Knob,0);
    clock.command(Action::Center,100);
    assert(clock.clockScroll && !clock.modeScroll && screen(clock,100,utc).main=="自動 ON");
    auto menu=paint(screen(clock,1300,utc),font,font,font,0);
    assert(rgb(menu,8,15)==green);
    clock.command(Action::HoldKnob,1400);
    assert(!clock.rotateClockPage(1400) && !clock.rotateClockPage(16399));
    assert(clock.rotateClockPage(16400) && clock.nav.page[3]==1);
    assert(clock.rotateClockPage(31400) && screen(clock,31400,utc).calendarPanel==0);
    assert(clock.autoBrowse(35900) && screen(clock,35900,utc).calendarPanel==1);
    assert(clock.autoBrowse(40400) && screen(clock,40400,utc).calendarPanel==2);
    assert(!clock.rotateClockPage(44900,true));
    assert(clock.autoBrowse(44900) && screen(clock,44900,utc).calendarPanel==0);
    assert(!clock.rotateClockPage(46400));
    assert(clock.rotateClockPage(49400,true) && clock.nav.page[3]==0);

    clock.clockScrollTargets=1u<<2;
    assert(clock.rotateClockPage(64400) && clock.nav.page[3]==2);
    assert(!clock.rotateClockPage(79400,true));
    assert(clock.autoBrowse(79400) && screen(clock,79400,utc).calendarPanel==1);
    clock.clockScrollTargets=0;
    clock.command(Action::Knob,79500);
    clock.command(Action::Previous,79600);
    clock.command(Action::Previous,79700);
    clock.command(Action::HoldKnob,79800);
    assert(clock.nav.page[3]==0 && !clock.world.summer);
    clock.command(Action::Center,79900);
    assert(clock.world.summer && clock.clockScroll && !clock.rotateClockPage(94900));
}
int main() {
    Clock clock;
    assert(screen(clock,0,600).main=="時刻待ち");
    time_t utc=1704034800;
    assert(screen(clock,0,utc).main=="00:00:00");
    const uint32_t fills[]={0xB296FF,0xFF8506,0x04BBC3,0x06E987,0xEEC804,0x1F8AFF,0xDB1836};
    const uint32_t days[]={U'月',U'火',U'水',U'木',U'金',U'土',U'日'};
    for (int d=0;d<7;++d) {
        auto view=screen(clock,0,utc+d*86400);
        assert(view.weekday==d && view.weekdayStyle==d);
        Glyph chars[]={{'?',4,1,{0},0},{days[d],10,9,{256},0}};
        Font font{chars,2};
        auto f=paint(view,font,font,font,0);
        assert(rgb(f,51,2)==fills[d] && rgb(f,51,1)==0 && rgb(f,50,2)==0);
        for (int n=0;n<7;++n)
            for (int y=14;y<16;++y)
                for (int x=2+7*n;x<8+7*n;++x)
                    assert(rgb(f,x,y)==(n==d?fills[d]:0x333333));
    }
    {
        // In every mode only the original strokes light up, including on a Japanese holiday.
        Glyph ring[]={{'?',4,1,{0},0},{U'月',6,5,{31,17,31},0}};
        Font font{ring,2};
        Clock holidayClock=clock;
        holidayClock.feed.holidays.push_back({20240101,540,"日本","元日"});
        const uint32_t holidayInk[]={green,fills[6],fills[6],fills[0],fills[6]};
        for (int mode=0;mode<5;++mode) {
            holidayClock.weekdayColoring=static_cast<WeekdayColoring>(mode);
            auto f=paint(screen(holidayClock,0,utc),font,font,font,0);
            for (int y=1;y<14;++y) for (int x=46;x<52;++x) {
                bool stroke=x>=47 && y>=2 && (ring[1].rows[y-2] & (1u<<(x-47)));
                assert(rgb(f,x,y)==(stroke?holidayInk[mode]:0));
            }
            assert(rgb(f,2,14)==holidayInk[mode]);
            assert(rgb(f,2+7*5,14)==0x333333 && rgb(f,2+7*6,14)==0x333333);
        }
    }
    assert(weekdayStyle(0,false,WeekdayColoring::Sunday)==-1);
    assert(weekdayStyle(6,false,WeekdayColoring::Sunday)==6);
    assert(weekdayStyle(2,true,WeekdayColoring::SundayHoliday)==6);
    assert(weekdayStyle(5,false,WeekdayColoring::WeekendHoliday)==5);
    assert(weekdayStyle(2,true,WeekdayColoring::AllWeekdays)==2);
    clock.feed.holidays.push_back({20240101,540,"日本","元日"});
    assert(screen(clock,0,utc).weekdayStyle==6);
    clock.weekdayColoring=WeekdayColoring::AllWeekdays;
    assert(screen(clock,0,utc).weekdayStyle==0);
    clock.nav.page[3]=0;
    assert(screen(clock,0,utc+12).main=="00:00:12" && screen(clock,0,utc).sub=="+9 STD");
    clock.command(Action::Center,100);
    assert(screen(clock,100,utc).sub=="+10 DST");
    clock.world.base=765;
    assert(screen(clock,100,utc).sub=="+13:45 DST");
    clock.feed.generated=utc;
    for (int c=0;c<4;++c) {
        clock.nav.category=c;
        for (int p=0;p<8;++p) {
            clock.nav.page[c]=p;
            assert(!screen(clock,200,utc).main.empty());
        }
    }
    clock.nav.category=1; clock.nav.page[1]=2;
    clock.feed.pages[1][2].push_back({utc,"作業中",true});
    assert(screen(clock,0,utc).main=="作業中");
    assert(screen(clock,3900,utc).sub=="00:00");
    clock.command(Action::Busy,4000);
    auto ready=screen(clock,4000,utc);
    assert(ready.icon==Icon::Play && ready.main=="30:00" && ready.sub.empty());
    clock.command(Action::Center,4000);
    auto busy=screen(clock,5000,utc);
    assert(busy.icon==Icon::Briefcase && busy.main=="29:59" && busy.color==amber);
    auto rest=screen(clock,1804000,utc);
    assert(rest.icon==Icon::Cup && rest.main=="05:00" && rest.color==blue);
    clock.command(Action::Center,1805000);
    auto paused=screen(clock,1810000,utc);
    assert(paused.icon==Icon::Pause && paused.main=="04:59" && paused.color==blue);
    clock.command(Action::HoldCenter,1810010);
    clock.busy.focus=60;
    auto hour=screen(clock,1810020,utc);
    assert(hour.main=="1:00:00" && hour.icon==Icon::Play);
    Clock counters;
    counters.nav.page[3]=5;
    auto timer=screen(counters,0,utc);
    assert(timer.icon==Icon::Hourglass);
    Glyph digit{'?',6,5,{31},0};
    Font numbers{&digit,1};
    Font empty{&digit,0};
    checkListWrap(utc);
    checkModeScroll(numbers,utc);
    checkModeScrollAcrossShortcut(utc);
    checkModeScrollAcross(utc);
    checkClockScroll(numbers,utc);
    Clock menus;
    for (Level level:{Level::Category,Level::Menu}) {
        menus.nav.level=level;
        for (int c=0;c<4;++c) for (int p=0;p<8;++p) {
            menus.nav.category=c; menus.nav.page[c]=p;
            auto menu=screen(menus,0,utc);
            auto pixels=paint(menu,numbers,numbers,numbers,0);
            int count=level==Level::Category?4:8, width=40/count;
            int selected=level==Level::Category?c:p;
            for (int x=0;x<40;++x) {
                int red=x%width==width-1?0:x/width==selected?(c==3?blue:serviceInk(c))>>16:0x24;
                assert(pixels.pixels[(15*52+12+x)*3]==red);
            }
            if (c==3) {
                Frame previous;
                line(previous,menu.main,numbers,numbers,2,blue);
                assert(std::equal(pixels.pixels.begin(),pixels.pixels.begin()+15*52*3,previous.pixels.begin()));
            }
        }
    }
    for (const auto& state:{ready,busy,rest,paused,hour}) {
        auto frame=paint(state,numbers,empty,empty,0);
        // All states use the large face on the right, including the hour preset.
        assert(frame.pixels[(4*52+51)*3] && frame.refreshAfter==std::numeric_limits<int>::max());
        const int firstDigit=52-TextRun(state.main,numbers,empty).width;
        assert(firstDigit>10 && frame.pixels[(4*52+firstDigit)*3]);
        assert(frame.pixels[(4*52+10)*3]==0);
    }
    auto face=paint(timer,numbers,numbers,numbers,0);
    assert(face.pixels[(2*52+1)*3] && face.pixels[(2*52+51)*3]);
    assert(face.pixels[(2*52+9)*3]==0);
    counters.nav.page[3]=6;
    counters.stopwatch.toggle(0);
    auto watch=screen(counters,3600000,utc);
    assert(watch.icon==Icon::Stopwatch && watch.main=="1:00:00");
    counters.nav.page[3]=4;
    auto pomoReady=screen(counters,0,utc);
    assert(pomoReady.ready && pomoReady.main=="25:00");
    counters.pomo.command(Action::Center,0);
    assert(screen(counters,1000,utc).icon==Icon::Tomato);
    assert(screen(counters,25*60000,utc).icon==Icon::Cup);
    counters.pomo.command(Action::Center,25*60000+100);
    assert(screen(counters,25*60000+200,utc).paused);

    Clock pop;
    std::string title="長い通知のスクロールを末尾のタイトルまで確認する";
    pop.command(Action::Busy,0);
    pop.command(Action::Center,0);
    pop.feed.events={{100000,"claude-input-1",title},{100001,"action-fail-2","CI main"},
                     {100001,"schedule-1-job-100001","予定項目"},{100001,"legacy","復旧 main"}};
    pop.advance(0,100000);
    assert(screen(pop,0,100000).service==1 && screen(pop,0,100000).servicePage==3);
    auto popupFrame=paint(screen(pop,0,100000),numbers,numbers,numbers,0);
    TextRun popupText("Claude入力依頼 "+title,numbers,numbers);
    assert(popupFrame.advanceAfter==popupText.readTime(developerWidth) && popupFrame.advanceAfter>3500);
    pop.advance(3500,100003);
    assert(screen(pop,3500,100003).service==1);
    pop.advance(90000,100090); // A delayed UI tick does not skip any unread pixels.
    auto tail=paint(screen(pop,90000,100090),numbers,numbers,numbers,popupFrame.advanceAfter-1);
    Frame expectedTail;
    popupText.draw(expectedTail,2,ivory,popupFrame.advanceAfter-1,developerLeft);
    for (int y=0;y<16;++y) for (int x=developerLeft;x<52;++x) {
        auto pos=(y*52+x)*3;
        assert(std::equal(tail.pixels.begin()+pos,tail.pixels.begin()+pos+3,expectedTail.pixels.begin()+pos));
    }
    pop.nextPopup();
    assert(screen(pop,3500,100003).servicePage==2 && screen(pop,3500,100003).service==0);
    pop.nextPopup();
    assert(pop.dueHistory[1].size()==1 && !pop.popupActive && pop.pending.empty());
    auto resumed=screen(pop,90000,100090);
    assert(resumed.icon==Icon::Briefcase && resumed.main=="28:30");
    pop.command(Action::Louder,8000);
    assert(screen(pop,8000,100008).service==-1);
}
