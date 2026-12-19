#include "experience_panel.h"
#include "sdgo/oc_custom_protocol.h"
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <d3d9.h>
#include <cmath>
#include <string>

namespace sdgo::oc_custom::client::experience {
namespace {
using namespace xp;
using std::wstring;
using std::to_wstring;
constexpr int width = 472, height = 498;
// Coordinates within the native left-hand upgrade dialog (0799).
constexpr int entryX = 16, entryY = 196, entryW = 216, entryH = 86;
constexpr int panelX = 276, panelY = 114;
constexpr UINT_PTR hook = 0x58504341;
enum Control {
    none, use, charge, closePanel, down, up, next, maximum, clear, accept, back, reload,
    firstRow = 20 // minus, amount, plus, max in each row
};

struct Panel {
    std::uint64_t uid{};
    bool open{}, fill{}, ready{}, confirm{}, queued{}, waiting{}, dirty{true};
    int focus{-1}, hover{}, pressed{}, target{};
    bool replace{}, ownsPress{};
    ULONGLONG lastDraw{}, reviewAt{};
    std::uint32_t view{}, sentView{};
    Stock stock{};
    Counts counts{};
    Request sent{};
    wstring note;
    Action Mode() const { return fill ? Action::fill : Action::apply; }
    int Available(int i) const {
        if (!fill) return Need(stock, cap) ? stock.full[i] : 0;
        return (std::min)(stock.empty[i], stack - stock.full[i]);
    }
} p;
HWND window{};
friend_unit_gift::ClientExtensionSendFn sender{};
friend_unit_gift::ClientExtensionStateFn transport{};
Update update{};
void* root{};
void* const* modalManager{};

template<class T> T& Field(void* control, int offset) {
    return *reinterpret_cast<T*>(static_cast<BYTE*>(control)+offset);
}

bool NativeModalOpen() noexcept {
    __try {
        return modalManager && *modalManager && Field<std::uint32_t>(*modalManager,0x58) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}
bool PageVisible() noexcept {
    __try {
        return root && Field<BYTE>(root,0x162);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool PageResting() noexcept {
    // The native left-hand dialog comes to rest at the left edge.
    __try {
        return PageVisible() && std::abs(Field<float>(root,0x148)) < 1.f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
struct Frame {
    float x, y;
    int width, height;
    bool Contains(float px, float py) const noexcept {
        return px >= x && py >= y && px < x+width && py < y+height;
    }
};
Frame FrameOnPage() noexcept {
    return p.open ? Frame{panelX,panelY,width,height} :
        Frame{Field<float>(root,0x148)+entryX,Field<float>(root,0x14C)+entryY,entryW,entryH};
}
void HideTextItems() noexcept;

wstring Num(int n) {
    auto text = to_wstring(n);
    for (int i = static_cast<int>(text.size()) - 3; i > 0; i -= 3) text.insert(i, 1, L',');
    return text;
}
int Count() { return p.counts[0] + p.counts[1] + p.counts[2] + p.counts[3]; }
const wchar_t* Error(Result code) {
    switch (code) {
        case Result::stale: return L"库存或余额已更新，请重新选择";
        case Result::funds: return L"G 币不足，请减少填充数量";
        case Result::level: return L"当前机体无法使用经验罐";
        case Result::inventory: return L"请检查经验罐数量和库存";
        case Result::excess: return L"超出满级所需，请减少数量或选择升满";
        default: return L"读取失败，请刷新后核对库存";
    }
}
void Reset() {
    p.focus = -1;
    p.confirm = false;
    p.target = 0;
    p.counts = {};
    p.note.clear();
    p.dirty = true;
}
void __cdecl Received(void*, std::uint16_t command, std::int32_t status, const std::uint8_t* payload, std::uint32_t bytes) {
    if (!p.waiting || command != static_cast<std::uint16_t>(Command::experience)) return;
    p.waiting = false;
    Reply reply;
    if (status != static_cast<int>(friend_unit_gift::WireStatus::success) ||
        !xp::Read(payload, bytes, reply) || reply.after.uid != p.sent.before.uid) {
        if (!p.open || p.view != p.sentView || p.uid != p.sent.before.uid) return;
        Reset();
        p.ready = false;
        p.note = L"未收到有效回执，请刷新核对后再操作";
        return;
    }
    const auto action = p.sent.action;
    if (update && reply.result == Result::ok) update(reply.after, action);
    if (p.uid != reply.after.uid || !p.open || p.view != p.sentView) return;
    p.stock = reply.after;
    p.ready = true;
    Reset();
    const auto value = Num(Total(p.sent.counts));
    if (reply.result != Result::ok) p.note = Error(reply.result);
    else if (action == Action::fill) p.note = L"填充成功   ·   已扣 " + value + L" G 币，满罐已入库";
    else if (action == Action::apply) p.note = L"使用成功   ·   +" + value + L" EXP    Lv." + Num(p.stock.level);
}
void Select(int level) {
    Reset();
    if (level <= p.stock.level || level > cap || !Need(p.stock, cap)) return;
    p.target = level;
    p.counts = Plan(p.stock, level);
    if (!Count()) p.note = L"满罐不足，还差 " + Num(Need(p.stock, level)-Total(p.stock.full)) + L" EXP";
}
void Press(int id) {
    p.dirty = true;
    p.focus = -1;
    if (id == closePanel) { Close(); return; }
    if ((p.waiting || p.queued) && p.open) return;
    if (id == use || id == charge || id == reload) {
        Reset();
        if (id != reload) p.fill = id == charge;
        if (!p.open || !p.ready || id == reload) { p.queued = true; p.ready = false; }
        p.open = true;
        return;
    }
    if (!p.ready) return;
    if (id == back) { p.confirm = false; return; }
    if (id == accept) {
        Stock after = p.stock;
        if (Preview(after,p.Mode(),p.counts) != Result::ok) return;
        if (p.confirm) {
            if (GetTickCount64() - p.reviewAt >= GetDoubleClickTime()) p.queued = true;
        } else {
            p.reviewAt = GetTickCount64();
            p.confirm = true;
        }
        return;
    }
    if (p.confirm) return;
    if (id == clear) Reset();
    if (id == next) Select(p.stock.level+1);
    if (id == maximum) Select(cap);
    if (id == down) Select((std::max)(p.stock.level+1, (p.target ? p.target : p.stock.level+1)-1));
    if (id == up) Select((std::min)(cap,(p.target ? p.target : p.stock.level)+1));
    if (id < firstRow || id >= firstRow + 16) return;
    const int i = (id-firstRow)/4;
    p.target = 0;
    p.note.clear();
    auto& n = p.counts[i];
    const int available = p.Available(i);
    switch ((id-firstRow)%4) {
        case 0: n = (std::max)(0,n-1); break;
        case 1: p.focus = i; p.replace = true; break;
        case 2: n = (std::min)(available,n+1); break;
        case 3: {
            int room = (p.fill ? p.stock.gb : Need(p.stock,cap)) - Total(p.counts) + n*sizes[i];
            n = std::clamp((room + (p.fill ? 0 : sizes[i]-1))/sizes[i],0,available);
            break;
        }
    }
}

// Button geometry is shared by rendering and hit testing. An invisible or
// disabled button cannot receive a click, even between a reply and the redraw.
struct Hit { int id, x, y, w, h; };
std::array<Hit,40> hits{};
int populated = 0;
int At(float x, float y) {
    for (int i = 0; i < populated; ++i) {
        const auto& b = hits[i];
        if (x >= b.x && y >= b.y && x < b.x+b.w && y < b.y+b.h) return b.id;
    }
    return none;
}
LRESULT CALLBACK Input(HWND hwnd, UINT msg, WPARAM key, LPARAM pos, UINT_PTR, DWORD_PTR) {
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, Input, hook);
        window = nullptr;
        Detach();
        return DefSubclassProc(hwnd,msg,key,pos);
    }
    if (msg == WM_KILLFOCUS || msg == WM_CANCELMODE) {
        p.focus = -1;
        p.pressed = none;
        p.ownsPress = false;
        p.dirty = true;
    }
    const bool down = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK;
    const bool up = msg == WM_LBUTTONUP;
    if (!p.uid || !p.lastDraw || GetTickCount64()-p.lastDraw >= 250 ||
        !PageResting() || NativeModalOpen()) {
        if (up && p.ownsPress) {
            p.ownsPress = false;
            p.pressed = none;
            return 0;
        }
        return DefSubclassProc(hwnd,msg,key,pos);
    }
    if (p.open && msg == WM_KEYDOWN && key == VK_ESCAPE) {
        if (p.confirm && !p.waiting && !p.queued) Press(back);
        else Close();
        return 0;
    }
    if (p.open && p.focus >= 0 && (msg == WM_CHAR || msg == WM_KEYDOWN || msg == WM_KEYUP)) {
        const bool digit = (key >= '0' && key <= '9') ||
            (msg != WM_CHAR && key >= VK_NUMPAD0 && key <= VK_NUMPAD9);
        if (!digit && key != VK_BACK && key != VK_DELETE && key != VK_TAB && key != VK_RETURN)
            return DefSubclassProc(hwnd,msg,key,pos);
        if (msg == WM_KEYDOWN) {
            auto& n = p.counts[p.focus];
            if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) key = key-VK_NUMPAD0+'0';
            if (digit) {
                const int wanted = (p.replace ? 0 : n)*10 + static_cast<int>(key-'0');
                n = (std::min)(wanted, p.Available(p.focus));
                p.note = n != wanted ? L"数量已调整到可用库存上限" : L"";
                p.replace = false;
            } else if (key == VK_BACK || key == VK_DELETE) {
                n = key == VK_DELETE || p.replace ? 0 : n/10;
                p.replace = false;
                p.note.clear();
            } else if (key == VK_TAB) {
                p.focus = (p.focus+1)%4;
                p.replace = true;
            } else if (key == VK_RETURN) p.focus = -1;
            p.dirty = true;
        }
        return 0;
    }
    if (msg == WM_MOUSEMOVE || down || up) {
        RECT client{};
        if (GetClientRect(hwnd,&client) && client.right > 0 && client.bottom > 0) {
            const float x = GET_X_LPARAM(pos)*1024.f/client.right;
            const float y = GET_Y_LPARAM(pos)*768.f/client.bottom;
            const Frame frame = FrameOnPage();
            const bool inside = frame.Contains(x,y);
            const int id = inside ? At(x-frame.x,y-frame.y) : none;
            if (p.hover != id) { p.hover = id; p.dirty = true; }
            if (down) {
                if (p.open && !inside) {
                    // Let native navigation receive the original down/up pair.
                    Close();
                } else if (p.open || id != none) {
                    p.ownsPress = true;
                    p.pressed = msg == WM_LBUTTONDBLCLK && p.confirm ? none : id;
                    p.dirty = true;
                    return 0;
                }
            }
            if (up && p.ownsPress) {
                const bool execute = id != none && id == p.pressed;
                p.ownsPress = false;
                p.pressed = none;
                if (execute) { Press(id); populated = 0; p.hover = none; }
                else p.focus = -1;
                p.dirty = true;
                return 0;
            }
        }
    }
    return DefSubclassProc(hwnd,msg,key,pos);
}

// The upgrade dialog owns the caption controls. Draw them with its native
// text renderer, including the same font slot and shadow as factory buttons.
using Color = COLORREF;
constexpr Color navy = RGB(2,13,25), line = RGB(25,108,149), cyan = RGB(76,230,255);
constexpr Color white = RGB(255,255,255), muted = RGB(174,212,232), gold = RGB(255,220,101);
constexpr Color green = RGB(181,245,61), red = RGB(255,152,119), dim = RGB(101,139,163);
struct Caption {
    void* control{};
    wstring text;
    int x{}, y{}, width{}, align{};
    Color color{};
};
std::array<Caption,48> captions{};
std::size_t used{};
ui::Bindings api{};

void HideTextItems() noexcept {
    if (!root) return;
    __try {
        for (const auto& item : captions)
            if (auto* control = item.control)
                Field<BYTE>(control,0x162)=Field<BYTE>(control,0x163)=0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
DWORD Argb(Color c) { return D3DCOLOR_XRGB(GetRValue(c),GetGValue(c),GetBValue(c)); }
void ShowTextItems() {
    for (std::size_t i=0;i<captions.size();++i) {
        auto* c=captions[i].control;
        Field<BYTE>(c,0x162)=Field<BYTE>(c,0x163)=i<used ? 1 : 0;
    }
}
struct Vertex { float x,y,z,rhw; DWORD color; };
std::vector<Vertex> geometry;
struct Canvas {
    float left,top,sx,sy;
    void Gradient(int x,int y,int w,int h,Color from,Color to) const {
        if (w<=0 || h<=0) return;
        const float l=left+x*sx,t=top+y*sy,r=l+w*sx,b=t+h*sy;
        const DWORD a=Argb(from),z=Argb(to);
        const Vertex tl{l,t,0,1,a},tr{r,t,0,1,a},bl{l,b,0,1,z},br{r,b,0,1,z};
        geometry.insert(geometry.end(),{tl,tr,bl,bl,tr,br});
    }
    void Box(int x,int y,int w,int h,Color color) const { Gradient(x,y,w,h,color,color); }
    void Label(int x,int y,int w,int h,const wstring& text,Color color,int=14,
               UINT align=DT_LEFT,bool=false) const {
        if (text.empty() || used==captions.size()) return;
        auto& item=captions[used++];
        auto* c=item.control;
        const int ax=(p.open ? panelX-static_cast<int>(Field<float>(root,0x148)) : entryX)+x;
        const int ay=(p.open ? panelY-static_cast<int>(Field<float>(root,0x14C)) : entryY)+y+(h-14)/2;
        const int alignment=align==DT_CENTER?2:align==DT_RIGHT?3:0;
        if (item.text==text && item.color==color && item.width==w && item.align==alignment &&
            item.x==ax && item.y==ay) return;
        item={c,text,ax,ay,w,alignment,color};
        Field<float>(c,0x148)=static_cast<float>(ax);
        Field<float>(c,0x14c)=static_cast<float>(ay);
        Field<float>(c,0x150)=27.f;
        Field<int>(c,0x154)=w;
        Field<int>(c,0x158)=18;
        const auto view=ui::ViewOf(item.text);
        api.text(c,0,&view,0,0,w,16,Argb(color),0xFF000000,0,1,alignment);
        if (api.refresh) api.refresh(c);
    }
    void Button(int id,int x,int y,int w,int h,const wstring& text,bool enabled=true,
                Color accent=cyan,bool primary=false,int=14) const {
        enabled = enabled && (id == closePanel || !p.open || (!p.queued && !p.waiting));
        if (enabled) hits[populated++] = {id,x,y,w,h};
        const bool over = enabled && id==p.hover;
        const bool active = primary && (enabled || p.confirm);
        const bool warm = active && accent==gold;
        const Color edge = over || active ? accent : enabled ? RGB(43,173,216) : RGB(32,69,90);
        Box(x,y,w,h,edge);
        Box(x+1,y+1,w-2,h-2,RGB(1,10,19));
        if (enabled || active) {
            const auto topColor=warm ? RGB(164,104,14) : active||over ? RGB(24,134,188) : RGB(33,72,102);
            const auto lower=warm ? RGB(79,48,5) : active||over ? RGB(1,70,112) : RGB(1,39,65);
            Gradient(x+2,y+2,w-4,h/2-2,topColor,RGB(4,19,31));
            Gradient(x+2,y+h/2,w-4,h-h/2-2,navy,lower);
            Box(x+1,y+1,w-2,1,over?white:RGB(161,207,224));
            Box(x+1,y+h-2,w-2,1,edge);
            if (active) {
                for (int k=0;k<6;++k) Box(x+w-9+k,y+3+k,6-k,1,accent);
            }
        }
        Label(x,y,w,h,text,active||over ? white : enabled ? (accent==gold?gold:white) : dim,14,DT_CENTER);
    }
    void Entries() const {
        for (int i=0;i<2;++i) {
            const int y=i*46;
            const auto color=i?gold:cyan;
            Button(i?charge:use,0,y,entryW,40,L"",true,color,true);
            Label(9,y,38,40,i?L"G 币":L"EXP",color,14,DT_CENTER);
            Label(44,y,146,40,i?L"填充空经验罐":L"批量使用经验罐",white,14,DT_CENTER);
            Label(189,y,21,40,L"〉",color,14,DT_CENTER);
        }
    }
    void DrawPanel() const {
        const Color accent = p.fill ? gold : cyan;
        const bool full = !Need(p.stock,cap);
        Gradient(0,0,width,height,RGB(118,217,253),RGB(16,88,135));
        Box(1,1,width-2,height-2,navy);
        Gradient(3,3,width-6,height-6,RGB(11,51,82),RGB(1,11,20));
        for (int y=60;y<height-6;y+=5) Box(4,y,width-8,1,RGB(7,34,57));
        Gradient(3,3,width-6,17,RGB(69,171,220),RGB(21,98,147));
        Gradient(3,20,width-6,22,RGB(13,78,128),RGB(2,40,74));
        Box(4,5,width-8,1,RGB(180,230,254));
        Box(3,42,width-6,1,cyan);
        for (int i=0;i<3;++i)
            for (int k=0;k<14;++k) Box(13+7*i+k/2,29-k,4,1,accent);
        Label(48,7,150,31,p.confirm ? (p.fill?L"确认填充":L"确认使用") : L"经验罐",white,21,DT_LEFT,true);
        if (p.ready) Label(192,8,212,28,Num(p.stock.gb)+L"  G 币",gold,16,DT_RIGHT,true);
        Button(closePanel,420,8,32,28,L"×",true,muted,false,20);
        Button(use,20,53,213,34,L"批量使用",!p.confirm,cyan,!p.fill);
        Button(charge,239,53,213,34,L"G 币填充",!p.confirm,gold,p.fill);
        if (!p.ready) {
            Label(20,191,432,55,p.note.empty()?L"正在读取机体与库存…":p.note,muted,15,DT_CENTER);
            if (!p.waiting && !p.queued) Button(reload,166,258,140,34,L"刷新");
            return;
        }
        Stock after = p.stock;
        const auto result = Preview(after,p.Mode(),p.counts);
        const int value = Total(p.counts);
        const bool valid = result == Result::ok;
        if (p.fill) {
            Label(20,98,200,34,L"1 G 币  =  1 EXP",gold,16,DT_LEFT,true);
            Label(205,98,247,34,L"按整罐填充，满罐存入道具栏",muted,13,DT_RIGHT);
        } else if (full) {
            Label(20,98,432,34,p.stock.rental ? L"限时机体无法使用经验罐" : L"已达到普通等级上限，EX 需通过活动开启",muted);
        } else {
            Label(20,98,68,34,L"目标等级",muted);
            Button(down,96,100,32,30,L"-",!p.confirm && p.target>p.stock.level+1);
            Label(129,98,68,34,p.target ? L"Lv."+Num(p.target) : L"手动",white,15,DT_CENTER,true);
            Button(up,198,100,32,30,L"+",!p.confirm && p.target<cap);
            Button(next,246,100,90,30,L"升一级",!p.confirm);
            Button(maximum,343,100,109,30,L"升满  Lv.12",!p.confirm);
        }
        Label(20,139,90,23,L"每罐经验",muted,12);
        Label(116,139,113,23,p.fill?L"空罐  /  满罐":L"满罐库存",muted,12,DT_CENTER);
        Label(229,139,223,23,p.fill?L"填充数量":L"使用数量",muted,12,DT_CENTER);
        for (int i=0;i<4;++i) {
            const int y = 166+i*44, id = firstRow+i*4;
            const int n = p.counts[i], max = p.Available(i);
            const bool can = !p.confirm && max>0;
            const Color stripe[] = {RGB(95,203,247),RGB(114,231,182),RGB(178,150,250),gold};
            Box(20,y,432,40,n ? RGB(16,51,74) : RGB(12,34,54));
            Box(20,y,3,40,stripe[i]);
            Label(35,y,90,39,Num(sizes[i]),stripe[i],17,DT_LEFT,true);
            Label(112,y,114,39,(p.fill?Num(p.stock.empty[i])+L"  /  ":L"")+Num(p.stock.full[i]),
                  max ? white : muted,14,DT_CENTER);
            Button(id,234,y+5,31,30,L"-",can && n>0,accent);
            if (p.confirm) Label(269,y+5,74,30,Num(n),n?white:dim,16,DT_CENTER,true);
            else Button(id+1,269,y+5,74,30,Num(n),can,p.focus==i?white:accent,p.focus==i,16);
            Button(id+2,347,y+5,31,30,L"+",can && n<max,accent);
            Button(id+3,385,y+5,61,30,L"最大",can,accent,false,13);
        }
        Box(20,350,432,1,line);
        const auto lv = [](int level){return level == 13 ? wstring(L"EX") : L"Lv."+Num(level);};
        if (p.fill) {
            Label(20,359,190,30,L"花费  "+Num(value)+L" G 币",gold,16,DT_LEFT,true);
            Label(196,359,256,30,L"余额  "+Num(p.stock.gb)+L"  →  "+Num(after.gb),white,14,DT_RIGHT);
        } else {
            Label(20,356,180,30,lv(p.stock.level)+L"  →  "+lv(after.level),white,17,DT_LEFT,true);
            if (after.level<=cap) {
                const int cost = after.costs[after.level-1];
                Label(187,356,265,30,Num(after.exp)+L" / "+Num(cost)+L" EXP",white,14,DT_RIGHT);
                Box(20,389,432,5,line);
                Box(20,389,MulDiv((std::min)(after.exp,cost),432,cost),5,green);
            }
        }
        wstring status;
        Color color = muted;
        if (p.waiting || p.queued) status = L"正在等待服务器确认…";
        else if (!p.note.empty()) { status = p.note; color = status.find(L"成功")!=wstring::npos ? green : gold; }
        else if (!value) status = p.fill ? L"选择空罐数量，确认前不会扣款" :
                                       full ? L"可切换到 G 币填充，提前储备经验罐" : L"点击数量输入数字，或按目标等级自动配罐";
        else if (!valid) { status = Error(result); color = red; }
        else {
            status = (p.confirm?L"确认":L"已选 ")+wstring(!p.confirm?L"":p.fill?L"填充 ":L"使用 ")+Num(Count())+
                     L" 罐    ·    "+Num(value)+L" EXP"+(p.confirm?L" ？":L"");
            color = p.confirm ? accent : white;
        }
        Label(20,399,432,30,status,color,14);
        Button(p.confirm?back:clear,20,439,123,39,p.confirm?L"返回修改":L"清空",true,muted);
        Button(accept,151,439,301,39,p.confirm ? (p.fill ? L"确认支付  "+Num(value)+L" G 币" : L"确认使用  "+Num(Count())+L" 罐") :
               (p.fill ? L"核对填充费用" : L"核对使用数量"),valid,accent,true,15);
    }
};


} // namespace

bool Attach(void* page,const ui::Bindings& bindings,void* const* nativeModalManager) {
    Detach();
    modalManager=nativeModalManager;
    api=bindings;
    if (!page || !api.add || !api.find || !api.text) return false;
    for (std::size_t i=0;i<captions.size();++i) {
        const wstring key=L"ExpCaption"+to_wstring(i);
        const auto name=ui::ViewOf(key);
        auto* c=api.find(page,&name,4);
        if (!c) {
            api.add(page,&name,0,0,432,18,0);
            c=api.find(page,&name,4);
        }
        if (!c || Field<void*>(c,0)!=api.button_vtable || Field<void*>(c,0x15c)!=page) return false;
        Field<BYTE>(c,0x162)=Field<BYTE>(c,0x163)=0;
        Field<BYTE>(c,0x167)=Field<BYTE>(c,0x168)=0;
        captions[i].control=c;
    }
    root=page;
    Close();
    return true;
}
bool Open() { return p.open && PageResting() && !NativeModalOpen(); }
void Close() {
    ++p.view;
    Reset();
    p.open = p.ready = p.queued = false;
    p.lastDraw = 0;
    populated = 0;
    p.hover = p.pressed = none;
    HideTextItems();
}
void Detach() {
    root = nullptr;
    modalManager = nullptr;
    captions = {};
    p.uid = 0;
    p.ownsPress = false;
    Close();
}

void Page(std::uint64_t uid, friend_unit_gift::ClientExtensionSendFn send,
          friend_unit_gift::ClientExtensionStateFn state, Update onUpdate) {
    if (!root) uid=0;
    if (p.open && (!PageResting() || NativeModalOpen())) Close();
    if (uid != p.uid) {
        Close();
        p.uid = uid;
        p.lastDraw = 0;
        if (uid) p.queued = true;
    }
    sender = send;
    transport = state;
    update = onUpdate;
    if (!uid || !p.queued || !sender || !transport || transport() != 1 || p.waiting) return;
    Request r{};
    r.before.uid = uid;
    if (p.confirm) {
        if (!p.ready || uid != p.stock.uid) { Close(); return; }
        r.before = p.stock;
        r.action = p.Mode();
        r.counts = p.counts;
    }
    std::uint8_t buf[requestBytes]{};
    xp::Write(buf,r);
    p.sent = r;
    p.sentView = p.view;
    p.waiting = true;
    p.queued = false;
    if (!sender(static_cast<std::uint16_t>(Command::experience),buf,sizeof(buf),Received,nullptr)) {
        p.waiting = false;
        p.ready = false;
        p.note = L"连接忙，请刷新重试";
    }
    p.dirty = true;
}

void BindInput(void* handle) {
    const auto hwnd = static_cast<HWND>(handle);
    if (window == hwnd || !hwnd || GetWindowThreadProcessId(hwnd,nullptr) != GetCurrentThreadId()) return;
    if (window) RemoveWindowSubclass(window,Input,hook);
    window = SetWindowSubclass(hwnd,Input,hook,0) ? hwnd : nullptr;
}

void Draw(IDirect3DDevice9* device,void* page,void*) {
    if (!root || root!=page) return;
    if (!p.uid || !window || !device || !PageVisible() || NativeModalOpen()) {
        p.lastDraw=0;
        HideTextItems();
        return;
    }
    D3DVIEWPORT9 v{};
    if (FAILED(device->GetViewport(&v)) || !v.Width || !v.Height) return;
    const float sx=v.Width/1024.f, sy=v.Height/768.f;
    const auto frame=FrameOnPage();
    const float x=v.X+frame.x*sx-.5f, y=v.Y+frame.y*sy-.5f;
    static Canvas c{};
    if (p.dirty || c.left!=x || c.top!=y || c.sx!=sx || c.sy!=sy) {
        used=0;
        populated=0;
        geometry.clear();
        c={x,y,sx,sy};
        if (p.open) c.DrawPanel(); else c.Entries();
        p.dirty=false;
    }
    IDirect3DStateBlock9* save{};
    if (FAILED(device->CreateStateBlock(D3DSBT_ALL,&save))) return;
    IDirect3DVertexBuffer9* stream{};
    UINT offset{},stride{};
    const bool restore=SUCCEEDED(device->GetStreamSource(0,&stream,&offset,&stride));
    device->SetPixelShader(nullptr);
    device->SetVertexShader(nullptr);
    device->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE);
    device->SetTexture(0,nullptr);
    device->SetTexture(1,nullptr);
    for (auto state : {D3DRS_ZENABLE,D3DRS_ZWRITEENABLE,D3DRS_ALPHATESTENABLE,D3DRS_ALPHABLENDENABLE,
            D3DRS_LIGHTING,D3DRS_FOGENABLE,D3DRS_STENCILENABLE,D3DRS_SCISSORTESTENABLE,D3DRS_SRGBWRITEENABLE})
        device->SetRenderState(state,FALSE);
    device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE,15);
    device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
    device->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
    device->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);
    device->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_DIFFUSE);
    device->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);
    const auto hr=device->DrawPrimitiveUP(D3DPT_TRIANGLELIST,static_cast<UINT>(geometry.size()/3),
                                           geometry.data(),sizeof(Vertex));
    save->Apply();
    save->Release();
    if (restore) device->SetStreamSource(0,stream,offset,stride);
    if (stream) stream->Release();
    if (SUCCEEDED(hr)) {
        p.lastDraw=GetTickCount64();
        ShowTextItems();
    }
}
} // namespace sdgo::oc_custom::client::experience
