#pragma once
#include <cmath>
#include <ctime>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <string>

namespace tc {
inline bool usableEpoch(int64_t seconds) {
    return seconds >= 1577836800 && seconds <= std::numeric_limits<time_t>::max();
}
inline std::tm localFields(time_t epoch, int offsetMinutes=540) {
    time_t shifted = epoch + offsetMinutes * 60;
    std::tm result{};
    gmtime_r(&shifted,&result);
    return result;
}
inline std::string clockText(const std::tm& t, bool seconds=false) {
    char out[12];
    if (seconds) snprintf(out,sizeof out,"%02d:%02d:%02d",t.tm_hour,t.tm_min,t.tm_sec);
    else snprintf(out,sizeof out,"%02d:%02d",t.tm_hour,t.tm_min);
    return out;
}
struct SunTimes { int rise, set; };
// NOAA fractional-year approximation, 90.833 degree apparent zenith, local JST.
inline SunTimes sunTimes(const std::tm& date,double latitude,double longitude) {
    const double rad = 3.141592653589793 / 180;
    int y = date.tm_year + 1900;
    bool leap = y%4==0 && (y%100!=0 || y%400==0);
    double g = 360*rad * date.tm_yday / (leap ? 366 : 365);
    double eq = 229.18*(0.000075+0.001868*cos(g)-0.032077*sin(g)-0.014615*cos(2*g)-0.040849*sin(2*g));
    double dec = 0.006918-0.399912*cos(g)+0.070257*sin(g)-0.006758*cos(2*g)
                 +0.000907*sin(2*g)-0.002697*cos(3*g)+0.00148*sin(3*g);
    double h = (cos(90.833*rad)-sin(latitude*rad)*sin(dec))/(cos(latitude*rad)*cos(dec));
    if (!(h>=-1 && h<=1)) return {-1,-1};
    double noon = 720 - 4*longitude - eq + 540;
    double halfDay = 4*acos(h)/rad;
    return {int(lround(noon-halfDay)),int(lround(noon+halfDay))};
}

constexpr int secondsPerDay=86400;
constexpr int jstOffsetSeconds=9*3600;
constexpr double degreesToRadians=3.141592653589793/180;

inline int64_t jstDayStart(time_t utc) {
    return int64_t(utc)-(int64_t(utc)+jstOffsetSeconds)%secondsPerDay;
}

struct SunEvents { int64_t rise, set; };
inline SunEvents sunEvents(int64_t day,double latitude,double longitude) {
    const int64_t midnight=day+jstOffsetSeconds;
    if (midnight>std::numeric_limits<time_t>::max()) return {0,0};
    const auto times=sunTimes(localFields(static_cast<time_t>(midnight),0),latitude,longitude);
    if (times.rise>=times.set) return {0,0};
    return {day+times.rise*60,day+times.set*60};
}

struct NextSunEvent { int minutes, daysAhead; };
inline NextSunEvent nextSunEvent(time_t utc,double latitude,double longitude,bool rise) {
    if (!usableEpoch(utc)) return {-1,0};
    const int64_t today=jstDayStart(utc);
    // At longitudes far from Japan, a nominal day's event can fall on an adjacent JST date.
    for (int day=-1;day<=2;++day) {
        const auto events=sunEvents(today+day*secondsPerDay,latitude,longitude);
        const int64_t event=rise?events.rise:events.set;
        if (event>utc) {
            const auto elapsed=event-today;
            return {int(elapsed%secondsPerDay/60),int(elapsed/secondsPerDay)};
        }
    }
    return {-1,0};
}

inline int solarClockMinutes(time_t utc,double latitude,double longitude) {
    if (!usableEpoch(utc)) return -1;
    const int64_t today=jstDayStart(utc);
    int64_t previous=0,next=std::numeric_limits<int64_t>::max();
    bool daylight=false,nextRise=false;
    for (int day=-2;day<=2;++day) {
        const auto events=sunEvents(today+day*secondsPerDay,latitude,longitude);
        if (!events.rise) continue;
        for (auto event:{events.rise,events.set}) {
            if (event<=utc && event>previous) { previous=event; daylight=event==events.rise; }
            if (event>utc && event<next) { next=event; nextRise=event==events.rise; }
        }
    }
    if (!previous || next==std::numeric_limits<int64_t>::max() || daylight==nextRise) return -1;
    // Sunrise anchors 06:00, sunset 18:00. Each interval spans 12 clock hours.
    return ((daylight?360:1080)+int((int64_t(utc)-previous)*720/(next-previous)))%1440;
}

inline double daysSinceJ2000(time_t utc) {
    // Approximate TT from UTC for the supported clock years.
    return (double(utc)+69.184-946728000)/secondsPerDay;
}

inline double solarLongitude(double days) {
    // US Naval Observatory approximate apparent solar longitude.
    const double anomaly=(357.529+0.98560028*days)*degreesToRadians;
    return 280.459+0.98564736*days+1.915*sin(anomaly)+0.020*sin(2*anomaly);
}

inline const char* solarTermName(time_t utc) {
    if (!usableEpoch(utc)) return "";
    static const char* terms[]={
        "春分","清明","穀雨","立夏","小満","芒種","夏至","小暑","大暑","立秋","処暑","白露",
        "秋分","寒露","霜降","立冬","小雪","大雪","冬至","小寒","大寒","立春","雨水","啓蟄"
    };
    const double longitude=fmod(solarLongitude(daysSinceJ2000(utc)),360.0);
    return terms[int((longitude<0?longitude+360:longitude)/15)%24];
}

inline double lunarElongation(double days) {
    // Astronomical Almanac short series for geocentric lunar ecliptic longitude.
    const double t=days/36525;
    const double longitude=218.32+481267.883*t
        +6.29*sin((134.9+477198.85*t)*degreesToRadians)
        -1.27*sin((259.2-413335.38*t)*degreesToRadians)
        +0.66*sin((235.7+890534.23*t)*degreesToRadians)
        +0.21*sin((269.9+954397.70*t)*degreesToRadians)
        -0.19*sin((357.5+35999.05*t)*degreesToRadians)
        -0.11*sin((186.6+966404.05*t)*degreesToRadians);
    return longitude-solarLongitude(days);
}

struct LunarReading { double ageDays, phaseDegrees; };
inline LunarReading lunarReading(time_t utc) {
    const double days=daysSinceJ2000(utc);
    const double elongation=lunarElongation(days);
    // Use unwrapped longitude so each integer turn uniquely identifies a new moon.
    const double conjunction=360*floor(elongation/360);
    double before=days-32,after=days;
    while (after-before>1.0/1440) {
        const double middle=(before+after)/2;
        if (lunarElongation(middle)<conjunction) before=middle;
        else after=middle;
    }
    return {days-(before+after)/2,elongation-conjunction};
}
inline std::string hhmm(int minutes) {
    if (minutes < 0) return "--:--";
    minutes %= 1440;
    char out[8]; snprintf(out,sizeof out,"%02d:%02d",minutes/60,minutes%60);
    return out;
}
}
