#pragma once
// A mod's place among the procedures on the game's window, and one settings window at a time.
//
// Several mods put a procedure in front of the game's window while their menu is open. One that closed while another
// was in front of it cannot leave: it stays in the chain and passes messages on. If it then forgets that and hooks the
// window again when its menu reopens, the chain leads round in a circle and the first message runs the stack out: the
// game was gone (Air Time, Radiance and Deshrouded opened by turns, 2026-12-25). So:
//   - a mod remembers its place until it is really out, and never joins twice;
//   - another mod may drop it by putting back an older procedure: a question sent down the chain tells;
//   - a circle made by another mod's older version is cut here, and the message goes to the game's own procedure.
#include <windows.h>
#include <atomic>
#include <cstdint>

namespace greeneye {

class WindowChain {
public:
    explicit WindowChain(WNDPROC mine) : mine_(mine) {}

    // The window whose messages come through here, or null.
    HWND Window() const { return window_; }
    WNDPROC Next() const { return next_.load(std::memory_order_acquire); }

    // In front of what is there now, unless messages already come through here.
    bool Join(HWND window) {
        if (!window || !IsWindow(window)) return false;
        if (window_ == window) {
            if (Front(window) == mine_ || Asked(window) != Answer::No) return true;
        } else if (window_) {
            if (!Leave()) return false; // (still behind another mod on the old window)
        }
        return Hook(window);
    }

    // While the messages are needed, once a frame: back in when another mod dropped us. True: it was put back.
    bool Keep() {
        if (!window_ || Front(window_) == mine_) return false;
        if (Front(window_) == Class(window_)) return Hook(window_); // (nobody is in front of the game's own)
        const ULONGLONG now = GetTickCount64();
        if (now < askAt_) return false;
        askAt_ = now + 1000;
        return Asked(window_) == Answer::No && Hook(window_);
    }

    // Out, when nothing is in front of us. False: it stays and passes messages on; try again later.
    bool Leave() {
        if (!window_) return true;
        if (IsWindow(window_)) {
            if (Front(window_) != mine_) return false;
            SetWindowLongPtrW(window_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(Next()));
        }
        window_ = nullptr;
        return true;
    }

    // The mod's window procedure is `return chain.Handle(..., &Messages)`; Messages passes on with Next().
    LRESULT Handle(HWND window, UINT message, WPARAM wp, LPARAM lp, WNDPROC messages) {
        if (message == Question() && wp == reinterpret_cast<WPARAM>(this)) return kHere;
        for (const Pass* p = passes_; p; p = p->outer)
            if (p->chain == this && p->window == window && p->message == message && p->wp == wp && p->lp == lp) {
                ++circles;
                const WNDPROC game = Class(window);
                return game && game != mine_ ? CallWindowProcW(game, window, message, wp, lp) : DefWindowProcW(window, message, wp, lp);
            }
        Pass pass(this, window, message, wp, lp);
        return messages(window, message, wp, lp);
    }

    std::atomic<unsigned> circles{0}; // messages that came round again

private:
    enum class Answer { Yes, No, Unknown };
    static constexpr LRESULT kHere = 0x47524e45;
    struct Pass {
        const WindowChain* chain;
        HWND window;
        UINT message;
        WPARAM wp;
        LPARAM lp;
        const Pass* outer;
        Pass(const WindowChain* c, HWND w, UINT m, WPARAM a, LPARAM b) : chain(c), window(w), message(m), wp(a), lp(b), outer(passes_) { passes_ = this; }
        ~Pass() { passes_ = outer; }
        Pass(const Pass&) = delete;
        Pass& operator=(const Pass&) = delete;
    };
    static inline thread_local const Pass* passes_ = nullptr;

    static UINT Question() {
        static const UINT message = RegisterWindowMessageW(L"Greeneye.WindowChain.Here");
        return message;
    }
    static WNDPROC Front(HWND window) { return reinterpret_cast<WNDPROC>(GetWindowLongPtrW(window, GWLP_WNDPROC)); }
    static WNDPROC Class(HWND window) { return reinterpret_cast<WNDPROC>(GetClassLongPtrW(window, GCLP_WNDPROC)); }
    // (a short wait: the menu runs on another thread than the window, which may be busy; then nothing is changed)
    Answer Asked(HWND window) {
        DWORD_PTR answer = 0;
        if (!SendMessageTimeoutW(window, Question(), reinterpret_cast<WPARAM>(this), 0, SMTO_ABORTIFHUNG, 30, &answer)) return Answer::Unknown;
        return answer == DWORD_PTR(kHere) ? Answer::Yes : Answer::No;
    }
    bool Hook(HWND window) {
        const WNDPROC front = Front(window);
        if (!front) return false;
        if (front != mine_) {
            next_.store(front, std::memory_order_release);
            SetLastError(0);
            if (!SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(mine_)) && GetLastError()) return false;
        }
        window_ = window;
        return true;
    }

    const WNDPROC mine_;
    std::atomic<WNDPROC> next_{nullptr};
    HWND window_ = nullptr;
    ULONGLONG askAt_ = 0;
};

// One mod's settings window at a time: opening one is marked on the game's window, and an open one that sees another
// mark than its own closes. The Worst Map Mod reads and writes the same two marks for its own Settings.
class OneMenu {
public:
    void Opened(HWND window) {
        window_ = window;
        if (!window) return;
        // (never the same for two mods that open in the same tick: the address tells them apart)
        const uintptr_t who = (reinterpret_cast<uintptr_t>(this) >> 3) * 0x9e3779b97f4a7c15ull >> 49;
        mine_ = uintptr_t(GetTickCount64()) << 16 | who << 1 | 1;
        map_ = Mark(kMap);
        SetPropW(window, kOpened, reinterpret_cast<HANDLE>(mine_));
    }
    bool OtherOpened() const { return window_ && (Mark(kOpened) != mine_ || Mark(kMap) != map_); }

private:
    static constexpr const wchar_t* kOpened = L"Greeneye.PanelOpenedAt";
    static constexpr const wchar_t* kMap = L"Greeneye.OtherSettingsOpened";
    uintptr_t Mark(const wchar_t* name) const { return reinterpret_cast<uintptr_t>(GetPropW(window_, name)); }
    HWND window_ = nullptr;
    uintptr_t mine_ = 0, map_ = 0;
};

} // namespace greeneye
