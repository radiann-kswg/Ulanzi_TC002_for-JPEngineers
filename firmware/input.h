#pragma once
#include <array>
#include <cstdint>

namespace tc {
enum class Key { Knob, Minus, Center, Plus };
enum class Action { None, Knob, HoldKnob, Minus, HoldMinus, Center, HoldCenter,
                    Plus, HoldPlus, Busy, Quieter, Louder, Previous, Next };

class Input {
    struct Button {
        bool down = false;
        bool consumed = false;
        int64_t since = 0;
    };
    std::array<Button, 4> buttons{};
public:
    Action rotate(bool clockwise) const {
        if (buttons[0].down) return Action::None;
        return clockwise ? Action::Next : Action::Previous;
    }
    Action edge(Key key, bool pressed, int64_t now) {
        const int i = static_cast<int>(key);
        Button& current = buttons[i];
        if (current.down == pressed) return Action::None;
        current.down = pressed;
        if (pressed) {
            current.since = now;
            current.consumed = false;
            if (buttons[0].down) {
                for (int side = 1; side <= 3; ++side) {
                    if (buttons[side].down && !buttons[side].consumed) {
                        buttons[0].consumed = buttons[side].consumed = true;
                        const Action chords[] = {Action::Quieter, Action::Busy, Action::Louder};
                        return chords[side-1];
                    }
                }
            }
            return Action::None;
        }
        if (current.consumed) return Action::None;
        const Action taps[] = {Action::Knob, Action::Minus, Action::Center, Action::Plus};
        const Action holds[] = {Action::HoldKnob, Action::HoldMinus, Action::HoldCenter, Action::HoldPlus};
        return now - current.since >= 650 ? holds[i] : taps[i];
    }
};

enum class Level { Category, Menu, Screen };
struct Navigation {
    static constexpr int pageCount = 8;
    static constexpr int japaneseClockPage = pageCount;
    Level level = Level::Screen;
    int category = 3;
    std::array<int,4> page{{0,0,0,1}};
    unsigned enabledModes = 7;
    bool busy = false;
    bool categoryEnabled(int mode) const {
        return mode==3 || (enabledModes & (1u<<mode));
    }
    int nextEnabledDeveloper() const {
        for (int offset=1;offset<=3;++offset) {
            const int mode=(category+offset)%3;
            if (categoryEnabled(mode)) return mode;
        }
        return 3;
    }
    int menuPageCount(bool showJapaneseClock) const {
        return pageCount+(category==3 && showJapaneseClock);
    }
    int menuPageIndex(bool showJapaneseClock) const {
        const int current=page[category];
        if (category!=3 || !showJapaneseClock) return current;
        if (current==japaneseClockPage) return 3;
        return current+(current>=3);
    }
    bool navigate(Action a,bool showJapaneseClock=false) {
        if (a == Action::Busy) { busy = !busy; return true; }
        if (busy) return false;
        if (a == Action::Knob) {
            level = level == Level::Menu ? Level::Category : Level::Menu;
            return true;
        }
        if (a == Action::HoldKnob && level == Level::Menu) { level = Level::Screen; return true; }
        if ((a == Action::Next || a == Action::Previous) && level != Level::Screen) {
            const int step=a==Action::Next?1:-1;
            if (level==Level::Category) {
                do {
                    category=(category+4+step)%4;
                } while (!categoryEnabled(category));
            } else {
                const int count=menuPageCount(showJapaneseClock);
                const int index=(menuPageIndex(showJapaneseClock)+count+step)%count;
                page[category]=index;
                if (category==3 && showJapaneseClock) {
                    if (index==3) page[category]=japaneseClockPage;
                    else if (index>3) page[category]=index-1;
                }
            }
            return true;
        }
        return false;
    }
};
}
