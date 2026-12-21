// Win32 library. Render directly into the client DIB at its physical resolution.
// No ROM access, downloaded assets or extra runtime dependencies.
#include "shell.h"
#include "i18n.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <objidl.h>
#include <gdiplus.h>

namespace {
using namespace Gdiplus;
using U = uint32_t;
constexpr U ice = 0xf4f8fc, muted = 0xa3b1c1, mint = 0x72e6c1;
constexpr U canvas = 0x10161f, card = 0x1c2633, raised = 0x273546;
constexpr U gold = 0xffcf69, dark = 0x0b2d2a;

Color ink(U rgb, int alpha = 255) { return Color((U(alpha) << 24) | rgb); }
const char* tr(const char* zh, const char* en) { return I18nLang() == LANG_EN ? en : zh; }

std::wstring wide(const std::string& str)
{
    if (str.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, str.data(), (int)str.size(), nullptr, 0);
    std::wstring out(size, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.data(), (int)str.size(), out.data(), size);
    return out;
}

struct EmbeddedPng {
    IStream* stream = nullptr;
    std::unique_ptr<Bitmap> image, scaled;
    // Keep only one level per resource. GDI+ high quality resampling of the
    // original 4x4 PNG for each card takes far longer than drawing the UI.
    Bitmap& AtWidth(int target) {
        target = (std::min)(target, (int)image->GetWidth());
        if (scaled && (int)scaled->GetWidth()==target) return *scaled;
        const int h = (std::max)(1, MulDiv(target, image->GetHeight(), image->GetWidth()));
        std::unique_ptr<Bitmap> next(new Bitmap(target,h,PixelFormat32bppPARGB));
        Graphics painter(next.get());
        painter.SetCompositingMode(CompositingModeSourceCopy);
        painter.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        painter.SetPixelOffsetMode(PixelOffsetModeHalf);
        ImageAttributes edges;
        edges.SetWrapMode(WrapModeTileFlipXY);
        if (painter.DrawImage(image.get(),Rect(0,0,target,h),0,0,image->GetWidth(),image->GetHeight(),
                              UnitPixel,&edges)!=Ok) return *image;
        scaled = std::move(next);
        return *scaled;
    }
    void Load(int id) {
        HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
        if (!res) return;
        const void* bytes = LockResource(LoadResource(nullptr, res));
        DWORD length = SizeofResource(nullptr, res), written = 0;
        if (!bytes || !length || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) return;
        if (FAILED(stream->Write(bytes, length, &written)) || written != length ||
            FAILED(stream->Seek({}, STREAM_SEEK_SET, nullptr))) return;
        image.reset(Bitmap::FromStream(stream));
        if (image && image->GetLastStatus() != Ok) image.reset();
    }
    void Clear() {
        scaled.reset();
        image.reset();
        if (stream) stream->Release();
        stream = nullptr;
    }
};

struct LibraryArt {
    ULONG_PTR token = 0;
    EmbeddedPng field, scenes;
    LibraryArt() {
        GdiplusStartupInput input;
        if (GdiplusStartup(&token, &input, nullptr) == Ok) {
            field.Load(101);
            scenes.Load(102);
        }
    }
    ~LibraryArt() {
        scenes.Clear();
        field.Clear();
        if (token) GdiplusShutdown(token);
    }
};

void roundBox(GraphicsPath& p, HomeRect b, int radius)
{
    const int d = (std::min)(radius * 2, (std::min)(b.w, b.h));
    p.AddArc(b.x, b.y, d, d, 180, 90);
    p.AddArc(b.x + b.w - d, b.y, d, d, 270, 90);
    p.AddArc(b.x + b.w - d, b.y + b.h - d, d, d, 0, 90);
    p.AddArc(b.x, b.y + b.h - d, d, d, 90, 90);
    p.CloseFigure();
}

enum Symbol { Glass, Gear, Play, Star, Label, Open, Clock, Layers, Sort, Scan,
              Previous, Next, Close, Check, Gamepad, Logo, Folder };

struct Painter {
    Graphics g;
    LibraryArt& art;
    const HomeState& s;
    const HomeLayout l;
    const float pixelScale;
    const bool en = I18nLang() == LANG_EN;
    const FontFamily ui{L"Microsoft YaHei UI"};
    const FontFamily latin{L"Segoe UI"};
    const U accent;
    Painter(HDC dc, int w, int h, LibraryArt& a, const HomeState& state)
        : g(dc), art(a), s(state), l(HomeLayout::Width(w, h)), pixelScale(h/768.f),
          accent(s.th && s.th->accent != 0x0a84ff ? s.th->accent : mint)
    {
        g.SetPageUnit(UnitPixel);
        g.ScaleTransform(float(w) / l.width, float(h) / 768);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetInterpolationMode(InterpolationModeBilinear);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    }
    void box(HomeRect b, int r, U c, int alpha = 255, U edge = 0, float stroke = 1) {
        GraphicsPath path;
        roundBox(path, b, r);
        SolidBrush fill(ink(c, alpha));
        g.FillPath(&fill, &path);
        if (edge) {
            Pen pen(ink(edge), stroke);
            g.DrawPath(&pen, &path);
        }
    }
    void line(int x, int y, int x1, int y1, U c, float weight = 1) {
        Pen pen(ink(c), weight);
        g.DrawLine(&pen, x, y, x1, y1);
    }
    void txt(HomeRect b, const std::string& t, float sz, U c, bool bold = false, int align = 0,
             bool numbers = false) {
        if (t.empty() || b.w <= 0 || b.h <= 0) return;
        const auto str = wide(t);
        StringFormat f(StringFormatFlagsNoWrap);
        f.SetTrimming(StringTrimmingEllipsisCharacter);
        f.SetLineAlignment(StringAlignmentCenter);
        f.SetAlignment(align == 1 ? StringAlignmentCenter : align == 2 ? StringAlignmentFar : StringAlignmentNear);
        Font font(numbers || !ui.IsAvailable() ? &latin : &ui, sz, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
        SolidBrush brush(ink(c));
        g.DrawString(str.data(), (INT)str.size(), &font, RectF((float)b.x, (float)b.y, (float)b.w, (float)b.h), &f, &brush);
    }

    // 24 px line icons. Avoid depending on a particular Windows symbol font.
    void icon(Symbol symbol, int x, int y, int size, U color, bool solid = false) {
        const GraphicsState before = g.Save();
        g.TranslateTransform((float)x, (float)y);
        g.ScaleTransform(size/24.f, size/24.f);
        Pen p(ink(color), 1.85f);
        p.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
        p.SetLineJoin(LineJoinRound);
        SolidBrush b(ink(color));
        auto ln = [&](int x0, int y0, int x1, int y1) { g.DrawLine(&p, x0, y0, x1, y1); };
        switch (symbol) {
        case Glass:
            g.DrawEllipse(&p, 3, 3, 14, 14);
            ln(15,15,21,21);
            break;
        case Gear:
            for (int i = 0; i < 8; ++i) {
                float dx = std::cos(i * 0.785398f), dy = std::sin(i * 0.785398f);
                g.DrawLine(&p,12.f+dx*8,12.f+dy*8,12.f+dx*10,12.f+dy*10);
            }
            g.DrawEllipse(&p, 4,4,16,16);
            g.DrawEllipse(&p, 9,9,6,6);
            break;
        case Play: {
            const Point q[] = {{5,3},{21,12},{5,21}};
            g.FillPolygon(&b,q,3);
            break;
        }
        case Star: {
            const Point q[] = {{12,2},{15,8},{22,9},{17,14},{18,21},{12,18},{6,21},{7,14},{2,9},{9,8}};
            if (solid) g.FillPolygon(&b,q,10);
            g.DrawPolygon(&p,q,10);
            break;
        }
        case Label: {
            const Point q[] = {{3,3},{12,3},{22,13},{13,22},{3,12}};
            g.DrawPolygon(&p,q,5);
            g.DrawEllipse(&p,7,7,2,2);
            break;
        }
        case Open:
            ln(11,4,4,4); ln(4,4,4,20); ln(4,20,20,20); ln(20,20,20,13);
            ln(11,13,21,3); ln(14,3,21,3); ln(21,3,21,10);
            break;
        case Clock:
            g.DrawEllipse(&p,3,3,18,18); ln(12,7,12,12); ln(12,12,16,14);
            break;
        case Layers:
            ln(3,5,21,5); ln(6,12,18,12); ln(10,19,14,19);
            break;
        case Sort:
            ln(4,6,16,6); ln(4,12,13,12); ln(4,18,9,18);
            ln(18,10,18,20); ln(15,17,18,20); ln(21,17,18,20);
            break;
        case Scan:
            g.DrawArc(&p, 4, 4, 16, 16, -30, 345);
            ln(21,3,21,9); ln(21,9,15,9);
            break;
        case Previous: ln(15,6,9,12); ln(9,12,15,18); break;
        case Next: ln(9,6,15,12); ln(15,12,9,18); break;
        case Close: ln(6,6,18,18); ln(6,18,18,6); break;
        case Check: ln(4,12,10,18); ln(10,18,20,6); break;
        case Gamepad: {
            GraphicsPath shape;
            shape.AddBezier(4,7,1,9,0,24,6,18);
            shape.AddLine(6,18,9,15); shape.AddLine(9,15,15,15); shape.AddLine(15,15,18,18);
            shape.AddBezier(18,18,24,24,23,9,20,7);
            shape.AddBezier(20,7,18,5,6,5,4,7);
            g.DrawPath(&p,&shape);
            ln(6,11,10,11); ln(8,9,8,13); g.FillEllipse(&b,15,10,2,2); g.FillEllipse(&b,18,8,2,2);
            break;
        }
        case Logo: {
            p.SetWidth(2.25f);
            for (int i = 0; i < 6; ++i) {
                g.DrawEllipse(&p,8.f,1.8f,8.f,12.6f);
                g.TranslateTransform(12,12); g.RotateTransform(60); g.TranslateTransform(-12,-12);
            }
            break;
        }
        case Folder:
            ln(2,6,2,20); ln(2,6,9,6); ln(9,6,12,9); ln(12,9,22,9);
            ln(22,9,22,20); ln(2,20,22,20); break;
        default: break;
        }
        g.Restore(before);
    }
    void header() {
        const int x = l.left;
        icon(Logo,x,19,32,accent);
        txt({x+39,13,26,42},"Y",23,ice,true,0,true);
        line(x+69,25,x+69,45,0x405063);
        if (!l.compact || !en)
            txt({x+(l.compact?75:82),14,l.compact?50:84,40},T(S_LIBRARY),l.compact?14:18,ice,true);
        HomeRect b = l.Box(HomeSearch);
        box(b,10,card,255,s.searching?accent:(s.hover == HomeSearch?0x53687d:0x303f50));
        icon(Glass,b.x+11,b.y+9,18,s.searching?accent:muted);
        const bool filled = s.query && *s.query;
        if (s.searching || filled) {
            txt(l.EditBox(),s.query,14,ice);
        } else {
            txt(l.EditBox(),l.compact?tr("搜索","Search"):tr("搜索游戏或标签","Search games or tags"),13,muted);
        }
        if (filled || s.searching) icon(Close,b.x+b.w-26,b.y+10,16,s.hover==HomeClear?ice:muted);
        else if (!l.compact) {
            HomeRect key{b.x+b.w-29,b.y+8,19,20};
            box(key,5,0x293646,255,0x405063);
            txt(key,"/",12,muted,false,1,true);
        }
        b = l.Box(HomeArt);
        if (s.hover==HomeArt) box(b,10,raised);
        txt({b.x,b.y,b.w-43,b.h},l.compact?"HD":tr("高清图块","HD art"),14,s.artEnabled?accent:ice,true,1);
        const int toggleX = b.x+b.w-41;
        box({toggleX,b.y+9,33,18},9,s.artEnabled?accent:0x4b5c6e);
        box({toggleX+(s.artEnabled?17:3),b.y+12,12,12},6,s.artEnabled?dark:ice);
        b = l.Box(HomeSettings);
        if (s.hover==HomeSettings) box(b,10,raised);
        icon(Gear,b.x+7,b.y+7,22,s.hover==HomeSettings?ice:muted);
    }

    void landscape(HomeRect b) {
        GraphicsPath clip;
        roundBox(clip,b,17);
        const GraphicsState before = g.Save();
        g.SetClip(&clip);
        SolidBrush fill(ink(0x204457));
        g.FillPath(&fill,&clip);
        if (art.field.image) {
            Bitmap& m = art.field.AtWidth((std::max)(768, int(std::ceil(1054 * pixelScale))));
            const float w = float(m.GetWidth()), h = float(m.GetHeight());
            // A wider window reveals the valley. Preserve the farmhouse in portrait layouts.
            const float ratio = (std::min)(b.w / float(b.h), 5.6f);
            const float sw = (std::min)(w,h*ratio), sh = sw/ratio;
            const int dw = (std::min)(b.w, int(b.h * 5.6f));
            g.DrawImage(&m,RectF(float(b.x+b.w-dw),float(b.y),float(dw),float(b.h)),
                        (w-sw)*0.87f,(h-sh)*0.53f,sw,sh,UnitPixel);
            if (dw < b.w) {
                const int edge = b.x+b.w-dw;
                LinearGradientBrush fade(Point(edge,0),Point(edge+144,0),ink(0x204457),ink(0x204457,0));
                g.FillRectangle(&fade,edge,b.y,144,b.h);
            }
        }
        LinearGradientBrush grad(Point(b.x,b.y),Point(b.x+b.w,b.y),ink(0x0b1c2a),ink(0x0b1c2a,0));
        Color shades[] = {ink(0x091a27,244),ink(0x091a27,197),ink(0x091a27,70),ink(0x091a27,0),ink(0x091a27,0)};
        const float offset = (std::max)(0.f,1.f-b.h*5.6f/b.w);
        const float stops[] = {0.f,offset+(1-offset)*0.29f,offset+(1-offset)*(l.compact?0.63f:0.49f),
                               offset+(1-offset)*(l.compact?0.98f:0.69f),1.f};
        grad.SetInterpolationColors(shades,stops,5);
        g.FillPath(&grad,&clip);
        g.Restore(before);
    }

    static std::string platform(const char* raw) {
        std::string name = raw ? raw : "";
        for (char& c : name) if (c>='a' && c<='z') c -= 'a'-'A';
        return name;
    }
    struct Title { std::string full, name, detail; };
    static Title parts(const char* raw) {
        // Only format the displayed text. The library, search keys and filenames stay intact.
        std::string t = raw ? raw : "";
        if (t.size()>2 && t[0]>='A' && t[0]<='Z' && t[1]==' ' && (unsigned char)t[2]>=0x80)
            t.erase(0,2);
        for (size_t k; (k = t.find("  ")) != std::string::npos;) t.erase(k,1);
        std::string detail;
        const size_t group = t.find_first_of("([");
        if (group != std::string::npos && group) {
            detail = t.substr(group+1,t.find_first_of(")]",group+1)-(group+1));
            const auto nested = detail.find('(');
            if (nested!=std::string::npos) detail.resize(nested);
            t.resize(group);
        }
        while (!t.empty() && t.back()==' ') t.pop_back();
        std::string series, name = t;
        for (std::string prefix : {"新牧场物语","牧场物语"}) {
            if (t.size()>prefix.size() && t.compare(0,prefix.size(),prefix)==0) {
                series = prefix;
                name = t.substr(prefix.size());
                if (name[0]==' ') name.erase(0,1);
                break;
            }
        }
        if (!series.empty() && name=="版") {
            t = name = series;
            series.clear();
        }
        if (detail=="简" || detail=="繁") detail += "体版";
        if (!series.empty()) {
            const auto split = name.find(' ');
            if (split != std::string::npos) {
                std::string edition = name.substr(split+1);
                if (detail=="简体版" || detail=="繁体版") edition += " · " + detail;
                detail = edition;
                name.resize(split);
            }
            t = series + " · " + name;
        }
        return {t.empty()?std::string(raw):t,name.empty()?std::string(raw):name,detail};
    }
    void hero(const HomeRow* game) {
        const HomeRect area = l.Hero(), play = l.Box(HomePlay);
        landscape(area);
        const int x = play.x;
        const int w = l.compact ? area.w-42 : area.w*60/100;
        if (!game) {
            txt({x,104,w,46},tr("游戏库","Game library"),28,ice,true);
            txt({x,155,w,30},s.totalGames?tr("换个条件，找找其他游戏","Try another filter"):
                tr("从电脑选择游戏，文件保留在原位置","Add games without moving the original files"),15,ice);
            return;
        }
        const auto& r = *game;
        const Title title = parts(r.title);
        std::string badge = platform(r.core);
        if (badge=="NDS") badge="Nintendo DS";
        if (badge=="GBA") badge="Game Boy Advance";
        if (r.running) badge += tr("    /    游戏进行中","    /    In progress");
        else if (r.plays>0) badge += tr("    /    最近游玩  ","    /    Last played  ") + std::string(r.sub);
        icon(r.plays?Clock:Gamepad,x,90,18,mint);
        txt({x+24,84,w-24,28},badge,13,0xc6f5e9,true);
        txt({x-2,111,w,46},title.full,l.compact?23:29,0xffffff,true);
        std::string info = title.detail;
        if (r.tags && *r.tags) {
            if (!info.empty()) info += "   ·   ";
            info += r.tags;
        }
        if (r.missing) info=tr("游戏文件已失效","File unavailable");
        if (info.empty()) {
            if (r.plays) info=en ? std::to_string(r.plays)+(r.plays==1?" play":" plays")
                                  : "已游玩 "+std::to_string(r.plays)+" 次";
            else info=tr("尚未游玩","Not played yet");
        }
        txt({x,154,w,26},info,13,r.missing?gold:0xd1dee5);
        box(play,10,r.missing?0x83939c:s.hover==HomePlay?0x9ffad8:mint);
        icon(Play,x+16,play.y+11,18,dark);
        txt({x+35,play.y,play.w-43,play.h},r.running?T(S_RESUME):
            r.missing?tr("文件缺失","Missing"):tr("启动游戏","Play"),15,dark,true,1);
        for (int id=HomeStar; id<=HomeSecond; ++id) {
            const HomeRect b=l.Box(id);
            const bool fav = id==HomeStar && r.favorite;
            box(b,10,s.hover==id?0x496878:0x162c39,224,s.hover==id?0xc0dadc:0x57717b);
            icon(id==HomeStar?Star:id==HomeTags?Label:Open,b.x+10,b.y+10,20,fav?gold:ice,fav);
        }
        if (r.hdTiles > 0 && !l.compact) {
            const HomeRect last = l.Box(HomeSecond);
            const int bx = last.x + last.w + 14;
            const int avail = area.x + area.w - bx - 22;
            if (avail >= 176) {
                char tag[96];
                const bool is2k = r.hdTileW >= 48;
                if (s.artEnabled) {
                    std::snprintf(tag, sizeof(tag), en ? "%s · %d tiles" : "%s · %d 块",
                                  is2k ? (en ? "2K HD Ready" : "2K 绘本已就绪") : (en ? "HD Pack" : "高清图块已就绪"),
                                  r.hdTiles);
                } else {
                    std::snprintf(tag, sizeof(tag), en ? "%s (%d) · H" : "含%s (%d 块) · 按 H 开启",
                                  is2k ? (en ? "2K Pack" : " 2K 绘本") : (en ? "HD Pack" : "高清图块"),
                                  r.hdTiles);
                }
                const int bw = (std::min)(avail, s.artEnabled ? 198 : 238);
                const HomeRect badge{bx, play.y + 4, bw, 32};
                box(badge, 16, s.artEnabled ? 0x123c37 : 0x132634, 232,
                    s.artEnabled ? accent : 0x4b6476, s.artEnabled ? 1.25f : 1.0f);
                box({badge.x + 12, badge.y + 12, 8, 8}, 4, s.artEnabled ? accent : 0x7a93a6);
                txt({badge.x + 26, badge.y, badge.w - 34, badge.h}, tag, 12.5f,
                    s.artEnabled ? 0xcdfaf0 : 0xc0d3df, s.artEnabled);
            }
        }
    }
    void toolbar() {
        const char* tabs[] = {T(S_RECENT),T(S_FAVORITES),l.compact?T(S_ALL):tr("全部游戏","All games")};
        for (int i=0; i<3; ++i) {
            const int id=HomeRecent+i;
            const HomeRect b=l.Box(id);
            const bool active=s.tab==i;
            const int titleW=en ? (l.compact?74:i==0?62:86) : (i==2&&!l.compact?68:36);
            const int count=(i==s.tab)?s.matches:s.tabCounts[i];
            txt({b.x,b.y,titleW,b.h},tabs[i],l.compact?(en?12:13):15,active?ice:s.hover==id?0xd6e1ea:muted,true);
            if (!en || (!l.compact && i==0)) {
                txt({b.x+titleW+2,b.y+1,b.w-titleW-3,b.h},std::to_string(count),13,active?accent:muted,true,0,true);
            }
            if (active) box({b.x,b.y+b.h-1,titleW-3,3},1,accent);
        }
        const char* sortModes[]={tr("按标题","Title"),tr("最近游玩","Recent"),tr("游玩次数","Plays")};
        const HomeRect add=l.Box(HomeAdd);
        box(add,9,s.hover==HomeAdd?0x275149:0x193730,255,0x316255);
        line(add.x+12,add.y+17,add.x+24,add.y+17,accent,1.9f);
        line(add.x+18,add.y+11,add.x+18,add.y+23,accent,1.9f);
        if (add.w>36) txt({add.x+32,add.y,add.w-34,add.h},tr("添加游戏","Add games"),13,accent,true);
        const bool filtered=s.platform && *s.platform;
        for (int id=HomeCore; id<=HomeScan; ++id) {
            const HomeRect b=l.Box(id);
            const bool hot=s.hover==id, selected=id==HomeCore && filtered;
            box(b,9,hot?raised:card,255,selected?accent:(hot?0x526879:0x2c3949));
            const U c = selected?accent:hot?ice:0xc0cdd9;
            icon(id==HomeScan?Scan:id==HomeCore?Layers:Sort,b.x+9,b.y+8,18,c);
            if (!l.compact && id!=HomeScan) {
                const std::string label=id==HomeSort?sortModes[s.sort]:
                    filtered?platform(s.platform):tr("全部平台","All systems");
                txt({b.x+31,b.y,b.w-35,b.h},label,13,c);
            }
        }
    }
    void thumbnail(HomeRect b, const HomeRow& r) {
        const GraphicsState before=g.Save();
        GraphicsPath clip;
        roundBox(clip,b,7);
        g.SetClip(&clip);
        int w=0,h=0;
        const Rect dst(b.x,b.y,b.w,b.h);
        if (const auto* data = HomeCoverPixels(r.cover,w,h)) {
            Bitmap cover(w,h,4*w,PixelFormat32bppRGB,(BYTE*)data);
            const int size=(std::min)(w,h);
            g.DrawImage(&cover,dst,(w-size)/2,(h-size)/2,size,size,UnitPixel);
        } else if (art.scenes.image) {
            Bitmap& m=art.scenes.AtWidth(4*(int(std::ceil(b.w*pixelScale))+4));
            const int size=(int)m.GetWidth()/4;
            const int inset=(std::max)(1, size/75);
            const int i=r.scene % 16;
            g.DrawImage(&m,dst,(i%4)*size+inset,(i/4)*size+inset,size-2*inset,size-2*inset,UnitPixel);
        } else {
            box(b,7,0x2b4857);
            icon(Gamepad,b.x+8,b.y+8,26,mint);
        }
        g.Restore(before);
    }
    void entry(int i, const HomeRow& r) {
        const HomeRect b=l.Card(i);
        const bool active = s.top+i==s.sel, hot=s.hover==HomeCard+i;
        box(b,11,active?(hot?0x254846:0x1b383b):hot?raised:card,255,
            active?accent:hot?0x4c6377:0,active?1.3f:1);
        thumbnail({b.x+8,b.y+7,43,43},r);
        const Title title=parts(r.title);
        const int x=b.x+61, w=b.w-71-(r.favorite?23:0);
        const std::string& name=int(wide(title.full).size())*14 > w-4 ? title.name : title.full;
        txt({x,b.y+5,w,25},name,b.w<297?13:14,r.missing?muted:ice,true);
        std::string meta=platform(r.core);
        if (r.missing) meta+=tr("    ·    文件缺失","    ·    Missing");
        else if (!title.detail.empty()) meta+="    ·    "+title.detail;
        else if (r.plays) meta+="    ·    "+std::string(r.sub);
        else if (r.tags && *r.tags) meta+="    ·    "+std::string(r.tags);
        else meta+=tr("    ·    未游玩","    ·    Unplayed");
        txt({x,b.y+29,w,21},meta,11.7f,r.missing?gold:active?0xa6dacf:muted);
        if (r.favorite) icon(Star,b.x+b.w-29,b.y+19,17,gold,true);
    }
    void empty() {
        const bool filter=(s.query&&*s.query)||(s.platform&&*s.platform);
        const char* message = filter ? tr("没有符合条件的游戏","No matching games") :
            s.tab==1?tr("还没有收藏游戏","No favorites yet"):
            s.tab==0?tr("还没有游玩记录","No recently played games"):
            tr("还没有添加游戏","Your library is empty");
        icon(s.tab==1?Star:filter?Glass:Folder,l.width/2-22,387,44,accent);
        txt({l.left,443,l.right-l.left,32},message,19,ice,true,1);
        const char* detail=filter?tr("试试其他关键词，或清除筛选条件","Try a different search or clear your filters"):
            !s.totalGames ? tr("点击下方按钮选择文件，也可以重新扫描 rom 文件夹","Choose files below or rescan your rom folder"):
            s.tab==1 ? tr("选中游戏，点击星标或按 F 收藏","Select a game and click the star or press F"):
                       tr("从全部游戏中选择一款开始游玩","Choose a game from your library to play");
        txt({l.left,482,l.right-l.left,28},detail,14,muted,false,1);
        const HomeRect b=l.Box(HomeReset);
        box(b,10,s.hover==HomeReset?0x9ffad8:mint);
        txt(b,filter ? tr("清除筛选","Clear filters"):s.totalGames?tr("查看全部游戏","All games"):tr("添加游戏","Add games"),14,dark,true,1);
    }
    std::string hint(const HomeRow* game) const {
        if (s.searching) return tr("Enter 启动搜索结果    Esc 清除搜索","Enter to play    Esc to clear search");
        if (s.status&&*s.status) return s.status;
        if (s.hover>=HomeCard && s.hover-HomeCard<s.rowCount) return s.rows[s.hover-HomeCard].title;
        switch (s.hover) {
        case HomeAdd: return tr("Ctrl + O   从原位置添加游戏，可多选","Ctrl + O   Add files without moving them");
        case HomeScan: return tr("R   重新扫描 rom 文件夹","R   Rescan the rom folder");
        case HomeCore: return tr("K   切换游戏平台","K   Cycle platforms");
        case HomeSort: return tr("S   切换标题、最近游玩或次数排序","S   Cycle title, recent or play count");
        case HomeSearch: return tr("/   搜索游戏名或标签，支持中文","/   Search titles and tags");
        case HomeClear: return tr("清除搜索","Clear search");
        case HomeArt: return tr("H   切换高清图块，仅在匹配的游戏生效","H   Toggle HD art for supported games");
        case HomeSettings: return tr("F1   打开设置","F1   Open settings");
        case HomePlay: return game&&game->running?tr("返回当前游戏","Resume this game"):tr("Enter   启动选中的游戏","Enter   Launch the selected game");
        case HomeStar: return game&&game->favorite?tr("F   取消收藏","F   Remove favorite"):tr("F   加入收藏","F   Add favorite");
        case HomeTags: return tr("G   编辑游戏标签","G   Edit game tags");
        case HomeSecond: return tr("O   在新窗口打开","O   Open in a new window");
        default: break;
        }
        return tr("双击游戏或按 Enter 启动","Double-click a game or press Enter to play");
    }
    void footer(const HomeRow* game) {
        const bool multi=s.matches>l.Capacity();
        line(l.left,725,l.right,725,0x263444);
        const int keys=multi?137:l.compact?0:328;
        txt({l.left,727,l.right-l.left-keys,37},hint(game),12,muted);
        if (multi) {
            const int page=s.top/l.Capacity()+1, count=(s.matches+l.Capacity()-1)/l.Capacity();
            for (int id=HomePrev; id<=HomeNext; ++id) {
                const auto b=l.Box(id);
                const bool on=id==HomePrev?page>1:page<count;
                box(b,6,s.hover==id&&on?raised:card);
                icon(id==HomePrev?Previous:Next,b.x+6,b.y+5,18,on?ice:0x5e6f7f);
            }
            txt({l.right-94,732,64,28},std::to_string(page)+" / "+std::to_string(count),12,ice,true,1,true);
        } else if (!l.compact) {
            const char* labels[]={tr("选择","Select"),tr("收藏","Star"),tr("标签","Tags"),T(S_SETTINGS)};
            const char* shortcuts[]={"↑↓","F","G","F1"};
            for (int i=0; i<4; ++i) {
                const int x=l.right-323+80*i;
                HomeRect key{x,736,26,19};
                box(key,4,card,255,0x39495c);
                txt(key,shortcuts[i],11.5f,0xcbd6e1,true,1,true);
                txt({x+31,732,54,28},labels[i],11.5f,muted);
            }
        }
    }
    void settings() {
        SolidBrush shade(ink(0x030811,183));
        g.FillRectangle(&shade,0,0,l.width,768);
        const HomeRect b=l.Panel(), close=l.SettingBox(HomeClose);
        box(b,17,0x151f2b,255,0x415467);
        icon(Gear,b.x+23,b.y+20,23,accent);
        txt({b.x+53,b.y+11,b.w-140,41},T(S_SETTINGS),19,ice,true);
        if (s.hover==HomeClose) box(close,8,raised);
        icon(Close,close.x+7,close.y+7,20,ice);
        const char* groups[]={tr("游戏画面","Graphics"),tr("窗口与操作","Window & input"),tr("系统与存档","System & saves")};
        for (int i=0; i<3; ++i) {
            const HomeRect tab=l.SettingBox(HomeGroup+i);
            const bool active=s.group==i;
            box(tab,9,active?0x20423f:s.hover==HomeGroup+i?raised:card);
            txt(tab,groups[i],14,active?accent:muted,true,1);
        }
        for (int i=0; i<HomeLayout::settingRows; ++i) {
            const auto& r=*s.options[i];
            const auto rect=l.SettingBox(HomeOption+i);
            const int right=rect.x+rect.w;
            bool hover=s.hover==HomeOption+i;
            if (s.option==i || hover) box(rect,9,hover?0x2d4152:0x233342);
            if (s.option==i) box({rect.x+2,rect.y+13,3,20},1,accent);
            txt({rect.x+14,rect.y,rect.w-175,rect.h},r.name,14,ice);
            if (r.isSwitch) {
                const int x=right-53;
                box({x,rect.y+13,37,20},10,r.on?accent:0x495a6c);
                box({x+(r.on?20:3),rect.y+16,14,14},7,r.on?dark:ice);
            } else {
                txt({right-168,rect.y,129,rect.h},r.value,13,accent,true,2);
                icon(Next,right-31,rect.y+14,18,muted);
            }
        }
        line(b.x+20,b.y+b.h-70,b.x+b.w-20,b.y+b.h-70,0x304253);
        const auto more=l.SettingBox(HomeMore);
        box(more,9,s.hover==HomeMore?raised:card,255,0x36495c);
        txt(more,tr("完整设置","All settings"),13,ice,true,1);
        txt({b.x+155,more.y,b.w-177,more.h},l.compact?tr("Tab 切换   Esc 关闭","Tab / Esc"):
            tr("Tab 切换分类    ← → 调整    Esc 关闭","Tab to switch    ← → to adjust    Esc to close"),12,muted,false,2);
    }
    void dialog() {
        SolidBrush shade(ink(0x030811,177));
        g.FillRectangle(&shade,0,0,l.width,768);
        const auto b=l.Dialog(), close=l.Box(HomeClose);
        box(b,16,card,255,0x445568);
        txt({b.x+22,b.y+11,b.w-82,40},tr("游戏标签","Game tags"),18,ice,true);
        txt({b.x+22,b.y+40,b.w-50,21},s.tagTitle,12,muted);
        if (s.hover==HomeClose) box(close,8,raised);
        icon(Close,close.x+6,close.y+6,20,ice);
        for (int i=0; i<s.tagCount && i<10; ++i) {
            const auto row=l.Box(HomeTag+i);
            if (i==s.tagSel||s.hover==HomeTag+i) box(row,7,0x2a3e50);
            txt({row.x+12,row.y,236,row.h},s.tagNames[i],14,s.tagOn[i]?accent:ice);
            if (s.tagOn[i]) icon(Check,row.x+row.w-34,row.y+6,19,accent);
        }
        txt({b.x,b.y+b.h-32,b.w,26},tr("Enter 切换标签    Esc 关闭","Enter to toggle    Esc to close"),12,muted,false,1);
    }
    void paint() {
        const int k=s.sel-s.top;
        const HomeRow* game = k>=0 && k<s.rowCount ? s.rows+k : nullptr;
        // On pure hover changes reuse the existing DIB. Erase the old antialiased
        // outline before painting the card again, including at fractional DPI.
        auto cardOrGap = [](int id) { return id == HomeNone || id >= HomeCard; };
        if (!s.tagOpen && !s.settings && cardOrGap(s.previousHover) && cardOrGap(s.hover)) {
            SolidBrush background(ink(canvas));
            auto erase = [&](int x, int y, int w, int h) {
                g.SetSmoothingMode(SmoothingModeNone);
                g.FillRectangle(&background,x,y,w,h);
                g.SetSmoothingMode(SmoothingModeAntiAlias);
            };
            for (int id : {s.previousHover, s.hover}) {
                const int i = id-HomeCard;
                if (i<0 || i>=s.rowCount) continue;
                const HomeRect b = l.Card(i);
                erase(b.x-3,b.y-3,b.w+6,b.h+6);
                entry(i,s.rows[i]);
            }
            erase(0,722,l.width,46);
            footer(game);
            return;
        }
        g.Clear(ink(canvas));
        header();
        hero(game);
        toolbar();
        for (int i=0; i<s.rowCount && i<l.Capacity(); ++i) entry(i,s.rows[i]);
        if (!s.rowCount) empty();
        footer(game);
        if (s.tagOpen) dialog();
        if (s.settings) settings();
    }
};
LibraryArt& SharedLibraryArt()
{
    static LibraryArt art;
    return art;
}
} // namespace

void HomeDraw(HDC dc, int w, int h, const HomeState& st)
{
    if (!dc || w<=0 || h<=0) return;
    LibraryArt& art = SharedLibraryArt();
    if (!art.token) return;
    Painter(dc,w,h,art,st).paint();
}

void DrawHdTopBar(HDC dc, int cw, int barH, int uiScale, const Theme& th,
                  const char* title, float fps, int dropFrames,
                  int ndsScale, int packTiles, int matchedPixels)
{
    if (!dc || cw <= 0 || barH <= 0) return;
    LibraryArt& art = SharedLibraryArt();
    if (!art.token) return;
    Graphics g(dc);
    g.SetPageUnit(UnitPixel);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);

    const float s = (float)(uiScale > 0 ? uiScale : 3);
    const int margin = (int)(4.f * s);
    const int x = margin, y = margin, w = cw - margin * 2, h = barH;
    const U accentCol = th.accent != 0x0a84ff ? th.accent : mint;

    // Semi-transparent deep slate frosted pill matching the R1909 desktop library
    GraphicsPath barPath;
    roundBox(barPath, {x, y, w, h}, (int)(5.5f * s));
    LinearGradientBrush bgBrush(Point(x, y), Point(x, y + h), ink(0x131d29, 218), ink(0x0d151f, 228));
    g.FillPath(&bgBrush, &barPath);
    Pen borderPen(ink(0x3b5064, 210), (std::max)(1.f, s * 0.45f));
    g.DrawPath(&borderPen, &barPath);

    // Subtle top specular highlight line
    Pen hiPen(ink(0x90b4cc, 48), (std::max)(1.f, s * 0.35f));
    g.DrawLine(&hiPen, x + (int)(6.f * s), y + 1, x + w - (int)(6.f * s), y + 1);

    // Mini 6-ring brand emblem on left
    const int logoSz = (int)(h * 0.58f);
    const int logoX = x + (int)(4.5f * s);
    const int logoY = y + (h - logoSz) / 2;
    {
        const GraphicsState st = g.Save();
        g.TranslateTransform((float)logoX, (float)logoY);
        g.ScaleTransform(logoSz / 24.f, logoSz / 24.f);
        Pen lp(ink(accentCol), 2.2f);
        for (int i = 0; i < 6; ++i) {
            g.DrawEllipse(&lp, 8.f, 1.8f, 8.f, 12.6f);
            g.TranslateTransform(12.f, 12.f); g.RotateTransform(60.f); g.TranslateTransform(-12.f, -12.f);
        }
        g.Restore(st);
    }

    const FontFamily uiFam(L"Microsoft YaHei UI");
    const FontFamily latinFam(L"Segoe UI");
    auto drawStr = [&](float rx, float ry, float rw, float rh, const std::string& text,
                       float sz, U col, bool bold, int align, bool latin) {
        if (text.empty() || rw <= 4.f) return;
        const std::wstring ws = wide(text);
        StringFormat sf(StringFormatFlagsNoWrap);
        sf.SetTrimming(StringTrimmingEllipsisCharacter);
        sf.SetLineAlignment(StringAlignmentCenter);
        sf.SetAlignment(align == 1 ? StringAlignmentCenter : align == 2 ? StringAlignmentFar : StringAlignmentNear);
        Font fn((latin || !uiFam.IsAvailable()) ? &latinFam : &uiFam, sz, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
        SolidBrush br(ink(col));
        g.DrawString(ws.data(), (INT)ws.size(), &fn, RectF(rx, ry, rw, rh), &sf, &br);
    };

    // Right side status: optional FPS + real HD pack hit badge
    int rightEdge = x + w - (int)(4.5f * s);
    if (th.showFps && fps > 0.f) {
        char fb[64];
        std::snprintf(fb, sizeof(fb), "%.1f fps%s", fps, dropFrames > 0 ? " · 掉帧" : "");
        const int fw = (int)(44.f * s);
        drawStr((float)(rightEdge - fw), (float)y, (float)fw, (float)h, fb, 5.2f * s,
                dropFrames > 0 ? gold : muted, false, 2, false);
        rightEdge -= fw + (int)(3.f * s);
    }

    if (packTiles > 0 || ndsScale >= 2) {
        char hb[96];
        const bool activePack = packTiles > 0;
        const int pct = (matchedPixels > 0) ? (std::min)(100, (int)((long long)matchedPixels * 100 / (256 * 384))) : 0;
        if (activePack && pct > 0) {
            std::snprintf(hb, sizeof(hb), "%s %d× · 命中 %d%%", ndsScale >= 4 ? "2K" : "HD", ndsScale, pct);
        } else if (activePack) {
            std::snprintf(hb, sizeof(hb), "%s %d× · %d 块", ndsScale >= 4 ? "2K" : "HD", ndsScale, packTiles);
        } else {
            std::snprintf(hb, sizeof(hb), "HD %d×", ndsScale);
        }
        const int pillH = (int)(h * 0.64f);
        const int pillY = y + (h - pillH) / 2;
        const int pillW = activePack ? (int)(54.f * s) : (int)(26.f * s);
        const int pillX = rightEdge - pillW;
        if (pillX > logoX + logoSz + (int)(36.f * s)) {
            GraphicsPath pp;
            roundBox(pp, {pillX, pillY, pillW, pillH}, pillH / 2);
            SolidBrush pb(ink(activePack ? 0x15433d : 0x1e2c3b, 235));
            g.FillPath(&pb, &pp);
            Pen pe(ink(activePack ? accentCol : 0x4a6075, activePack ? 210 : 180), (std::max)(1.f, s * 0.38f));
            g.DrawPath(&pe, &pp);
            if (activePack) {
                const int dotD = (std::max)(3, (int)(2.4f * s));
                SolidBrush db(ink(pct > 0 ? accentCol : gold));
                g.FillEllipse(&db, pillX + (int)(4.f * s), pillY + (pillH - dotD) / 2, dotD, dotD);
            }
            drawStr((float)(pillX + (activePack ? (int)(7.5f * s) : (int)(2.f * s))), (float)pillY,
                    (float)(pillW - (activePack ? (int)(10.f * s) : (int)(4.f * s))), (float)pillH,
                    hb, 4.7f * s, activePack ? 0xd2fbf2 : ice, true, 1, false);
            rightEdge = pillX - (int)(3.5f * s);
        }
    }

    // Left title
    const int tx = logoX + logoSz + (int)(3.5f * s);
    drawStr((float)tx, (float)y, (float)(rightEdge - tx), (float)h,
            title ? title : "", 6.4f * s, ice, true, 0, false);
}

bool DrawModernOverlay(HDC dc, int w, int h, const OverlayState& st)
{
    if (!dc) return false;
    LibraryArt& art = SharedLibraryArt();
    if (!art.token) return false;
    const Theme& th = st.th ? *st.th : Theme::Def();
    const int W = (w > 0) ? w : 512;
    const int H = (h > 0) ? h : 768;
    const U accentCol = th.accent != 0x0a84ff ? th.accent : mint;

    Graphics g(dc);
    g.SetPageUnit(UnitPixel);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);

    if (st.dim) {
        SolidBrush shade(ink(0x050a12, 172));
        g.FillRectangle(&shade, 0, 0, W, H);
    }

    const int n = st.rowCount > 0 ? st.rowCount : 0;
    const int cardW = 376, rowH = 44;
    const int cardH = 104 + n * rowH + 34;
    const int cx = (W - cardW) / 2, cy = (H - cardH) / 2;

    // Optional rounded save-slot preview thumbnail above card
    int tw = 0, thh = 0;
    if (const uint32_t* px = HomeCoverPixels(st.thumb, tw, thh)) {
        const int dw = 136, dh = 102;
        const int tx = (W - dw) / 2, ty = cy - dh - 14;
        if (ty > 8) {
            GraphicsPath frame;
            roundBox(frame, {tx - 4, ty - 4, dw + 8, dh + 8}, 12);
            SolidBrush fb(ink(0x131d29, 240));
            g.FillPath(&fb, &frame);
            Pen fp(ink(0x465b70, 220), 1.2f);
            g.DrawPath(&fp, &frame);

            GraphicsPath clip;
            roundBox(clip, {tx, ty, dw, dh}, 9);
            const GraphicsState before = g.Save();
            g.SetClip(&clip);
            Bitmap bm(tw, thh, 4 * tw, PixelFormat32bppRGB, (BYTE*)px);
            g.DrawImage(&bm, Rect(tx, ty, dw, dh), 0, 0, tw, thh, UnitPixel);
            g.Restore(before);
        }
    }

    // Soft layered drop shadow + frosted slate card
    for (int k = 3; k >= 1; --k) {
        GraphicsPath sp;
        roundBox(sp, {cx - k * 3, cy - k * 2 + 6, cardW + k * 6, cardH + k * 5}, 18 + k * 2);
        SolidBrush sb(ink(0x02060c, 34));
        g.FillPath(&sb, &sp);
    }
    GraphicsPath cardPath;
    roundBox(cardPath, {cx, cy, cardW, cardH}, 17);
    LinearGradientBrush cardFill(Point(cx, cy), Point(cx, cy + cardH), ink(0x172230, 246), ink(0x101822, 248));
    g.FillPath(&cardFill, &cardPath);
    Pen cardBorder(ink(0x3f5469, 230), 1.25f);
    g.DrawPath(&cardBorder, &cardPath);

    // Header brand dot + title + subtitle
    const FontFamily uiFam(L"Microsoft YaHei UI");
    const FontFamily latinFam(L"Segoe UI");
    auto drawStr = [&](int rx, int ry, int rw, int rh, const char* s, float sz, U col, bool bold, int align, bool latin) {
        if (!s || !*s || rw <= 0) return;
        const std::wstring ws = wide(s);
        StringFormat sf(StringFormatFlagsNoWrap);
        sf.SetTrimming(StringTrimmingEllipsisCharacter);
        sf.SetLineAlignment(StringAlignmentCenter);
        sf.SetAlignment(align == 1 ? StringAlignmentCenter : align == 2 ? StringAlignmentFar : StringAlignmentNear);
        Font fn((latin || !uiFam.IsAvailable()) ? &latinFam : &uiFam, sz, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
        SolidBrush br(ink(col));
        g.DrawString(ws.data(), (INT)ws.size(), &fn, RectF((float)rx, (float)ry, (float)rw, (float)rh), &sf, &br);
    };

    {
        const GraphicsState before = g.Save();
        g.TranslateTransform((float)(cx + 22), (float)(cy + 21));
        g.ScaleTransform(22.f / 24.f, 22.f / 24.f);
        Pen lp(ink(accentCol), 2.2f);
        for (int i = 0; i < 6; ++i) {
            g.DrawEllipse(&lp, 8.f, 1.8f, 8.f, 12.6f);
            g.TranslateTransform(12.f, 12.f); g.RotateTransform(60.f); g.TranslateTransform(-12.f, -12.f);
        }
        g.Restore(before);
    }
    drawStr(cx + 52, cy + 16, cardW - 74, 32, st.title ? st.title : T(S_PAUSED), 20.f, ice, true, 0, false);
    if (st.sub && st.sub[0])
        drawStr(cx + 24, cy + 50, cardW - 48, 22, st.sub, 12.f, muted, false, 0, false);

    Pen divPen(ink(0x2a394b, 220), 1.f);
    g.DrawLine(&divPen, cx + 20, cy + 79, cx + cardW - 20, cy + 79);

    // Rows
    for (int i = 0; i < n; ++i) {
        const OverlayRow& r = st.rows[i];
        const bool sel = (i == st.sel);
        const int ry = cy + 90 + i * rowH;
        const HomeRect rb{cx + 18, ry, cardW - 36, rowH - 6};
        GraphicsPath rp;
        roundBox(rp, rb, 10);
        SolidBrush rfill(ink(sel ? (r.danger ? 0x3b1f28 : 0x1d3b3d) : 0x1a2533, sel ? 245 : 195));
        g.FillPath(&rfill, &rp);
        if (sel) {
            Pen rpen(ink(r.danger ? th.bad : accentCol, 220), 1.25f);
            g.DrawPath(&rpen, &rp);
            GraphicsPath ind;
            roundBox(ind, {rb.x + 3, rb.y + 8, 4, rb.h - 16}, 2);
            SolidBrush ib(ink(r.danger ? th.bad : accentCol));
            g.FillPath(&ib, &ind);
        }
        const U col = !r.enabled ? muted : (r.danger ? 0xff7069 : (sel ? 0xffffff : ice));
        drawStr(rb.x + 18, rb.y, rb.w - 130, rb.h, r.name, 14.5f, col, sel, 0, false);
        if (r.value[0]) {
            drawStr(rb.x + rb.w - 132, rb.y, 118, rb.h, r.value, 12.5f,
                    sel ? accentCol : muted, sel, 2, false);
        }
    }

    // Footer hint
    g.DrawLine(&divPen, cx + 20, cy + cardH - 36, cx + cardW - 20, cy + cardH - 36);
    drawStr(cx + 16, cy + cardH - 32, cardW - 32, 26, T(S_OVERLAY_HINT), 11.5f, muted, false, 1, false);
    return true;
}
