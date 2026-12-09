#include "planet/win32_dialogs.hpp"
#include "planet/state.hpp"
#include "win32_controls.hpp"
#include <commctrl.h>
#include <cmath>
#include <stdexcept>

namespace planet {
SlotInfo describeSlot(const std::filesystem::path& directory,unsigned slot) {
    const auto path=slotPath(directory,slot);auto backup=path;backup+=L".bak";
    SlotInfo info;info.available=std::filesystem::is_regular_file(path) || std::filesystem::is_regular_file(backup);
    if(const auto meta=readSaveMetadata(path)) {
        const auto ticks=meta->savedAt*10000000ULL+116444736000000000ULL;
        FILETIME ft{static_cast<DWORD>(ticks),static_cast<DWORD>(ticks>>32)};
        SYSTEMTIME utc{},local{};FileTimeToSystemTime(&ft,&utc);SystemTimeToTzSpecificLocalTime(nullptr,&utc,&local);
        wchar_t date[40]{};swprintf_s(date,L"%02u.%02u.%04u %02u:%02u",local.wDay,local.wMonth,local.wYear,local.wHour,local.wMinute);
        info.description=std::wstring(date)+L"   Seed "+std::to_wstring(meta->seed);
    } else info.description=info.available ? L"Файл повреждён или несовместим" : L"Пусто";
    return info;
}
namespace {
enum class Screen {Main,Pause,Saves};
constexpr int heading=1000,seedLabel=1001,seedEditId=1002,first=1010,second=1011,third=1012,back=1013,slotButton=1020;
constexpr COLORREF paper=RGB(243,245,236),ink=RGB(28,48,41),green=RGB(36,78,59),border=RGB(155,171,153);
struct Menu {
    explicit Menu(Screen initial):screen(initial) {}
    Screen screen;
    std::uint64_t seed=42;
    std::function<void(std::uint64_t)> remember;
    std::filesystem::path saves;
    std::function<void(unsigned)> load;
    HFONT titleFont=nullptr,buttonFont=nullptr;
    HBRUSH background=CreateSolidBrush(paper);
    std::vector<std::uint32_t> globe;
    ~Menu() {DeleteObject(titleFont);DeleteObject(buttonFont);DeleteObject(background);}
};
constexpr int globeSize=480;
void paintGlobe(HWND window,HDC dc,Menu& menu) {
    RECT area{};GetClientRect(window,&area);
    if(area.right<640) return;
    if(menu.globe.empty()) {
        menu.globe.resize(globeSize*globeSize);
        const Noise noise(5163);
        for(int y=0;y<globeSize;++y) for(int x=0;x<globeSize;++x) {
            const double u=(2.*x+1-globeSize)/globeSize,v=(globeSize-2.*y-1)/globeSize,r=u*u+v*v;
            int red=243,g=245,b=236;
            if(r<1) {
                const double z=std::sqrt(1-r);
                const Vec3 p{.94*u+.342*v,-.342*u+.94*v,z};
                const double h=noise.fbm(p*3.1+Vec3{2,-4,7},4);
                const double contour=std::abs(std::remainder(h,.085));
                const double line=(1-smoothstep(.002,.012,contour))*(h>0 ? 17 : 8);
                const double lat=std::asin(clamp(p.y,-1.,1.)),lon=std::atan2(p.x,p.z);
                const double meridian=std::min(std::abs(std::remainder(lat,pi/9)),std::abs(std::remainder(lon,pi/9))*std::cos(lat));
                const double shade=8*z+3*v-line-(1-smoothstep(.001,.005,meridian))*11;
                const double land=smoothstep(-.012,.012,h);
                red=static_cast<int>(mix(194.,142.,land)+shade+20*h);
                g=static_cast<int>(mix(215.,174.,land)+shade+16*h);
                b=static_cast<int>(mix(208.,145.,land)+shade+12*h);
            }
            menu.globe[static_cast<std::size_t>(y*globeSize+x)]=static_cast<unsigned>((red<<16)|(g<<8)|b);
        }
    }
    const int diameter=std::min(static_cast<int>(area.right*.64),static_cast<int>(area.bottom*1.04));
    BITMAPINFO bitmap{};auto& h=bitmap.bmiHeader;h.biSize=sizeof(h);h.biWidth=globeSize;h.biHeight=-globeSize;
    h.biPlanes=1;h.biBitCount=32;h.biCompression=BI_RGB;
    SetStretchBltMode(dc,HALFTONE);SetBrushOrgEx(dc,0,0,nullptr);
    StretchDIBits(dc,area.right-diameter*9/10,(area.bottom-diameter)/2,diameter,diameter,0,0,globeSize,globeSize,
                  menu.globe.data(),&bitmap,DIB_RGB_COLORS,SRCCOPY);
}
void layoutMain(HWND d) {
    RECT r{};GetClientRect(d,&r);
    RECT units{0,0,168,24};MapDialogRect(d,&units);
    const int width=std::min<int>(units.right,r.right-48),button=units.bottom;
    const int x=std::max(24L,r.right/14),gap=std::max(6,button/5);
    const int bottom=std::min<LONG>(r.bottom-gap,r.bottom*88/100);
    const int y=bottom-4*button-4*gap;
    MoveWindow(GetDlgItem(d,heading),x,std::max(8,std::min<int>(r.bottom/6,y-2*button)),width+20,button*2,TRUE);
    MoveWindow(GetDlgItem(d,seedLabel),x,y-button*2/3,width,button*2/3,TRUE);
    MoveWindow(GetDlgItem(d,seedEditId),x,y,width,button,TRUE);
    for(int i=0;i<3;++i) MoveWindow(GetDlgItem(d,first+i),x,y+(i+1)*(button+gap)+gap,width,button,TRUE);
    InvalidateRect(d,nullptr,TRUE);
}
void drawButton(const DRAWITEMSTRUCT& item) {
    const bool primary=item.CtlID==first,disabled=(item.itemState&ODS_DISABLED)!=0,pressed=(item.itemState&ODS_SELECTED)!=0;
    const COLORREF fill=disabled ? paper : primary ? (pressed ? RGB(22,59,43) : green) : (pressed ? RGB(213,225,209) : RGB(250,251,246));
    auto brush=CreateSolidBrush(fill);FillRect(item.hDC,&item.rcItem,brush);DeleteObject(brush);
    brush=CreateSolidBrush(primary ? green : border);FrameRect(item.hDC,&item.rcItem,brush);DeleteObject(brush);
    RECT rect=item.rcItem;rect.left+=12;rect.right-=6;
    wchar_t text[150]{};GetWindowTextW(item.hwndItem,text,150);
    auto font=SelectObject(item.hDC,reinterpret_cast<HFONT>(SendMessageW(item.hwndItem,WM_GETFONT,0,0)));
    SetBkMode(item.hDC,TRANSPARENT);SetTextColor(item.hDC,disabled ? RGB(104,117,107) : primary ? RGB(255,255,255) : ink);
    DrawTextW(item.hDC,text,-1,&rect,DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
    SelectObject(item.hDC,font);
    if(item.itemState&ODS_FOCUS) {auto focus=item.rcItem;InflateRect(&focus,-4,-4);DrawFocusRect(item.hDC,&focus);}
}
LRESULT CALLBACK seedEdit(HWND window,UINT msg,WPARAM key,LPARAM lp,UINT_PTR id,DWORD_PTR) {
    if(msg==WM_KEYDOWN && key=='A' && (GetKeyState(VK_CONTROL)&0x8000)) {SendMessageW(window,EM_SETSEL,0,-1);return 0;}
    if(msg==WM_CHAR && key==1) return 0;
    if(msg==WM_NCDESTROY) RemoveWindowSubclass(window,seedEdit,id);
    return DefSubclassProc(window,msg,key,lp);
}
INT_PTR showMenu(HWND owner,Menu& menu);
void buildMenu(HWND d,Menu& m) {
    const auto type=m.screen;
    SetWindowTextW(d,type==Screen::Main ? L"PlanetLab — Главное меню" : type==Screen::Pause ? L"PlanetLab — Пауза" : L"PlanetLab — Загрузить игру");
    HDC dc=GetDC(d);const int dpi=GetDeviceCaps(dc,LOGPIXELSY);ReleaseDC(d,dc);
    const auto font=[dpi](int pt,int weight) {return CreateFontW(-MulDiv(pt,dpi,72),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");};
    m.titleFont=font(type==Screen::Main ? 37 : 22,FW_SEMIBOLD);m.buttonFont=font(11,FW_NORMAL);
    const auto title=dialogControl(d,L"STATIC",type==Screen::Saves ? L"Загрузить игру" : L"PlanetLab",
        type==Screen::Pause ? SS_CENTER : SS_LEFT,heading,20,12,type==Screen::Pause ? 202 : 270,34);
    SendMessageW(title,WM_SETFONT,reinterpret_cast<WPARAM>(m.titleFont),TRUE);
    const auto button=[&](int id,const wchar_t* text,int x,int y,int w,int h) {
        auto b=dialogControl(d,L"BUTTON",text,WS_TABSTOP|BS_OWNERDRAW,id,x,y,w,h);
        SendMessageW(b,WM_SETFONT,reinterpret_cast<WPARAM>(m.buttonFont),TRUE);return b;
    };
    if(type==Screen::Main) {
        dialogControl(d,L"STATIC",L"Seed",SS_LEFT,seedLabel,0,0,100,16);
        auto edit=dialogControl(d,L"EDIT",std::to_wstring(m.seed).c_str(),WS_TABSTOP|ES_AUTOHSCROLL,seedEditId,0,0,160,20);
        SendMessageW(edit,WM_SETFONT,reinterpret_cast<WPARAM>(m.buttonFont),TRUE);
        SendMessageW(edit,EM_SETLIMITTEXT,64,0);SetWindowSubclass(edit,seedEdit,1,0);
        button(first,L"Создать мир",0,0,160,22);button(second,L"Загрузить игру",0,0,160,22);button(third,L"Выход из игры",0,0,160,22);
        RECT r{};SystemParametersInfoW(SPI_GETWORKAREA,0,&r,0);
        const auto layout=defaultWindowLayout(r.left,r.top,r.right-r.left,r.bottom-r.top);
        SetWindowPos(d,nullptr,layout.x,layout.y,layout.width,layout.height,SWP_NOZORDER);
        layoutMain(d);SetFocus(edit);SendMessageW(edit,EM_SETSEL,0,-1);
    } else if(type==Screen::Pause) {
        button(first,L"Продолжить игру",20,56,202,27);button(second,L"Настройки",20,90,202,27);
        button(third,L"Выход в главное меню",20,124,202,27);SetFocus(GetDlgItem(d,first));
    } else {
        for(unsigned i=0;i<saveSlotCount;++i) {
            const auto info=describeSlot(m.saves,i);
            const auto name=i<manualSlotCount ? L"Слот "+std::to_wstring(i+1) : i==quickSlot ? std::wstring(L"Быстрый слот") : std::wstring(L"Автосохранение");
            std::wstring text=name+L"     "+info.description;
            EnableWindow(button(slotButton+static_cast<int>(i),text.c_str(),18,54+23*static_cast<int>(i),306,21),info.available);
        }
        button(back,L"Назад",18,248,112,23);SetFocus(GetDlgItem(d,back));
    }
    if(const HWND owner=GetWindow(d,GW_OWNER)) {
        RECT parent{},r{};GetWindowRect(owner,&parent);GetWindowRect(d,&r);
        MONITORINFO monitor{sizeof(MONITORINFO),{},{},0};
        if(GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&monitor)) {
            const auto& work=monitor.rcWork;const LONG w=r.right-r.left,h=r.bottom-r.top;
            const auto x=clamp((parent.left+parent.right-w)/2,work.left,std::max(work.left,work.right-w));
            const auto y=clamp((parent.top+parent.bottom-h)/2,work.top,std::max(work.top,work.bottom-h));
            SetWindowPos(d,nullptr,x,y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        }
    }
}
INT_PTR CALLBACK menuProc(HWND d,UINT msg,WPARAM wp,LPARAM lp) {
    auto* m=reinterpret_cast<Menu*>(GetWindowLongPtrW(d,DWLP_USER));
    try {
        if(msg==WM_INITDIALOG) {m=reinterpret_cast<Menu*>(lp);SetWindowLongPtrW(d,DWLP_USER,lp);buildMenu(d,*m);return FALSE;}
        if(!m) return FALSE;
        if(msg==WM_CTLCOLORDLG || msg==WM_CTLCOLORSTATIC) {
            auto dc=reinterpret_cast<HDC>(wp);SetBkColor(dc,paper);SetTextColor(dc,ink);return reinterpret_cast<INT_PTR>(m->background);
        }
        if(msg==WM_ERASEBKGND && m->screen==Screen::Main) {
            const auto dc=reinterpret_cast<HDC>(wp);RECT r{};GetClientRect(d,&r);FillRect(dc,&r,m->background);paintGlobe(d,dc,*m);return TRUE;
        }
        if(msg==WM_SIZE && m->screen==Screen::Main && GetDlgItem(d,third)) {layoutMain(d);return TRUE;}
        if(msg==WM_GETMINMAXINFO && m->screen==Screen::Main) {reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize={440,420};return TRUE;}
        if(msg==WM_DRAWITEM) {drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(lp));return TRUE;}
        if(msg!=WM_COMMAND && msg!=WM_CLOSE) return FALSE;
        int id=msg==WM_CLOSE ? IDCANCEL : LOWORD(wp);
        if(msg==WM_COMMAND && HIWORD(wp)!=BN_CLICKED) return FALSE;
        if(id==IDOK) {const auto focus=GetDlgCtrlID(GetFocus());id=focus>=first ? focus : first;}
        if(m->screen==Screen::Main) {
            if(id!=first && id!=second && id!=third && id!=IDCANCEL) return FALSE;
            wchar_t buf[66]{};GetDlgItemTextW(d,seedEditId,buf,66);
            const std::wstring value=buf;
            const auto seed=value.find_first_not_of(L"0123456789")==value.npos ? parseSeed(std::string(value.begin(),value.end())) : std::nullopt;
            if(id==first && !seed) {
                MessageBoxW(d,L"Введите целое число от 0 до 18446744073709551615.",L"PlanetLab — Seed",MB_OK|MB_ICONWARNING);
                SetFocus(GetDlgItem(d,seedEditId));SendDlgItemMessageW(d,seedEditId,EM_SETSEL,0,-1);return TRUE;
            }
            if(seed) {
                try {m->remember(*seed);}
                catch(const std::exception& e) {
                    if(id!=third && id!=IDCANCEL) throw;
                    dialogError(d,e);
                }
            }
            if(id==second) {
                Menu saves(Screen::Saves);saves.saves=m->saves;saves.load=m->load;
                if(showMenu(d,saves)!=IDOK) return TRUE;
            }
            EndDialog(d,id);return TRUE;
        }
        if(m->screen==Screen::Saves && id>=slotButton && id<slotButton+static_cast<int>(saveSlotCount)) {
            m->load(static_cast<unsigned>(id-slotButton));EndDialog(d,IDOK);return TRUE;
        }
        if(id==IDCANCEL || id==back || (m->screen==Screen::Pause && id>=first && id<=third)) {EndDialog(d,id);return TRUE;}
    } catch(const std::exception& e) {dialogError(d,e);if(msg==WM_INITDIALOG) EndDialog(d,IDCANCEL);return TRUE;}
    return FALSE;
}
LRESULT CALLBACK pauseKeyFilter(int code,WPARAM wp,LPARAM lp) {
    if(code==MSGF_DIALOGBOX) {
        const auto& msg=*reinterpret_cast<const MSG*>(lp);
        if(msg.message==WM_KEYDOWN && msg.wParam==VK_ESCAPE && (msg.lParam&(1LL<<30))) return 1;
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}
INT_PTR showMenu(HWND owner,Menu& m) {
    const bool main=m.screen==Screen::Main,slots=m.screen==Screen::Saves;
    const DWORD style=(main ? WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN : WS_POPUP|DS_MODALFRAME|DS_CENTER) | DS_SETFONT;
    const auto layout=dialogTemplate(style,static_cast<short>(main ? 500 : slots ? 342 : 242),static_cast<short>(main ? 340 : slots ? 286 : 170));
    const auto filter=m.screen==Screen::Pause ? SetWindowsHookExW(WH_MSGFILTER,pauseKeyFilter,nullptr,GetCurrentThreadId()) : nullptr;
    const auto result=DialogBoxIndirectParamW(GetModuleHandleW(nullptr),reinterpret_cast<const DLGTEMPLATE*>(layout.data()),owner,menuProc,reinterpret_cast<LPARAM>(&m));
    if(filter) UnhookWindowsHookEx(filter);
    if(result==-1) throw std::runtime_error("Cannot open PlanetLab menu");
    return result;
}
}
MainChoice mainMenu(std::uint64_t seed,const std::function<void(std::uint64_t)>& remember,const std::filesystem::path& saves,const std::function<void(unsigned)>& load) {
    Menu m(Screen::Main);m.seed=seed;m.remember=remember;m.saves=saves;m.load=load;
    const auto result=showMenu(nullptr,m);
    return result==first ? MainChoice::Create : result==second ? MainChoice::Load : MainChoice::Exit;
}
PauseChoice pauseMenu(HWND owner) {
    Menu m(Screen::Pause);const auto result=showMenu(owner,m);
    return result==second ? PauseChoice::Settings : result==third ? PauseChoice::Main : PauseChoice::Resume;
}
}
