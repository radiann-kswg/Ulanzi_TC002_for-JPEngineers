#pragma once
#include "calendar.h"
#include "display.h"
#include "feed.h"
#include "sound.h"
#include "timing.h"
#include <deque>
#include <set>

namespace tc {
constexpr Millis modeScrollInterval=15000;
constexpr unsigned defaultClockScrollTargets=7;
constexpr unsigned japaneseClockScrollTarget=1u<<4;
constexpr unsigned allClockScrollTargets=(japaneseClockScrollTarget<<1)-1;
struct ClockScrollPage { int page; unsigned target; };
constexpr ClockScrollPage clockScrollPages[]={
    {0,1u<<0},{1,1u<<1},{2,1u<<2},{Navigation::japaneseClockPage,japaneseClockScrollTarget},{3,1u<<3}
};
constexpr int clockScrollPageCount=sizeof clockScrollPages/sizeof clockScrollPages[0];
inline int clockScrollPageIndex(int page) {
    for (int i=0;i<clockScrollPageCount;++i) if (clockScrollPages[i].page==page) return i;
    return -1;
}
inline unsigned clockScrollTarget(int page) {
    const int index=clockScrollPageIndex(page);
    return index>=0 ? clockScrollPages[index].target : 0;
}
inline const char* categoryName(int category) {
    static const char* names[]={"GitHub","Claude","Codex","時計"}; return names[category];
}
inline const char* pageName(int category,int page) {
    static const char* github[]={"PR一覧","PR残件","Actions","Issue一覧","Issue残件","レビュー","利用残量","電池・IP"};
    static const char* ai[]={"予定通知","次の予定","作業状況","入力待ち","件数","直近完了","利用残量","電池・IP"};
    static const char* clock[]={"世界時計","時刻","暦","天気","ポモドーロ","タイマー","ストップ","電池・IP","和時計"};
    return (category==3?clock:category==0?github:ai)[page];
}
struct Clock {
    Navigation nav;
    World world;
    Timer timer;
    Interval pomo{pomoMinFocus,10}, busy{30,5};
    Elapsed stopwatch;
    int volume=3, battery=-1;
    std::string ip;
    Feed feed;
    size_t selection=0;
    Millis entered=0, noticeUntil=0;
    Millis autoAt=-1;
    bool modeScroll=false;
    bool modeScrollAcross=false;
    bool clockScroll=false;
    unsigned clockScrollTargets=defaultClockScrollTargets;
    Millis clockScrollAt=-1;
    std::string notice;
    int noticeService=-1,noticePage=-1;
    bool popupActive=false;
    std::set<std::string> handled;
    std::deque<std::string> order;
    struct Popup { std::string text; int service,page; };
    std::deque<Popup> pending;
    std::array<std::deque<Row>,3> dueHistory;
    int64_t checkedAt=-1;
    Millis lastAlarm=-10000, lastAdvance=0;
    int64_t lastSecond=-1, lastHourBoundary=-1;
    // A time zone change establishes a new reference without replaying its current hour.
    static constexpr int noChimeOffset=-2000;
    int lastChimeOffset=noChimeOffset;
    bool wasOnDial=false;
    bool wasRest[2]={false,false};
    bool alarmActive=false;
    WeekdayColoring weekdayColoring=WeekdayColoring::AllHolidays;
    mutable time_t moonMinute=-1;
    mutable LunarReading moon{};

    LunarReading currentMoon(time_t utc) const {
        if (moonMinute!=utc/60) {
            moonMinute=utc/60;
            moon=lunarReading(moonMinute*60);
        }
        return moon;
    }

    bool showJapaneseClock() const {
        return feed.display.showSolarClock || feed.display.showSolarTerm;
    }

    unsigned effectiveClockScrollTargets() const {
        return showJapaneseClock() ? clockScrollTargets : clockScrollTargets & ~japaneseClockScrollTarget;
    }

    void displayOptionsChanged(Millis now,const DisplayOptions& previous) {
        if (!showJapaneseClock() && nav.page[3]==Navigation::japaneseClockPage) {
            nav.page[3]=1;
        } else if (nav.page[3]!=3 || feed.display.weatherFlags()==previous.weatherFlags()) return;
        if (nav.category!=3) return;
        selection=0;
        entered=now;
        autoAt=clockScrollAt=-1;
    }

    const std::string& weatherKind(size_t index) const {
        static const std::string cloud="cloud";
        return index<feed.weatherKinds.size() && !feed.weatherKinds[index].empty()
            ? feed.weatherKinds[index] : cloud;
    }

    bool weatherRowVisible(size_t index) const {
        const auto& kind=weatherKind(index);
        if (kind=="place") return feed.display.showLocation;
        if (kind=="pressure") return feed.display.showPressure;
        if (kind=="wind") return feed.display.showWind;
        return true;
    }

    size_t weatherRowCount() const {
        const size_t total=feed.pages[3][3].size();
        size_t visible=0;
        for (size_t i=0;i<total;++i) if (weatherRowVisible(i)) ++visible;
        return visible;
    }

    size_t weatherRowIndex(size_t visibleIndex) const {
        for (size_t i=0;i<feed.pages[3][3].size();++i) {
            if (!weatherRowVisible(i)) continue;
            if (!visibleIndex) return i;
            --visibleIndex;
        }
        return feed.pages[3][3].size();
    }

    static int dateKey(const std::tm& date) {
        return (date.tm_year+1900)*10000+(date.tm_mon+1)*100+date.tm_mday;
    }
    std::vector<const Holiday*> holidaysAt(int date,int offset) const {
        std::vector<const Holiday*> result;
        for (const auto& holiday:feed.holidays)
            if (holiday.offset==offset && holiday.date==date) result.push_back(&holiday);
        return result;
    }
    bool japanHoliday(time_t utc) const {
        return !holidaysAt(dateKey(localFields(utc)),540).empty();
    }
    std::vector<std::string> calendarHolidays(time_t utc) const {
        std::vector<std::string> result;
        const int japan=dateKey(localFields(utc));
        const int offset=world.offset();
        const int abroad=dateKey(localFields(utc,offset));
        for (const auto* holiday:holidaysAt(japan,540))
            result.push_back(holiday->region+" "+holiday->name);
        if (offset!=540) for (const auto* holiday:holidaysAt(abroad,offset))
            result.push_back(holiday->region+" "+holiday->name);
        return result;
    }

    void intervalKey(Interval& cycle,bool isBusy,Action a,Millis now) {
        if (!cycle.elapsed.running && cycle.elapsed.value(now)==0) {
            if (a==Action::Minus) {
                if (isBusy) cycle.focus=cycle.focus==30?45:cycle.focus==45?60:30;
                else cycle.focus=pomoFocusMinutes(cycle.focus+pomoFocusStep);
            }
            if (a==Action::Plus) cycle.rest=cycle.rest==5?10:cycle.rest==10?15:5;
            if (a==Action::Plus || a==Action::Minus) {
                notice=std::string(a==Action::Plus?"休憩 ":"活動 ")+
                    std::to_string(a==Action::Plus?cycle.rest:cycle.focus)+"分";
                noticeUntil=now+1200;
            }
        }
        cycle.command(a,now);
    }

    Sound command(Action a,Millis now) {
        if (a==Action::None) return Sound::None;
        clockScrollAt=-1;
        noticeUntil=0;
        popupActive=false;
        noticeService=noticePage=-1;
        if (a==Action::Louder || a==Action::Quieter) {
            volume=clamp(volume+(a==Action::Louder?1:-1),0,6);
            notice="音量 "+std::to_string(volume); noticeUntil=now+900;
            return Sound::Button;
        }
        if (nav.navigate(a,showJapaneseClock())) {
            entered=now;
            if (a!=Action::Busy) selection=0;
            return a==Action::Previous || a==Action::Next ? Sound::Rotate : Sound::Enter;
        }
        if (nav.busy) { intervalKey(busy,true,a,now); return Sound::Button; }
        if (nav.level==Level::Category && a==Action::Center) {
            modeScrollAcross=!modeScrollAcross;
            notice=modeScrollAcross?"横断 ON":"横断 OFF";
            noticeUntil=now+1200;
            return Sound::Button;
        }
        if (nav.level==Level::Menu && a==Action::Center &&
            (nav.category<3 || clockScrollTarget(nav.page[3]))) {
            bool& scroll=nav.category<3 ? modeScroll : clockScroll;
            scroll=!scroll;
            notice=scroll?"自動 ON":"自動 OFF";
            noticeUntil=now+1200;
            return Sound::Button;
        }
        if (nav.level!=Level::Screen) return Sound::None;
        const int p=nav.page[nav.category];
        if (nav.category==3 && p==0) world.command(a);
        if (nav.category==3 && p==4) intervalKey(pomo,false,a,now);
        if (nav.category==3 && p==5) {
            const bool silencing=timer.left(now)<=0 && (a==Action::Center || a==Action::HoldCenter);
            timer.command(a,now);
            if (silencing) { alarmActive=false; return Sound::Silence; }
        }
        if (nav.category==3 && p==6) {
            if (a==Action::Center) stopwatch.toggle(now);
            if (a==Action::HoldCenter) stopwatch.reset();
        }
        bool browse = a==Action::Next || a==Action::Previous;
        if (p==7 || nav.category!=3 || p==2 || p==3)
            browse = browse || a==Action::Plus || a==Action::Minus || a==Action::Center;
        if (browse) {
            size_t count=itemCount();
            const bool back=a==Action::Previous || a==Action::Minus;
            selection=(selection%count+(back?count-1:1))%count;
            entered=now;
        }
        return a==Action::Previous || a==Action::Next ? Sound::Rotate : Sound::Button;
    }
    size_t itemCount() const {
        int c=nav.category,p=nav.page[c];
        if (p==7) return 2;
        if (c<3 && p==6 && feed.pages[c][p].empty()) return 2;
        if (c==3 && p==2) return 3+calendarHolidays(checkedAt).size();
        if (c==3 && p==3) return std::max<size_t>(1,weatherRowCount());
        if (c==3 && p==Navigation::japaneseClockPage) return 1;
        if (c==1 || c==2) {
            if (p==0 || p==1) return std::max<size_t>(1,scheduleRows(c,p,checkedAt).size());
        }
        return std::max<size_t>(1,feed.pages[c][p].size());
    }
    void leaveDisabledMode(Millis now) {
        if (nav.categoryEnabled(nav.category)) return;
        nav.category=nav.nextEnabledDeveloper();
        if (nav.category<3) nav.page[nav.category]=0;
        selection=0;
        entered=now;
    }
    bool scrollsModes(Millis now) const {
        return modeScroll && nav.category<3 && nav.categoryEnabled(nav.category) && nav.level==Level::Screen && !nav.busy &&
            !alarmActive && !popupActive && now>=noticeUntil;
    }
    bool rotateClockPage(Millis now,bool entryFinished=false) {
        const int current=nav.page[3];
        const int start=clockScrollPageIndex(current);
        const unsigned targets=effectiveClockScrollTargets();
        if (!clockScroll || !targets || start<0 || targets==clockScrollPages[start].target ||
            nav.category!=3 || nav.level!=Level::Screen || nav.busy || alarmActive ||
            popupActive || now<noticeUntil) {
            clockScrollAt=-1;
            return false;
        }
        if (clockScrollAt<0) clockScrollAt=now+modeScrollInterval;
        if (now<clockScrollAt || (current==2 && !entryFinished)) return false;
        if (current==3) {
            const auto rows=weatherRowCount();
            if (rows && (!entryFinished || selection%rows!=rows-1)) return false;
        }
        for (int step=1;step<clockScrollPageCount;++step) {
            const auto next=clockScrollPages[(start+step)%clockScrollPageCount];
            if (!(targets & next.target)) continue;
            nav.page[3]=next.page;
            selection=0;
            entered=now;
            clockScrollAt=now+modeScrollInterval;
            return true;
        }
        return false;
    }
    bool autoBrowse(Millis now) {
        if (scrollsModes(now)) {
            // Battery and IP are still available through the manual menu.
            const bool wraps=nav.page[nav.category]>=Navigation::pageCount-2;
            if (wraps && modeScrollAcross) nav.category=nav.nextEnabledDeveloper();
            int& page=nav.page[nav.category];
            page=wraps?0:page+1;
            selection=0;
            entered=now;
            return true;
        }
        if (nav.busy || nav.level!=Level::Screen || nav.category!=3 ||
            (nav.page[3]!=2 && nav.page[3]!=3) || itemCount()<2) return false;
        selection=(selection+1)%itemCount();
        entered=autoAt=now;
        return true;
    }

    std::vector<Row> scheduleRows(int c,int p,time_t utc) const {
        std::vector<Row> rows;
        std::set<std::string> seen;
        const auto& cached=feed.pages[c][p];
        const bool offline=int64_t(utc)-feed.generated>90;
        if (p==0) {
            for (const Row& r:dueHistory[c]) { rows.push_back(r); seen.insert(r.text); }
            for (const Row& r:cached)
                if ((rows.empty() || r.text!="通知なし") && seen.insert(r.text).second) rows.push_back(r);
        } else if (offline) {
            std::string prefix="schedule-"+std::to_string(c)+"-";
            for (const Notice& e:feed.events) {
                if (e.due<=utc || e.id.compare(0,prefix.size(),prefix)!=0 ||
                    !seen.insert(e.id.substr(0,e.id.rfind('-'))).second) continue;
                rows.push_back({feed.generated,dated(e.due)+" "+e.text,true});
            }
            if (rows.empty() && feed.generated) rows.push_back({feed.generated,"次は未取得",true});
        } else rows=cached;
        return rows;
    }

    static std::string dated(time_t epoch) {
        auto t=localFields(epoch); char buf[32];
        snprintf(buf,sizeof buf,"%02d/%02d %02d:%02d",t.tm_mon+1,t.tm_mday,t.tm_hour,t.tm_min);
        return buf;
    }

    const Elapsed& tickCounter() const {
        // Follow the visible counter first. Background counters share one audible beat.
        if (nav.busy && busy.elapsed.running) return busy.elapsed;
        if (!nav.busy && nav.level==Level::Screen && nav.category==3) {
            if (nav.page[3]==4 && pomo.elapsed.running) return pomo.elapsed;
            if (nav.page[3]==6 && stopwatch.running) return stopwatch;
        }
        if (timer.elapsed.running) return timer.elapsed;
        if (busy.elapsed.running) return busy.elapsed;
        if (stopwatch.running) return stopwatch;
        return pomo.elapsed;
    }

    Sound advance(Millis now,time_t utc,bool allowPopup=true) {
        Sound cue=Sound::None;
        const int clockPage=nav.page[3];
        const bool onDial=!nav.busy && nav.category==3 && nav.level==Level::Screen &&
            (clockPage<=1 || (clockScroll && (effectiveClockScrollTargets() & clockScrollTarget(clockPage))));
        const bool otherJstChime=nav.busy || (nav.category<3 && nav.level==Level::Screen);
        const int offset=onDial && clockPage==0 ? world.offset() :
            (onDial || otherJstChime ? 540 : noChimeOffset);
        const int64_t delta=int64_t(utc)-lastSecond;
        if (!onDial) {
            const Elapsed& counter=tickCounter();
            if (counter.crossedSecond(lastAdvance,now)) {
                if (&counter==&stopwatch) cue=Sound::StopwatchTick;
                else if ((&counter==&busy.elapsed && busy.resting(now)) ||
                         (&counter==&pomo.elapsed && pomo.resting(now))) cue=Sound::RestTick;
                else cue=Sound::Tick;
            }
        }
        if (offset!=noChimeOffset && usableEpoch(utc) && delta>0 && delta<=3) {
            auto t=localFields(utc,offset);
            if (offset==lastChimeOffset && t.tm_sec<delta && t.tm_min==0) {
                const int64_t boundary=int64_t(utc)-t.tm_sec;
                if (boundary!=lastHourBoundary) {
                    lastHourBoundary=boundary;
                    if (volume || t.tm_hour%12==0) cue=hourSound(t.tm_hour);
                }
            } else if (onDial && wasOnDial && delta==1) cue=t.tm_sec ? Sound::Tick : Sound::Minute;
        }
        lastChimeOffset=offset;
        wasOnDial=onDial;
        lastAdvance=now;
        lastSecond=utc;
        Interval* cycles[]={&pomo,&busy};
        // Evaluate Pomodoro last so its melody wins if both intervals cross together.
        for (int i=1;i>=0;--i) {
            bool rest=cycles[i]->resting(now);
            if (rest!=wasRest[i] && cycles[i]->elapsed.running) {
                if (i==0) cue=rest ? Sound::PomodoroRest : Sound::PomodoroResume;
                else cue=rest ? Sound::Rest : Sound::Resume;
            }
            wasRest[i]=rest;
        }
        if (timer.elapsed.running && timer.left(now)<=0) {
            cue=!alarmActive ? Sound::TimerExpired : now-lastAlarm>=2000 ? Sound::Alarm : Sound::None;
            if (cue!=Sound::None) lastAlarm=now;
            alarmActive=true;
        } else alarmActive=false;

        if (checkedAt!=utc) for (const Notice& e: feed.events) {
            if (e.due>utc || int64_t(utc)-e.due>60 || !handled.insert(e.id).second) continue;
            order.push_back(e.id);
            if (order.size()>256) { handled.erase(order.front()); order.pop_front(); }
            for (int c=1;c<=2;++c) if (e.id.compare(0,11,"schedule-"+std::to_string(c)+"-")==0) {
                dueHistory[c].push_front({e.due,dated(e.due)+" "+e.text+" 予定",false});
                if (dueHistory[c].size()>32) dueHistory[c].pop_back();
            }
            static const struct { const char* prefix; const char* title; int service,page; } kinds[]={
                {"issue-open-","Issue起票",0,3}, {"pr-open-","PR作成",0,0},
                {"pr-close-","PR終了",0,0}, {"action-fail-","GitHub Action失敗",0,2},
                {"claude-input-","Claude入力依頼",1,3}, {"codex-input-","Codex入力依頼",2,3},
                {"dot-new-","GPT dot新着通知",-1,-1}
            };
            for (const auto& kind:kinds) if (e.id.find(kind.prefix)==0) {
                if (pending.size()<128)
                    pending.push_back({kind.title+(e.text.empty()?std::string():" "+e.text),kind.service,kind.page});
                break;
            }
        }
        checkedAt=utc;
        if (!popupActive && now>=noticeUntil && mayShowPopup(cue,allowPopup))
            cue=preferSound(cue,nextPopup());
        return cue;
    }

    bool mayShowPopup(Sound cue,bool playerAvailable) const {
        return playerAvailable && !alarmActive && soundAsset(cue).priority<SoundPriority::Hourly;
    }

    Sound nextPopup(bool allowed=true) {
        popupActive=allowed && !pending.empty() && !alarmActive;
        if (popupActive) {
            const auto& popup=pending.front();
            notice=popup.text; noticeService=popup.service; noticePage=popup.page;
            pending.pop_front();
            return Sound::Notification;
        }
        return Sound::None;
    }
};
}
