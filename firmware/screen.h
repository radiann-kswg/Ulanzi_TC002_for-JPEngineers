#pragma once
#include "clock.h"
#include "almanac.h"
#include "developer.h"

namespace tc {
inline std::string quotaWindow(const std::string& window,time_t utc) {
    const std::string marker=" リセット ";
    size_t pos=window.find(marker);
    if (pos==std::string::npos) return window;
    auto value=window.substr(0,pos);
    size_t space=value.find_last_of(' ');
    if (space!=std::string::npos) value.erase(0,space+1);
    std::tm reset{};
    const char* end=strptime(window.c_str()+pos+marker.size(),"%Y-%m-%dT%H:%M:%SZ",&reset);
    if (!end || *end) return "-- "+value;
    time_t deadline=timegm(&reset);
    if (deadline<0) return "-- "+value;
    int64_t seconds=int64_t(deadline)-utc;
    if (seconds<=0) return "0m --%";
    if (seconds>=86400) return std::to_string(seconds/86400)+"d "+value;
    if (seconds>=3600) return std::to_string(seconds/3600)+"h "+value;
    if (seconds<60) return "<1m "+value;
    return std::to_string(seconds/60)+"m "+value;
}
inline std::string quotaCountdown(const std::string& text,time_t utc) {
    const std::string prefix="残 ";
    if (text.compare(0,prefix.size(),prefix)!=0 || text.find(" リセット ")==std::string::npos) return text;
    auto windows=text.substr(prefix.size());
    size_t split=windows.find(" / ");
    auto result=prefix+quotaWindow(windows.substr(0,split),utc);
    if (split!=std::string::npos) result+=" / "+quotaWindow(windows.substr(split+3),utc);
    return result;
}
inline Layout screen(const Clock& clock, Millis now, time_t utc) {
    Layout v;
    const auto& nav=clock.nav;
    int c=nav.category,p=nav.page[c];
    auto local=localFields(utc);
    if (clock.alarmActive && !(c==3 && p==5 && !nav.busy && nav.level==Level::Screen)) {
        // Alternate the alarm with the current view so navigation remains usable.
        if ((now/1500)%2==0) { v.main="時間です"; v.color=amber; return v; }
    }
    if (clock.popupActive || clock.noticeUntil>now) {
        v.main=clock.notice; v.color=amber;
        v.popup=clock.popupActive;
        v.service=clock.noticeService; v.servicePage=clock.noticePage;
        return v;
    }
    if (!nav.busy && nav.level!=Level::Screen) {
        v.main=nav.level==Level::Category?categoryName(c):pageName(c,p);
        v.menu=true;
        v.servicePage=nav.level==Level::Category?-1:nav.menuPageIndex(clock.showJapaneseClock());
        v.menuCount=nav.menuPageCount(clock.showJapaneseClock());
        if (c<3) v.service=c;
        if (nav.level==Level::Menu) v.modeScroll=c<3 ? clock.modeScroll : (p<clockScrollPageCount && clock.clockScroll);
        v.color=blue; return v;
    }
    if (nav.busy || (c==3 && p==4)) {
        const Interval& t=nav.busy?clock.busy:clock.pomo;
        bool rest=t.resting(now);
        v.main=duration(t.remaining(now)+999);
        v.icon=rest?Icon::Cup:(nav.busy?Icon::Briefcase:Icon::Tomato);
        v.color=rest?blue:amber;
        if (!t.elapsed.running) {
            bool ready=t.elapsed.value(now)==0;
            if (nav.busy) v.icon=ready?Icon::Play:Icon::Pause;
            else {
                v.ready=ready;
                v.paused=!ready;
            }
        }
        return v;
    }
    if (c<3) {
        v.service=c; v.servicePage=p;
        v.modeScroll=clock.scrollsModes(now);
    }
    if (p==7) {
        if (clock.selection%2==0) {
            v.main=clock.battery<0?"電池 ?":std::to_string(clock.battery)+"%";
            v.gauge=clock.battery<0?0:clock.battery*52/100;
        } else { v.main=clock.ip.empty()?"未接続":clock.ip; }
        return v;
    }
    if (c==3 && (p<=2 || p==Navigation::japaneseClockPage) && !usableEpoch(utc)) {
        v.main="時刻待ち";
        return v;
    }
    if (c==3 && p==0) {
        v.main=clockText(localFields(utc,clock.world.offset()),true);
        v.sub=clock.world.label()+(clock.world.summer?" DST":" STD");
        v.compact=true;
        return v;
    }
    if (c==3 && p==1) {
        v.main=clockText(local,true);
        v.weekday=(local.tm_wday+6)%7; // Monday first, like the stock weekStart=1 setting.
        v.weekdayStyle=weekdayStyle(v.weekday,clock.japanHoliday(utc),clock.weekdayColoring);
        return v;
    }
    if (c==3 && p==2) {
        auto holidays=clock.calendarHolidays(utc);
        v.calendarPanel=int(clock.selection%(3+holidays.size()));
        const auto moon=clock.currentMoon(utc);
        const int moonTenths=int(lround(moon.ageDays*10));
        v.moonPhaseDegrees=int(lround(moon.phaseDegrees))%360;
        char buf[32];
        if (v.calendarPanel>=3) {
            v.main=holidays[v.calendarPanel-3]; v.calendarHoliday=true;
        } else if (!v.calendarPanel) {
            snprintf(buf,sizeof buf,"%d/%d",local.tm_mon+1,local.tm_mday); v.main=buf;
        } else {
            v.main="--:--";
            if (clock.feed.hasLocation) {
                const auto event=nextSunEvent(utc,clock.feed.latitude,clock.feed.longitude,v.calendarPanel==1);
                v.main=hhmm(event.minutes);
                v.calendarDayOffset=event.daysAhead;
            }
        }
        snprintf(buf,sizeof buf,"%d.%d",moonTenths/10,moonTenths%10);
        v.sub=buf;
        return v;
    }
    if (c==3 && p==Navigation::japaneseClockPage) {
        v.japaneseClock=true;
        if (clock.feed.display.showSolarClock) {
            const int minutes=clock.feed.hasLocation?solarClockMinutes(utc,clock.feed.latitude,clock.feed.longitude):-1;
            v.main=hhmm(minutes);
        }
        if (clock.feed.display.showSolarTerm) v.sub=solarTermName(utc);
        return v;
    }
    if (c==3 && p==5) {
        v.icon=Icon::Hourglass;
        auto left=clock.timer.left(now);
        v.main=left>0?duration(left+999):"+"+duration(-left);
        v.gauge=int(std::max<Millis>(0,left)*52/(clock.timer.minutes*60000LL));
        v.color=left<=0?amber:green; return v;
    }
    if (c==3 && p==6) {
        v.icon=Icon::Stopwatch;
        v.main=duration(clock.stopwatch.value(now),true); return v;
    }
    std::vector<Row> scheduled;
    bool isSchedule=(c==1 || c==2) && p<2;
    if (isSchedule) scheduled=clock.scheduleRows(c,p,utc);
    const auto& rows=isSchedule?scheduled:clock.feed.pages[c][p];
    const bool isWeather=c==3 && p==3;
    const size_t count=isWeather?clock.weatherRowCount():rows.size();
    if (!count) {
        v.main=c<3 && p==6?(clock.selection%2?"追加 取得不可":"残 取得不可"):"未取得";
        return v;
    }
    const size_t visibleIndex=clock.selection%count;
    const size_t index=isWeather?clock.weatherRowIndex(visibleIndex):visibleIndex;
    const Row& row=rows[index];
    if (isWeather) {
        v.weatherKind=clock.weatherKind(index);
        v.automatic=clock.autoAt>=0 && clock.entered==clock.autoAt;
    }
    const bool disconnected=utc-clock.feed.generated>90 || clock.feed.generated>utc+90;
    const bool stale=row.stale || disconnected;
    v.main=c<3 && p==6?quotaCountdown(row.text,utc):row.text;
    if (stale) {
        if (!row.stamp) {
            if (c>=3 || p!=6) v.main="未取得";
        }
        else {
            auto t=localFields(row.stamp);
            char date[32]; snprintf(date,sizeof date,"%02d/%02d",t.tm_mon+1,t.tm_mday);
            // Keep both rows in the eight-pixel ASCII face.
            v.stampLine=std::string(disconnected?"OFF ":"OLD ")+date; v.sub=clockText(t);
        }
        v.color=amber;
    }
    return v;
}

inline Frame paint(const Layout& view,const Font& denki,const Font& nega,const Font& maru,Millis elapsed) {
    Frame frame;
    if (view.service>=0) {
        developerPanel(frame,view,denki,nega,maru,elapsed);
        return frame;
    }
    if (view.popup) {
        TextRun value(view.main,denki,maru);
        int end=value.readTime(52);
        frame.advanceAfter=std::max(3500,end);
        value.draw(frame,2,view.color,std::min<Millis>(elapsed,end-1));
        if (elapsed>=end-1) frame.refreshAfter=std::numeric_limits<int>::max();
        return frame;
    }
    if (view.menu) {
        line(frame,view.main,denki,maru,2,view.color,elapsed);
        menuBar(frame,view.servicePage<0?3:view.servicePage,view.servicePage<0?4:view.menuCount,view.color);
        if (view.modeScroll) for (int x=8;x<11;++x) frame.pixel(x,15,green);
        return frame;
    }
    if (view.calendarPanel>=0) {
        if (view.calendarHoliday) {
            TextRun holiday(view.main,denki,maru);
            int end=holiday.readTime(52);
            frame.advanceAfter=std::max(4500,end);
            holiday.draw(frame,2,ivory,std::min<Millis>(elapsed,end-1));
            if (elapsed>=end-1) frame.refreshAfter=std::numeric_limits<int>::max();
            return frame;
        }
        moonDisk(frame,view.moonPhaseDegrees);
        TextRun(view.sub,nega,denki).draw(frame,8,ivory,0,33,true);
        if (view.calendarPanel) {
            horizon(frame,view.calendarPanel==1,view.calendarDayOffset,nega,denki);
            line(frame,view.main,nega,denki,8,ivory);
        } else line(frame,view.main,denki,maru,2,ivory);
        frame.advanceAfter=4500;
    } else if (view.japaneseClock) {
        japaneseClockPanel(frame,view.main,view.sub,denki,maru,amber,ivory);
    } else if (view.icon!=Icon::None) {
        static const uint16_t marks[][12]={
            {}, // None
            {127,34,34,20,8,20,34,42,54,127}, // Hourglass
            {28,8,92,34,73,73,81,65,34,28}, // Stopwatch
            {8,42,28,62,127,123,127,62}, // Tomato
            {10,20,0,63,97,97,63,30}, // Cup
            {0,0,56,40,511,257,511,273,257,511}, // Briefcase
            {0,0,4,12,28,60,124,60,28,12,4}, // Play
            {0,0,102,102,102,102,102,102,102,102}, // Pause
        };
        bool interval=view.icon!=Icon::Hourglass && view.icon!=Icon::Stopwatch;
        frame.mask(marks[static_cast<unsigned>(view.icon)],9,1,interval?0:2,view.color);
        if (view.paused) for (int y=10;y<=13;++y) {
            frame.pixel(3,y,view.color); frame.pixel(5,y,view.color);
        }
        if (view.ready) {
            static const uint16_t play[12]={1,3,7,3,1};
            frame.mask(play,3,3,9,view.color);
        }
        TextRun digits(view.main,denki,maru);
        bool small=digits.width>42;
        if (small) digits=TextRun(view.main,nega,denki);
        digits.draw(frame,interval?(small?8:4):(small?5:2),view.color,elapsed,10,true);
    } else if (!view.stampLine.empty() || !view.weatherKind.empty()) {
        int left=view.weatherKind.empty()?0:11;
        TextRun value(view.main,denki,maru);
        int finish=value.readTime(52-left);
        int read=std::max(3600,finish);
        int cycle=read+(view.stampLine.empty()?0:3000);
        int phase=int(elapsed%cycle);
        if (phase<read) {
            value.draw(frame,2,view.color,std::min(phase,finish-1),left);
            if (phase>=finish) frame.refreshAfter=std::numeric_limits<int>::max();
            frame.wake(read-phase);
            if (left) {
                if (view.automatic && phase<120) {
                    int shift=phase<60?2:1;
                    for (int y=0;y<16;++y) for (int x=51;x>=left;--x) {
                        size_t pos=(y*52+x)*3;
                        for (int k=0;k<3;++k)
                            frame.pixels[pos+k]=x-left>=shift?frame.pixels[pos+k-shift*3]:0;
                    }
                    frame.wake(60-phase%60);
                }
                weatherMark(frame,view.weatherKind,blue);
            }
        }
        else {
            line(frame,view.stampLine,nega,denki,0,amber);
            line(frame,view.sub,nega,denki,8,ivory);
            frame.wake(read+3000-phase);
        }
        if (left) frame.advanceAfter=cycle;
    } else if (view.compact) {
        line(frame,view.main,nega,denki,0,view.color,elapsed);
        line(frame,view.sub,nega,denki,8,ivory,elapsed);
    } else line(frame,view.main,denki,maru,2,view.color,elapsed);
    if (view.gauge>=0) frame.bar(15,view.gauge,view.color);
    if (view.weekday>=0) {
        static const uint32_t kanji[]={U'月',U'火',U'水',U'木',U'金',U'土',U'日'};
        static const uint32_t fill[]={0xB296FF,0xFF8506,0x04BBC3,0x06E987,0xEEC804,0x1F8AFF,0xDB1836};
        const Glyph* dayGlyph=denki.find(kanji[view.weekday]);
        uint32_t ink=view.weekdayStyle>=0?fill[view.weekdayStyle]:green;
        if (dayGlyph) frame.glyph(*dayGlyph,52-dayGlyph->width,2,ink);
        // Only today's segment carries a colour; the other days stay a quiet grey.
        for (int day=0;day<7;++day) {
            uint32_t color=day==view.weekday?ink:0x333333;
            for (int x=2+day*7;x<2+day*7+6;++x)
                for (int y=14;y<=15;++y) frame.pixel(x,y,color);
        }
    }
    return frame;
}
}
