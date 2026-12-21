#pragma once

// One coordinate space shared by Win32 input, the window, and --ui-shot.
// The virtual height is 768. Only the library changes columns on resize.
struct HomeRect {
    int x, y, w, h;
    bool Has(int u, int v) const { return u >= x && u < x + w && v >= y && v < y + h; }
};
enum HomeAction {
    HomeNone, HomeSearch, HomeClear, HomeArt, HomeSettings,
    HomePlay, HomeStar, HomeTags, HomeSecond,
    HomeRecent, HomeFavorites, HomeAll, HomeCore, HomeSort, HomeScan,
    HomePrev, HomeNext, HomeReset, HomeClose, HomeMore, HomeGroup = 20,
    HomeOption = 23, HomeTag = 32, HomeAdd = 48, HomeCard = 64
};

struct HomeLayout {
    int width, left, right, columns, stride;
    bool compact;
    static constexpr int lines = 6, maxCards = 4 * lines;
    static constexpr int gap = 10;
    static constexpr int first = 324;
    explicit HomeLayout(int w) : width(w), left(w > 1576 ? (w - 1520) / 2 : w >= 850 ? 28 : 16),
        right(w - left), columns(w >= 1380 ? 4 : w >= 948 ? 3 : w >= 648 ? 2 : 1),
        stride((right - left + gap) / columns), compact(w < 690) {}
    static int Width(int cw, int ch) {
        const int w = ch > 0 ? (int)((long long)cw * 768 / ch) : 512;
        return w < 448 ? 448 : w;
    }
    int Capacity() const { return columns * lines; }
    int PageStart(int selected) const { return selected < 0 ? 0 : selected / Capacity() * Capacity(); }
    static constexpr int settingRows = 9;
    HomeRect Panel() const {
        const int w = width >= 620 ? 566 : width-40;
        return {(width-w)/2,67,w,634};
    }
    HomeRect SettingBox(int id) const {
        const HomeRect b = Panel();
        if (id == HomeClose) return {b.x+b.w-55,b.y+15,34,34};
        if (id == HomeMore) return {b.x+19,b.y+b.h-56,128,36};
        if (id >= HomeGroup && id < HomeGroup+3)
            return {b.x+20+(id-HomeGroup)*((b.w-40)/3),b.y+64,(b.w-40)/3,36};
        if (id >= HomeOption && id < HomeOption+settingRows)
            return {b.x+18,b.y+119+(id-HomeOption)*48,b.w-36,46};
        return {0,0,0,0};
    }
    int SettingHit(int x, int y) const {
        if (!Panel().Has(x,y) || SettingBox(HomeClose).Has(x,y)) return HomeClose;
        if (SettingBox(HomeMore).Has(x,y)) return HomeMore;
        for (int i=0; i<3; ++i) if (SettingBox(HomeGroup+i).Has(x,y)) return HomeGroup+i;
        for (int i=0; i<settingRows; ++i) if (SettingBox(HomeOption+i).Has(x,y)) return HomeOption+i;
        return HomeNone;
    }
    HomeRect Hero() const { return {left, 70, right - left, 188}; }
    HomeRect Dialog() const { return {(width - 372) / 2, 162, 372, 444}; }
    HomeRect Card(int slot) const {
        const int col = slot % columns, x = left + col * stride;
        return {x, first + (slot / columns) * 66, col == columns - 1 ? right - x : stride - gap, 57};
    }
    HomeRect Box(int id) const {
        const int a = compact ? 78 : 126;
        const int searchRight = right - a - 60;
        const int searchStart = left + (compact ? 127 : 166);
        const int q = searchRight - searchStart > 294 ? searchRight - 294 : searchStart;
        const int heroX = left + (compact ? 19 : 30);
        const int f = compact ? 36 : 114;
        const int tab = compact ? 74 : 108;
        const HomeRect d = Dialog();
        switch (id) {
        case HomeSearch: return {q, 17, searchRight - q, 36};
        case HomeClear: return {searchRight - 32, 19, 29, 32};
        case HomeArt: return {right - 47 - a, 17, a, 36};
        case HomeSettings: return {right - 36, 17, 36, 36};
        case HomePlay: return {heroX, 193, 132, 40};
        case HomeStar: case HomeTags: case HomeSecond:
            return {heroX + 142 + (id - HomeStar) * 49, 193, 40, 40};
        case HomeAll: return {left, 271, tab, 40};
        case HomeRecent: return {left + tab, 271, tab, 40};
        case HomeFavorites: return {left + tab * 2, 271, tab, 40};
        case HomeAdd: {
            const int span = width >= 810 ? 114 : 36;
            return {right - 60 - 2*f - span, 274, span, 34};
        }
        case HomeCore: return {right - 52 - 2 * f, 274, f, 34};
        case HomeSort: return {right - 44 - f, 274, f, 34};
        case HomeScan: return {right - 36, 274, 36, 34};
        case HomePrev: return {right - 124, 732, 30, 28};
        case HomeNext: return {right - 30, 732, 30, 28};
        case HomeReset: return {width / 2 - 76, 539, 152, 38};
        case HomeClose: return {d.x + d.w - 46, d.y + 12, 32, 32};
        default:
            if (id >= HomeCard) return Card(id - HomeCard);
            if (id >= HomeTag) return {d.x + 16, d.y + 68 + (id - HomeTag) * 34, d.w - 32, 32};
            return {0, 0, 0, 0};
        }
    }
    HomeRect EditBox() const {
        const HomeRect b = Box(HomeSearch);
        return {b.x + 34, b.y + 7, b.w - 66, 22};
    }
    int Hit(int x, int y, int shown, bool query, bool pages, int tags) const {
        if (tags >= 0) {
            for (int i = 0; i < tags; ++i) if (Box(HomeTag + i).Has(x, y)) return HomeTag + i;
            return !Dialog().Has(x, y) || Box(HomeClose).Has(x, y) ? HomeClose : HomeNone;
        }
        if (Box(HomeAdd).Has(x,y)) return HomeAdd;
        if (query && Box(HomeClear).Has(x, y)) return HomeClear;
        for (int i = HomeSearch; i <= HomeReset; ++i) {
            if (i == HomeClear || (i >= HomePlay && i <= HomeSecond && !shown) ||
                ((i == HomePrev || i == HomeNext) && !pages) || (i == HomeReset && shown)) continue;
            if (Box(i).Has(x, y)) return i;
        }
        for (int i = 0; i < shown && i < Capacity(); ++i)
            if (Card(i).Has(x, y)) return HomeCard + i;
        return HomeNone;
    }
};
