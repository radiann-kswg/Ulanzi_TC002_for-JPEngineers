#include "../../firmware/clock.h"
#include <cassert>
#include <cstdio>
using namespace tc;

// 2024-01-01 00:00:00 UTC. Convert the displayed boundary back to UTC for each dial.
constexpr time_t midnightUTC=1704067200;

void day(int page,int offset,bool summer,time_t date) {
    Clock clock;
    clock.nav.page[3]=page;
    clock.world.base=offset;
    clock.world.summer=summer;
    const int displayedOffset=page==0 ? clock.world.offset() : 540;
    for (int h=0;h<24;++h) {
        time_t top=date+h*3600-displayedOffset*60;
        const bool newYear=date==midnightUTC && h==0;
        const bool eve=date==midnightUTC-86400;
        Millis start=h*3600000LL;
        clock.advance(start,top-1);
        int melodies=0,noons=0,midnights=0;
        for (int ms=0;ms<11000;ms+=50) {
            Sound cue=clock.advance(start+1000+ms,top+ms/1000);
            // The displayed hour's own melody plays once, at the boundary.
            if (cue>=Sound::Hour1 && cue<=Sound::Hour23) {
                char expected[8];
                std::snprintf(expected,sizeof expected,"hour%02d",h>=13 && (h<=17 || eve) ? h-12 : h);
                assert(ms==0 && h%12 && std::string(soundAsset(cue).fallback)==expected);
                ++melodies;
            }
            noons+=cue==Sound::Noon;
            midnights+=cue==Sound::Midnight;
        }
        assert(melodies==(h%12!=0) && noons==(h==12 || newYear) && midnights==(h==0 && !newYear));
    }
}

void developerChimes() {
    const time_t top=midnightUTC+2*3600; // 11:00 JST
    for (int service=0;service<3;++service) {
        Clock clock;
        clock.nav.category=service;
        clock.world.base=345;
        assert(clock.advance(0,top-1)==Sound::None);
        assert(clock.advance(1000,top)==Sound::Hour11);
        assert(clock.advance(2000,top+1)==Sound::None);
        assert(clock.advance(60000,top+59)==Sound::None);
        assert(clock.advance(61000,top+60)==Sound::None);
    }

    Clock switched;
    switched.nav.category=0;
    assert(switched.advance(0,top-1)==Sound::None);
    switched.nav.category=1;
    assert(switched.advance(1000,top)==Sound::Hour11);
    switched.command(Action::Busy,1200);
    assert(switched.advance(1200,top-1)==Sound::None);
    assert(switched.advance(1500,top)==Sound::None);
    switched.command(Action::Busy,1600);
    switched.nav.category=3;
    assert(switched.advance(1600,top-1)==Sound::None);
    assert(switched.advance(1800,top)==Sound::None);
    assert(switched.advance(2800,top+1)==Sound::Tick);

    Clock startup;
    startup.nav.category=2;
    assert(startup.advance(0,top)==Sound::None);
    assert(startup.advance(1000,top+1)==Sound::None);
}

void busyChimes() {
    const time_t top=midnightUTC+3*3600; // Noon JST
    Clock activity;
    activity.command(Action::Busy,0);
    activity.command(Action::Center,0);
    assert(activity.advance(1000,top-1)==Sound::Tick);
    assert(activity.advance(2000,top)==Sound::Noon);
    assert(activity.advance(3000,top+1)==Sound::Tick);

    Clock rest;
    rest.busy.focus=1;
    rest.command(Action::Busy,0);
    rest.command(Action::Center,0);
    assert(rest.advance(59000,top-1)==Sound::Tick);
    assert(rest.advance(60000,top)==Sound::Rest);
    assert(rest.advance(61000,top+1)==Sound::RestTick);
    rest.advance(62000,top+3599);
    assert(rest.advance(63000,top+3600)==Sound::Hour1);
    assert(rest.advance(64000,top+3601)==Sound::RestTick);

    Clock alarm;
    alarm.nav.category=2;
    alarm.timer.minutes=1;
    alarm.timer.command(Action::Center,0);
    alarm.advance(59000,top-1);
    assert(alarm.advance(60000,top)==Sound::TimerExpired);
    assert(alarm.advance(61000,top+1)==Sound::None);
}
int main() {
    for (int d=-2;d<=1;++d) {
        const time_t date=midnightUTC+d*86400;
        day(1,0,false,date);
        day(0,345,false,date);
        day(0,-210,true,date);
        day(0,840,false,date);
    }
    developerChimes();
    busyChimes();
    Clock clock;
    clock.nav.page[3]=0;
    clock.world.base=0;
    time_t top=midnightUTC+11*3600;
    assert(clock.advance(0,top-1)==Sound::None);
    clock.feed.events.push_back({top,"dot-new-test","test"});
    assert(clock.advance(2000,top+1)==Sound::Hour11);
    assert(!clock.popupActive && clock.pending.size()==1);
    clock.world.summer=true;
    assert(clock.advance(2100,top+1,false)==Sound::None);
    assert(clock.advance(2200,top+1)==Sound::Notification);
    assert(clock.advance(3000,top+2)==Sound::Tick);
    clock.advance(3600000,top+3599);
    clock.volume=0;
    assert(clock.advance(3601000,top+3600)==Sound::None);
    clock.volume=4;
    assert(clock.advance(3602000,top+3601)==Sound::Tick);
    // A wall-clock correction crossing an hour does not start a belated chime.
    assert(clock.advance(3603000,top+7200)==Sound::None);
    Clock corrected;
    corrected.nav.page[3]=0;
    corrected.world.base=0;
    top=midnightUTC+2*3600;
    corrected.advance(0,top-1);
    assert(corrected.advance(1000,top)==Sound::Hour2);
    assert(corrected.advance(1200,top-1)==Sound::None);
    assert(corrected.advance(1600,top)==Sound::None);
    assert(corrected.advance(1850,top)==Sound::None);
    assert(corrected.advance(2700,top+1)==Sound::Tick);
}
