#include "../../firmware/clock.h"
#include <cassert>
using namespace tc;

void counterTicks(int page,bool busy) {
    Clock clock;
    clock.nav.page[3]=page;
    if (busy) clock.command(Action::Busy,0);
    const Sound beat=page==6 && !busy ? Sound::StopwatchTick : Sound::Tick;
    auto advance=[&](Millis now) { return clock.advance(now,1704034800+now/1000); };
    assert(advance(1000)==Sound::None);
    clock.command(Action::Center,1250);
    assert(advance(2249)==Sound::None && advance(2250)==beat);
    assert(advance(2300)==Sound::None && advance(3250)==beat);
    clock.command(Action::Center,3350);
    assert(advance(5700)==Sound::None);
    clock.command(Action::Center,6000);
    assert(advance(6899)==Sound::None && advance(6900)==beat);
    clock.command(Action::HoldCenter,6950);
    assert(advance(8000)==Sound::None);
}

void clockRotationChimes(time_t boundary,Sound expected) {
    Clock clock;
    clock.clockScroll=true;
    clock.world.base=60;
    clock.nav.page[3]=0;
    assert(clock.advance(0,boundary-31)==Sound::None);
    assert(!clock.rotateClockPage(0));
    clock.advance(15000,boundary-16);
    assert(clock.rotateClockPage(15000) && clock.nav.page[3]==1);
    assert(clock.advance(16000,boundary-15)==Sound::Tick);
    clock.advance(30000,boundary-1);
    assert(clock.rotateClockPage(30000) && clock.nav.page[3]==2);
    assert(clock.advance(31000,boundary)==expected);
    assert(clock.advance(31050,boundary)==Sound::None);
    assert(clock.advance(32000,boundary+1)==Sound::Tick);
}

void japaneseClockRotation() {
    Clock clock;
    clock.clockScroll=true;
    clock.clockScrollTargets=allClockScrollTargets;
    clock.feed.display.showSolarTerm=true;
    clock.nav.page[3]=0;
    assert(!clock.rotateClockPage(0));
    assert(clock.rotateClockPage(15000) && clock.nav.page[3]==1);
    assert(clock.rotateClockPage(30000) && clock.nav.page[3]==2);
    assert(!clock.rotateClockPage(44999,true));
    assert(clock.rotateClockPage(45000,true) && clock.nav.page[3]==Navigation::japaneseClockPage);
    assert(!clock.rotateClockPage(59999));
    assert(clock.rotateClockPage(60000) && clock.nav.page[3]==3);
    assert(clock.rotateClockPage(75000) && clock.nav.page[3]==0);

    clock.clockScrollTargets=japaneseClockScrollTarget;
    assert(clock.rotateClockPage(90000) && clock.nav.page[3]==Navigation::japaneseClockPage);
    assert(!clock.rotateClockPage(105000));
    const auto previous=clock.feed.display;
    clock.feed.display.showSolarTerm=false;
    clock.displayOptionsChanged(105001,previous);
    assert(clock.nav.page[3]==1 && clock.clockScrollTargets==japaneseClockScrollTarget);
    assert(!clock.rotateClockPage(105001) && !clock.rotateClockPage(120001));
    clock.feed.display.showSolarClock=true;
    assert(!clock.rotateClockPage(120002));
    assert(clock.rotateClockPage(135002) && clock.nav.page[3]==Navigation::japaneseClockPage);
}

int main() {
    counterTicks(4,false);
    counterTicks(5,false);
    counterTicks(6,false);
    counterTicks(1,true);

    const time_t midnight=1704034800+86400; // Ordinary midnight, January 2 JST.
    clockRotationChimes(1704034800,Sound::Noon); // New Year in Japan.
    clockRotationChimes(midnight+60,Sound::Minute);
    clockRotationChimes(midnight+3600,Sound::Hour1);
    japaneseClockRotation();
    for (unsigned mask : {defaultClockScrollTargets,japaneseClockScrollTarget}) {
        Clock japanese;
        japanese.nav.page[3]=Navigation::japaneseClockPage;
        japanese.feed.display.showSolarClock=true;
        japanese.clockScroll=true;
        japanese.clockScrollTargets=mask;
        japanese.stopwatch.toggle(0);
        const bool usesClockAudio=mask==japaneseClockScrollTarget;
        assert(japanese.advance(0,midnight-1)==Sound::None);
        assert(japanese.advance(1000,midnight)==(usesClockAudio ? Sound::Midnight : Sound::StopwatchTick));
        assert(japanese.advance(1050,midnight)==Sound::None);
        assert(japanese.advance(2000,midnight+1)==(usesClockAudio ? Sound::Tick : Sound::StopwatchTick));
    }
    for (unsigned mask : {0u,3u,4u}) {
        Clock calendar;
        calendar.nav.page[3]=2;
        calendar.clockScroll=true;
        calendar.clockScrollTargets=mask;
        calendar.stopwatch.toggle(0);
        assert(calendar.advance(0,midnight-1)==Sound::None);
        assert(calendar.advance(1000,midnight)==(mask==4 ? Sound::Midnight : Sound::StopwatchTick));
        assert(calendar.advance(2000,midnight+1)==(mask==4 ? Sound::Tick : Sound::StopwatchTick));
    }
    for (bool enabled : {false,true}) for (unsigned mask : {0u,7u,8u,15u}) {
        Clock weather;
        weather.nav.page[3]=3;
        weather.clockScroll=enabled;
        weather.clockScrollTargets=mask;
        weather.stopwatch.toggle(0);
        const bool usesClockAudio=enabled && (mask & 8u);
        assert(weather.advance(0,midnight-1)==Sound::None);
        assert(weather.advance(1000,midnight)==(usesClockAudio ? Sound::Midnight : Sound::StopwatchTick));
        assert(weather.advance(2000,midnight+1)==(usesClockAudio ? Sound::Tick : Sound::StopwatchTick));
        assert(weather.advance(60500,midnight+59)==(usesClockAudio ? Sound::None : Sound::StopwatchTick));
        assert(weather.advance(61000,midnight+60)==(usesClockAudio ? Sound::Minute : Sound::StopwatchTick));
    }
    Clock zoneChange;
    zoneChange.clockScroll=true;
    zoneChange.world.base=60;
    zoneChange.nav.page[3]=2;
    assert(!zoneChange.rotateClockPage(0));
    assert(zoneChange.advance(15000,midnight-1)==Sound::None);
    assert(zoneChange.rotateClockPage(15000,true) && zoneChange.nav.page[3]==0);
    assert(zoneChange.advance(16000,midnight)==Sound::Minute);
    assert(zoneChange.advance(16001,midnight)==Sound::None);

    Clock boundary;
    boundary.clockScroll=true;
    boundary.nav.page[3]=2;
    assert(!boundary.rotateClockPage(0));
    assert(boundary.advance(14000,midnight-1)==Sound::None);
    assert(boundary.advance(15000,midnight)==Sound::Midnight);
    assert(boundary.rotateClockPage(15000,true) && boundary.nav.page[3]==0);
    assert(boundary.advance(15050,midnight)==Sound::None);
    assert(boundary.advance(15100,midnight-1)==Sound::None);
    assert(boundary.advance(15200,midnight)==Sound::None);
    assert(boundary.advance(16000,midnight+1)==Sound::Tick);

    Clock app;
    auto t=midnight;
    app.advance(0,t-1);
    assert(app.advance(1000,t)==Sound::Midnight);
    assert(app.advance(1050,t)==Sound::None);
    assert(app.advance(2000,t+1)==Sound::Tick);
    assert(app.advance(60000,t+59)==Sound::None);
    assert(app.advance(61000,t+60)==Sound::Minute);
    app.advance(3599000,t+3599);
    assert(app.advance(3600000,t+3600)==Sound::Hour1);
    app.nav.page[3]=5; app.timer.minutes=1;
    app.command(Action::Center,1000);
    app.command(Action::Busy,2000);
    app.feed.events.push_back({t+61,"pr-open-x","r#1 CI"});
    assert(app.advance(62000,t+61)==Sound::TimerExpired && !app.popupActive && app.pending.size()==1);
    app.command(Action::Busy,63000);
    assert(app.command(Action::Center,63000)==Sound::Silence);
    assert(!app.timer.elapsed.running && app.timer.left(63001)==60000);
    assert(app.advance(64000,t+63)==Sound::Notification && app.noticeUntil==0);
    assert(app.popupActive && app.notice=="PR作成 r#1 CI");
    app.nav.page[3]=0;
    app.command(Action::Plus,65000); app.command(Action::HoldPlus,67000);
    assert(app.world.base==615);
    Clock offline;
    offline.nav.busy=true;
    offline.feed.generated=t-120;
    offline.feed.events={{t,"schedule-1-job-1","確認"},{t+300,"schedule-1-job-2","確認"}};
    offline.advance(1000,t);
    assert(offline.pending.empty() && offline.notice.empty());
    assert(offline.scheduleRows(1,0,t).size()==1);
    assert(offline.scheduleRows(1,1,t).at(0).text.find("00:05")!=std::string::npos);
    offline.advance(1100,t);
    assert(offline.scheduleRows(1,0,t).size()==1);

    Clock inbox;
    inbox.feed.events={{t,"issue-open-1","r#1"},{t,"pr-open-2","r#2"},{t,"pr-close-2","r#2"},
        {t,"action-fail-ci","CI"},{t,"claude-input-a","A"},{t,"codex-input-b","B"},{t,"dot-new-c",""},
        {t,"legacy","PR通知 コメント"},{t,"schedule-2-test-1","Codexの予定"}};
    assert(inbox.advance(0,t)==Sound::Notification);
    for (auto label:{"Issue起票 r#1","PR作成 r#2","PR終了 r#2","GitHub Action失敗 CI",
                     "Claude入力依頼 A","Codex入力依頼 B","GPT dot新着通知"}) {
        assert(inbox.popupActive && inbox.notice==label);
        assert(inbox.advance(50,t)==Sound::None);
        bool another=!inbox.pending.empty();
        assert(inbox.nextPopup()==(another ? Sound::Notification : Sound::None));
    }
    inbox.advance(1000,t+1);
    assert(!inbox.popupActive && inbox.pending.empty() && inbox.dueHistory[2].size()==1);

    Clock collision;
    collision.pomo.focus=1; collision.timer.minutes=1;
    collision.pomo.command(Action::Center,0); collision.timer.command(Action::Center,0);
    collision.advance(59000,t-1);
    assert(collision.advance(60000,t)==Sound::TimerExpired);
    assert(collision.advance(60100,t)==Sound::None);
    assert(collision.advance(62000,t+2)==Sound::Alarm);
    collision.nav.page[3]=5;
    assert(collision.command(Action::Center,62001)==Sound::Silence);
    assert(collision.advance(62100,t+2)==Sound::None);

    Clock parallel;
    parallel.nav.page[3]=6;
    parallel.timer.elapsed.toggle(0);
    parallel.stopwatch.toggle(250);
    parallel.command(Action::Busy,500);
    parallel.busy.focus=parallel.busy.rest=1;
    parallel.command(Action::Center,500);
    assert(parallel.advance(1000,t)==Sound::None);
    assert(parallel.advance(1250,t)==Sound::None);
    assert(parallel.advance(1500,t)==Sound::Tick);
    assert(parallel.advance(60500,t+59)==Sound::Rest);
    assert(parallel.advance(61500,t+60)==Sound::RestTick);
    assert(parallel.advance(120500,t+119)==Sound::Resume);
    parallel.command(Action::Busy,120550);
    assert(parallel.advance(121000,t+120)==Sound::None);
    assert(parallel.advance(121250,t+120)==Sound::StopwatchTick);
    parallel.nav.page[3]=1;
    assert(parallel.advance(121500,t+120)==Sound::None);
    assert(parallel.advance(122000,t+121)==Sound::Tick);
    assert(parallel.advance(122250,t+121)==Sound::None);
    assert(parallel.advance(179500,t+179)==Sound::None);
    assert(parallel.advance(180000,t+180)==Sound::Minute);
    assert(parallel.advance(180500,t+180)==Sound::Rest);

    Clock pomodoro;
    pomodoro.nav.page[3]=4;
    for (int old : {10,15,28,60}) assert(pomoFocusMinutes(old)==25);
    assert(pomodoro.pomo.focus==25);
    for (int minutes : {30,35,40,45,25}) {
        pomodoro.command(Action::Minus,0);
        assert(pomodoro.pomo.focus==minutes);
        assert(pomodoro.notice=="活動 "+std::to_string(minutes)+"分");
    }
    pomodoro.command(Action::Center,250);
    pomodoro.command(Action::Minus,350);
    pomodoro.timer.elapsed.toggle(500);
    assert(pomodoro.advance(1250,t)==Sound::Tick);
    assert(pomodoro.advance(1500,t)==Sound::None);
    pomodoro.timer.elapsed.reset();
    pomodoro.command(Action::Knob,1600);
    assert(pomodoro.advance(2250,t+1)==Sound::Tick);
    assert(pomodoro.advance(25*60000+250,t+1500)==Sound::PomodoroRest);
    assert(pomodoro.advance(25*60000+1250,t+1501)==Sound::RestTick);
    assert(pomodoro.advance(35*60000+250,t+2100)==Sound::PomodoroResume);
    assert(pomodoro.advance(35*60000+300,t+2100)==Sound::None);
}
