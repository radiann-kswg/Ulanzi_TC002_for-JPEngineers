#include "../../firmware/calendar.h"
#include <cassert>

void solarClock() {
    constexpr double latitude=35.68,longitude=139.77;
    constexpr time_t day=1704034800; // 2024-01-01 00:00 JST
    const auto today=tc::sunEvents(day,latitude,longitude);
    const auto tomorrow=tc::sunEvents(day+tc::secondsPerDay,latitude,longitude);
    const auto yesterday=tc::sunEvents(day-tc::secondsPerDay,latitude,longitude);
    const auto rise=tc::nextSunEvent(today.rise-1,latitude,longitude,true);
    assert(rise.daysAhead==0 && rise.minutes==(today.rise-day)/60);
    const auto nextRise=tc::nextSunEvent(today.rise,latitude,longitude,true);
    assert(nextRise.daysAhead==1 && nextRise.minutes==(tomorrow.rise-day-tc::secondsPerDay)/60);
    assert(tc::nextSunEvent(today.set-1,latitude,longitude,false).daysAhead==0);
    const auto nextSet=tc::nextSunEvent(today.set,latitude,longitude,false);
    assert(nextSet.daysAhead==1 && nextSet.minutes==(tomorrow.set-day-tc::secondsPerDay)/60);
    assert(tc::nextSunEvent(day-1,latitude,longitude,true).daysAhead==1);
    assert(tc::nextSunEvent(day,latitude,longitude,true).daysAhead==0);
    assert(tc::solarClockMinutes(today.rise,latitude,longitude)==360);
    assert(tc::solarClockMinutes((today.rise+today.set)/2,latitude,longitude)==720);
    assert(tc::solarClockMinutes(today.set,latitude,longitude)==1080);
    assert(tc::solarClockMinutes((today.set+tomorrow.rise)/2,latitude,longitude)==0);
    assert(tc::solarClockMinutes((yesterday.set+today.rise)/2,latitude,longitude)==0);
    assert(tc::solarClockMinutes(today.rise-1,latitude,longitude)==359);
    assert(tc::solarClockMinutes(0,latitude,longitude)==-1);
    constexpr time_t summer=1782010800;
    assert(tc::solarClockMinutes(summer,90,longitude)==-1);
    assert(tc::nextSunEvent(summer,90,longitude,false).minutes==-1);
    const auto shifted=tc::nextSunEvent(summer+11*3600+50*60,60,179,true);
    assert(shifted.daysAhead==1 && shifted.minutes>23*60 && shifted.minutes<1440);
}

void solarTerms() {
    // Compare on both sides of published NAOJ boundaries, allowing for the approximation.
    struct Transition { time_t utc; const char* before; const char* after; };
    const Transition transitions[]={
        {1774017960,"啓蟄","春分"},
        {1796611980,"小雪","大雪"},
        {1799158200,"冬至","小寒"},
    };
    for (const auto& term:transitions) {
        assert(std::string(tc::solarTermName(term.utc-3600))==term.before);
        assert(std::string(tc::solarTermName(term.utc+3600))==term.after);
    }
    assert(*tc::solarTermName(0)=='\0');
}

void lunarPhases() {
    // NAOJ 2026-12 new moon, first quarter, full moon and last quarter (JST).
    constexpr time_t newMoon=1796777520;
    const auto before=tc::lunarReading(newMoon-6*3600);
    const auto after=tc::lunarReading(newMoon+6*3600);
    assert(before.ageDays>28.5 && before.phaseDegrees>350);
    assert(std::abs(after.ageDays-0.25)<0.05 && after.phaseDegrees<5);
    assert(std::abs(tc::lunarReading(1797486180).phaseDegrees-90)<0.5);
    const auto full=tc::lunarReading(1798075680);
    assert(std::abs(full.phaseDegrees-180)<0.5);
    assert(std::abs(full.ageDays-(1798075680-newMoon)/86400.0)<0.05);
    assert(std::abs(tc::lunarReading(1798657140).phaseDegrees-270)<0.5);
}

int main() {
    auto jst=tc::localFields(1704034800);
    assert(jst.tm_year==124 && jst.tm_mon==0 && jst.tm_mday==1 && jst.tm_hour==0);
    auto west=tc::localFields(1704034800,-300);
    assert(west.tm_mday==31 && west.tm_hour==10);
    auto sun=tc::sunTimes(jst,35.68,139.77);
    assert(std::abs(sun.rise-411)<=4 && std::abs(sun.set-998)<=4);
    assert(tc::hhmm(1023)=="17:03");
    solarClock();
    solarTerms();
    lunarPhases();
}
