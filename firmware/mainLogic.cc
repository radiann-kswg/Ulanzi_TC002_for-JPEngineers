// FlyThings includes this file from its generated mainActivity translation unit.
#include "tc/screen.h"
#include "tc/time_sync.h"
#include "tc/fonts.h"
#include "pages/PageBase.h"
#include "managers/AudioManager.h"
#include "managers/McuManager.h"
#include "manager/ConfigManager.h"
#include "os/SystemProperties.h"
#ifdef TC002_STOCK_RECOVERY
#include "os/UpgradeMonitor.h"
#endif
#include "base/wifi.h"
#include <arpa/inet.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <mutex>
#include <sstream>
#include <iomanip>
#include <thread>

namespace {
using namespace tc;
Clock app;
Input keys;
std::mutex inputLock;
std::deque<std::pair<Action,Millis>> actions;
struct Led : PageBase {
    void onEnter() override {}
    void onExit() override {}
    void draw() override {}
    void send(const Frame& f) { sendLedData(f.pixels); }
} panel;
std::vector<uint8_t> previous;
Millis lastRead=-10000;
ino_t feedInode=0;
const char* saved="/data/tc002-dev.prefs";
std::thread wifiStartup;
std::mutex syncLock;
std::condition_variable syncWake;
bool stopSync = false;
std::string savedValues;
Millis nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
void keyEvent(int code,int status) {
    std::lock_guard<std::mutex> lock(inputLock);
    Millis now=nowMs();
    Action action=Action::None;
    switch(code) {
    case E_KEYCODE_CLOCKWISE: action=keys.rotate(true); break;
    case E_KEYCODE_ANTI_CLOCKWISE: action=keys.rotate(false); break;
    case E_KEYCODE_KNOB_BUTTON: action=keys.edge(Key::Knob,status!=0,now); break;
    case E_KEYCODE_MIDDLE_BUTTON: action=keys.edge(Key::Center,status!=0,now); break;
    case E_KEYCODE_LEFT_BUTTON: action=keys.edge(Key::Minus,status!=0,now); break;
    case E_KEYCODE_RIGHT_BUTTON: action=keys.edge(Key::Plus,status!=0,now); break;
    }
    if (action!=Action::None && actions.size()<64) actions.emplace_back(action,now);
}
std::string preferences() {
    std::ostringstream s;
    // Keep the original four-target field valid when rolling back to older firmware.
    s<<app.world.base<<' '<<app.world.summer<<' '<<app.volume<<' '<<app.timer.minutes<<' '
     <<app.pomo.focus<<' '<<app.pomo.rest<<' '<<app.busy.focus<<' '<<app.busy.rest<<' '
     <<app.feed.hasLocation<<' '<<std::setprecision(10)<<app.feed.latitude<<' '<<app.feed.longitude<<' '
     <<static_cast<int>(app.weekdayColoring)<<' '<<app.modeScroll<<' '
     <<app.modeScrollAcross<<' '<<app.nav.enabledModes<<' '
     <<app.clockScroll<<' '<<(app.clockScrollTargets & (japaneseClockScrollTarget-1))<<' '
     <<app.feed.display.flags()<<' '<<bool(app.clockScrollTargets & japaneseClockScrollTarget);
    return s.str();
}
void loadPreferences() {
    int zone,volume,minutes,pf,pr,bf,br;
    bool dst,has; double lat,lon;
    std::ifstream in(saved);
    if (in>>zone>>dst>>volume>>minutes>>pf>>pr>>bf>>br>>has>>lat>>lon) {
        app.world.base=clamp(zone,-720,840); app.world.summer=dst;
        app.volume=clamp(volume,0,6); app.timer.minutes=clamp(minutes,1,1440);
        app.pomo.focus=pomoFocusMinutes(pf); app.pomo.rest=clamp(pr,1,60);
        app.busy.focus=clamp(bf,1,60); app.busy.rest=clamp(br,1,60);
        app.feed.hasLocation=has && std::abs(lat)<=90 && std::abs(lon)<=180;
        app.feed.latitude=lat; app.feed.longitude=lon;
        int coloring;
        if (in>>coloring && coloring>=0 && coloring<=4)
            app.weekdayColoring=static_cast<WeekdayColoring>(coloring);
        int modeScroll;
        if (in>>modeScroll) app.modeScroll=modeScroll==1;
        int across,modes;
        if (in>>across) app.modeScrollAcross=across==1;
        if (in>>modes && modes>=0 && modes<=7) app.nav.enabledModes=modes;
        int clockScroll,clockTargets;
        if (in>>clockScroll) app.clockScroll=clockScroll==1;
        if (in>>clockTargets && clockTargets>=0 && unsigned(clockTargets)<japaneseClockScrollTarget)
            app.clockScrollTargets=clockTargets;
        int display;
        if (in>>display) app.feed.display.readFlags(display);
        int japaneseTarget;
        if (in>>japaneseTarget && japaneseTarget==1) app.clockScrollTargets|=japaneseClockScrollTarget;
    }
    savedValues=preferences();
}
bool saveIfChanged() {
    auto value=preferences();
    if (value==savedValues) return true;
    std::string temp=std::string(saved)+".new";
    std::ofstream out(temp); out<<value<<"\n"; out.close();
    if (!out || rename(temp.c_str(),saved)!=0) return false;
    savedValues=std::move(value);
    return true;
}
void pollModeScrollRequest(Millis now) {
    const char* request="/tmp/tc002-mode-scroll.request";
    const char* claimed="/tmp/tc002-mode-scroll.claimed";
    if (rename(request,claimed)!=0) return;
    std::ifstream in(claimed);
    unlink(claimed);
    std::string id;
    int pid,operation;
    if (!(in>>std::setw(33)>>id>>pid>>operation) || id.size()!=32 ||
        id.find_first_not_of("0123456789abcdef")!=std::string::npos) return;
    // Legacy clients read/write the master switch. New clients can address one preference at a time.
    const bool legacy=operation>=-1 && operation<=1;
    const bool clockRequest=operation==-3 || (operation>=7 && operation<=12);
    const bool query=operation>=-3 && operation<=-1;
    if (query ? pid!=0 : pid!=getpid()) return;
    int value=0;
    if (!legacy && !query && (operation<3 || operation>12 || !(in>>value) || (value!=0 && value!=1))) return;
    // Studio advertises the weather and Japanese clock extensions in order. Older clients still see their masks.
    std::string capability;
    const bool extendedClock=clockRequest && (in>>capability) && capability=="4";
    const bool japaneseResponse=extendedClock && (in>>capability) && capability=="5";
    if (operation==12 && !japaneseResponse) return;
    const bool previousScroll=app.modeScroll,previousAcross=app.modeScrollAcross;
    const unsigned previousModes=app.nav.enabledModes;
    const bool previousClockScroll=app.clockScroll;
    const unsigned previousClockTargets=app.clockScrollTargets;
    if (!query) {
        if (legacy) app.modeScroll=operation==1;
        else if (operation==3) app.modeScrollAcross=value==1;
        else if (operation<=6) {
            const unsigned bit=1u<<(operation-4);
            app.nav.enabledModes=value ? previousModes|bit : previousModes&~bit;
        } else if (operation==7) app.clockScroll=value==1;
        else {
            const unsigned bit=1u<<(operation-8);
            app.clockScrollTargets=value ? previousClockTargets|bit : previousClockTargets&~bit;
        }
    }
    int status=0;
    if (!saveIfChanged()) {
        app.modeScroll=previousScroll;
        app.modeScrollAcross=previousAcross;
        app.nav.enabledModes=previousModes;
        app.clockScroll=previousClockScroll;
        app.clockScrollTargets=previousClockTargets;
        status=2;
    } else {
        if (app.nav.enabledModes!=previousModes) app.leaveDisabledMode(now);
        if (app.clockScroll!=previousClockScroll || app.clockScrollTargets!=previousClockTargets)
            app.clockScrollAt=-1;
    }
    const char* temp="/tmp/tc002-mode-scroll.response.new";
    std::ofstream reply(temp);
    reply<<id<<' '<<getpid()<<' ';
    if (legacy) reply<<(status ? status : int(app.modeScroll));
    else if (clockRequest) {
        const unsigned available=japaneseResponse ? allClockScrollTargets :
            (extendedClock || operation==11 ? japaneseClockScrollTarget-1 : defaultClockScrollTargets);
        reply<<status<<' '<<app.clockScroll<<' '<<(app.clockScrollTargets & available);
        if (japaneseResponse) reply<<" 5";
    }
    else reply<<status<<' '<<app.modeScroll<<' '<<app.modeScrollAcross<<' '<<app.nav.enabledModes;
    reply<<'\n'; reply.close();
    if (reply) rename(temp,"/tmp/tc002-mode-scroll.response");
}
std::string deviceIp() {
    int fd=socket(AF_INET,SOCK_DGRAM,0);
    if (fd<0) return {};
    ifreq req{}; snprintf(req.ifr_name,sizeof req.ifr_name,"wlan0");
    std::string result;
    if (ioctl(fd,SIOCGIFADDR,&req)==0)
        result=inet_ntoa(reinterpret_cast<sockaddr_in*>(&req.ifr_addr)->sin_addr);
    close(fd); return result;
}
void pollHardware(Millis now) {
    if (now-lastRead<1000) return;
    lastRead=now;
    pollModeScrollRequest(now);
    const char* path="/tmp/tc002-dev.feed";
    struct stat st{};
    if (stat(path,&st)==0 && st.st_size>0 && st.st_size<=262144 && feedInode!=st.st_ino) {
        std::ifstream in(path);
        const auto display=app.feed.display;
        if (readFeed(in,app.feed)) {
            feedInode=st.st_ino;
            // /tmp is cleared on reboot. The incoming snapshot provides UTC when NTP is unavailable.
            if (!usableEpoch(time(nullptr)) && usableEpoch(app.feed.generated)) {
                timespec utc{static_cast<time_t>(app.feed.generated), 0};
                clock_settime(CLOCK_REALTIME, &utc);
            }
            app.weekdayColoring=app.feed.weekday;
            if (app.feed.display.flags()!=display.flags()) app.displayOptionsChanged(now,display);
            saveIfChanged();
        }
    }
    static Millis nextBattery=0;
    if (now>=nextBattery) {
        app.ip=deviceIp();
        app.battery=McuManager::getInstance().queryBatteryPower().first;
        nextBattery=now+15000;
    }
}
base::MediaPlayer& effectPlayer() {
    static base::MediaPlayer player;
    return player;
}
Sound playing=Sound::None;
HourlyHold hourlyHold;
bool effectBusy() {
    return effectPlayer().isPlaying() || hourlyHold.holds(nowMs());
}
void sound(Sound cue) {
    if (cue==Sound::None) return;
    auto& player=effectPlayer();
    if (cue==Sound::Silence || !app.volume) {
        player.stop();
        hourlyHold.release();
        playing=Sound::None;
        return;
    }
    if (effectBusy() && !canInterrupt(playing,cue)) return;
    auto readable=[](const std::string& path) { return access(path.c_str(),R_OK)==0; };
    auto resource=[](const std::string& rel) { return CONFIGMANAGER->getResFilePath(rel.c_str()); };
    auto path=soundPath(cue,resource,readable);
    if (path.empty()) return;
    static const bool debug=readable("/tmp/EasyUI.cfg");
    bool hourly=soundAsset(cue).priority==SoundPriority::Hourly;
    const uint32_t play=hourlyHold.start(hourly,nowMs());
    if (debug)
        std::ofstream("/tmp/tc002-dev.cue")<<time(nullptr)<<" "<<path<<" 1\n";
    if (debug || hourly) {
        player.onError([path,hourly,play](int code,const std::string&){
            if (debug)
                std::ofstream("/tmp/tc002-dev.audio")<<time(nullptr)<<" error "<<code<<" "<<path<<"\n";
            if (hourly) hourlyHold.ended(play,nowMs());
        });
        player.onCompletion([path,hourly,play]{
            if (debug)
                std::ofstream("/tmp/tc002-dev.audio")<<time(nullptr)<<" completed "<<path<<"\n";
            if (hourly) hourlyHold.ended(play,nowMs());
        });
    }
    int result=player.play(path);
    if (result!=0) hourlyHold.release();
    playing=result==0 ? cue : Sound::None;
    if (result!=0 && debug)
        std::ofstream("/tmp/tc002-dev.audio")<<time(nullptr)<<" play "<<result<<" "<<path<<"\n";
}
void update() {
    Millis now=nowMs(); time_t utc=time(nullptr);
    std::deque<std::pair<Action,Millis>> batch;
    { std::lock_guard<std::mutex> lock(inputLock); actions.swap(batch); }
    Sound button=Sound::None;
    for (const auto& event: batch) {
        button=preferSound(button,app.command(event.first,event.second));
        if (event.first==Action::Quieter || event.first==Action::Louder)
            awtrix::AudioManager::getInstance().setVolume(app.volume);
    }
    if (!batch.empty()) saveIfChanged();
    pollHardware(now);
    const bool allowPopup=canInterrupt(playing,Sound::Notification) || !effectBusy();
    auto cue=app.advance(now,utc,allowPopup);
    if (!app.alarmActive) cue=preferSound(cue,button);
    app.rotateClockPage(now,app.nav.page[3]==2 && !usableEpoch(utc));
    Layout view=screen(app,now,utc);
    static Layout last;
    static Millis animationTime=0,entered=-1,redrawAt=0,modeScrollAt=0;
    static int nextStep=0,advanceAfter=0;
    bool same=!previous.empty() && entered==app.entered && view.main==last.main && view.sub==last.sub &&
        view.service==last.service && view.servicePage==last.servicePage && view.menu==last.menu &&
        view.menuCount==last.menuCount && view.japaneseClock==last.japaneseClock &&
        view.popup==last.popup && view.modeScroll==last.modeScroll &&
        view.stampLine==last.stampLine && view.gauge==last.gauge && view.weekday==last.weekday &&
        view.weekdayStyle==last.weekdayStyle &&
        view.calendarHoliday==last.calendarHoliday && view.calendarDayOffset==last.calendarDayOffset &&
        view.color==last.color && view.compact==last.compact && view.icon==last.icon &&
        view.ready==last.ready && view.paused==last.paused && view.weatherKind==last.weatherKind &&
        view.automatic==last.automatic && view.calendarPanel==last.calendarPanel &&
        view.moonPhaseDegrees==last.moonPhaseDegrees;
    if (same && now<redrawAt) { sound(cue); return; }
    // Present every movement step even if a hardware call delayed this UI tick.
    animationTime=same?animationTime+nextStep:0;
    if (same && advanceAfter && animationTime>=advanceAfter && (!view.modeScroll || now>=modeScrollAt)) {
        if (view.popup) {
            cue=preferSound(cue,app.nextPopup(app.mayShowPopup(cue,allowPopup)));
            view=screen(app,now,utc);
        } else if (((view.calendarPanel>=0 || !view.weatherKind.empty()) && app.rotateClockPage(now,true)) ||
                   app.autoBrowse(now)) {
            view=screen(app,now,utc);
        }
        animationTime=0;
    }
    // Feed refreshes can restart the text animation without resetting the page's dwell time.
    if (view.modeScroll && (!last.modeScroll || entered!=app.entered)) modeScrollAt=now+modeScrollInterval;
    Frame frame=paint(view,denki,nega,maru,animationTime);
    nextStep=frame.refreshAfter;
    advanceAfter=frame.advanceAfter;
    if (advanceAfter) {
        Millis delay=advanceAfter-animationTime;
        if (view.modeScroll) delay=std::max(delay,modeScrollAt-now);
        nextStep=std::min(nextStep,int(delay));
    }
    redrawAt=now+nextStep;
    last=std::move(view); entered=app.entered;
    if (frame.pixels!=previous) {
        panel.send(frame);
        previous.swap(frame.pixels);
    }
    sound(cue);
}
}
static S_ACTIVITY_TIMEER REGISTER_ACTIVITY_TIMER_TAB[]={{1,50}};
static void onUI_init() {
    SystemProperties::setString("sys.zkapp.state","running");
    auto& mcu=McuManager::getInstance();
    mcu.initialize(new PixelMcuProto::McuParse("/dev/ttyS1",1500000));
    std::string version; mcu.queryMcuVersion(version);
    bool debug=access("/tmp/EasyUI.cfg",R_OK)==0;
    if (debug) saved="/tmp/tc002-dev.prefs";
    loadPreferences();
    awtrix::AudioManager::getInstance().setVolume(app.volume);
    app.entered=nowMs(); previous.clear();
    KeyManager::getInstance().addKeyEventCallback(keyEvent);
    KeyManager::getInstance().start();
    update();
    if (!wifiStartup.joinable()) {
        stopSync=false;
        wifiStartup=std::thread([]{
            if (deviceIp().empty()) base::wifiOnAndWait(10);
            std::unique_lock<std::mutex> lock(syncLock);
            while (!stopSync) {
                lock.unlock();
                bool connected=!deviceIp().empty();
                bool synced=connected && syncNetworkTime();
                lock.lock();
                auto delay=std::chrono::seconds(connected ? (synced ? 21600 : 60) : 1);
                syncWake.wait_for(lock, delay, []{return stopSync;});
            }
        });
    }
    if (debug) { std::ofstream ready("/tmp/tc002-dev.ready"); ready<<getpid()<<"\n"; }
    LOGI_TRACE("TC002Dev ready (MCU %s)",version.c_str());
}
static void onUI_intent(const Intent*) {}
static void onUI_show() {}
static void onUI_hide() {}
static void onUI_quit() {
    KeyManager::getInstance().removeKeyEventCallback(keyEvent);
    KeyManager::getInstance().stop();
    {
        std::lock_guard<std::mutex> lock(syncLock);
        stopSync=true;
    }
    syncWake.notify_all();
    if (wifiStartup.joinable()) wifiStartup.join();
}
static void onProtocolDataUpdate(const SProtocolData&) {}
static bool onUI_Timer(int) {
#ifdef TC002_STOCK_RECOVERY
    // This loader is built separately and started with the volatile FlyThings config.
    const char* dir="/mnt/extsd/tc002-stock-restore";
    if (access("/tmp/EasyUI.cfg",R_OK)==0 &&
        rename("/mnt/extsd/tc002-stock-restore/armed","/mnt/extsd/tc002-stock-restore/received")==0) {
        const bool accepted=UpgradeMonitor::getInstance()->checkUpgradeFile(dir);
        std::ofstream("/mnt/extsd/tc002-stock-restore/result")<<(accepted?"accepted":"rejected");
    }
#endif
    update();
    return true;
}
static bool onmainActivityTouchEvent(const MotionEvent&) { return false; }
