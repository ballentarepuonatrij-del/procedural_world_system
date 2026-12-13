#include "planet/win32_dialogs.hpp"
#include "planet/state.hpp"
#include "win32_controls.hpp"
#include <commctrl.h>
#include <shlobj.h>
#include <cstring>
#include <stdexcept>
#include <sstream>
#include <vector>

namespace planet {
std::vector<WORD> dialogTemplate(DWORD style,short width,short height) {
    const DLGTEMPLATE header{style,0,0,0,0,width,height};
    std::vector<WORD> data((sizeof(header)+1)/2);std::memcpy(data.data(),&header,sizeof(header));
    data.insert(data.end(),{0,0,0,10});
    for(wchar_t ch:std::wstring(L"Segoe UI")) data.push_back(static_cast<WORD>(ch));
    data.push_back(0);return data;
}
HWND dialogControl(HWND parent,const wchar_t* type,const wchar_t* text,DWORD style,int id,int x,int y,int width,int height) {
    RECT r{x,y,x+width,y+height};MapDialogRect(parent,&r);
    HWND result=CreateWindowExW(type==std::wstring_view(L"EDIT") ? WS_EX_CLIENTEDGE : 0,type,text,
        WS_CHILD|WS_VISIBLE|style,r.left,r.top,r.right-r.left,r.bottom-r.top,parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
    if(!result) throw std::runtime_error("Cannot create dialog control");
    SendMessageW(result,WM_SETFONT,SendMessageW(parent,WM_GETFONT,0,0),TRUE);return result;
}
void dialogError(HWND parent,const std::exception& error) {
    const auto bytes=error.what();const int size=MultiByteToWideChar(CP_UTF8,0,bytes,-1,nullptr,0);
    std::wstring reason(static_cast<std::size_t>(size),L'\0');
    if(size) MultiByteToWideChar(CP_UTF8,0,bytes,-1,reason.data(),size);
    const auto message=L"Не удалось выполнить действие.\n\n"+reason;
    MessageBoxW(parent,message.c_str(),L"PlanetLab — Ошибка",MB_OK|MB_ICONERROR);
}
namespace {
constexpr int moduleId=100,gridId=moduleId+moduleCount,volumeId=gridId+1,volumeTextId=gridId+2,interfaceId=gridId+3,skyId=gridId+4,shadowsId=gridId+5;
constexpr int gammaId=220,brightnessId=221,gammaTextId=222,brightnessTextId=223,soundId=225,resetId=226,tabId=300,statusId=301,saveId=400,loadId=420,slotTextId=440,loadedResult=10,experimentResult=11;
constexpr int groupId=470,timeId=471,timeTextId=472,clearExperimentsId=473,experimentId=500;
constexpr int crosshairId=227,surfaceInfoId=228;
constexpr int experimentPage=6;
constexpr int moduleRows=(moduleCount+1)/2;
struct DialogData {
    Preferences preferences;
    bool previewPending=false;
    std::vector<std::wstring> groups;
    std::vector<double> rates;
    SettingsActions actions;
    std::vector<std::pair<HWND,int>> pages;
};
Preferences readControls(HWND dialog,const DialogData& data) {
    auto next=data.preferences;
    for(unsigned i=0;i<moduleCount;++i) next.modules.set(static_cast<Module>(i),IsDlgButtonChecked(dialog,moduleId+static_cast<int>(i))==BST_CHECKED);
    next.grid=IsDlgButtonChecked(dialog,gridId)==BST_CHECKED;
    next.interfaceVisible=IsDlgButtonChecked(dialog,interfaceId)==BST_CHECKED;
    next.crosshair=IsDlgButtonChecked(dialog,crosshairId)==BST_CHECKED;
    next.surfaceInfo=IsDlgButtonChecked(dialog,surfaceInfoId)==BST_CHECKED;
    next.sky=IsDlgButtonChecked(dialog,skyId)==BST_CHECKED;next.shadows=IsDlgButtonChecked(dialog,shadowsId)==BST_CHECKED;
    next.volume=static_cast<unsigned>(SendDlgItemMessageW(dialog,volumeId,TBM_GETPOS,0,0));
    next.gamma=static_cast<unsigned>(SendDlgItemMessageW(dialog,gammaId,TBM_GETPOS,0,0));
    next.brightness=static_cast<unsigned>(SendDlgItemMessageW(dialog,brightnessId,TBM_GETPOS,0,0));return next;
}
void sliderLabels(HWND dialog) {
    for(const auto& [slider,label]:std::array{std::pair{volumeId,volumeTextId},std::pair{gammaId,gammaTextId},std::pair{brightnessId,brightnessTextId}}) {
        const auto value=SendDlgItemMessageW(dialog,slider,TBM_GETPOS,0,0);
        const auto text=slider==gammaId ? std::to_wstring(value/100)+L","+(value%100<10 ? L"0" : L"")+std::to_wstring(value%100) : std::to_wstring(value)+L" %";
        SetDlgItemTextW(dialog,label,text.c_str());
    }
}
double timeValue(HWND d,const DialogData& data) {
    return data.rates.at(static_cast<std::size_t>(SendDlgItemMessageW(d,timeId,TBM_GETPOS,0,0)));
}
void timeLabel(HWND d,const DialogData& data) {
    std::wostringstream label;label<<timeValue(d,data)<<L" ×";SetDlgItemTextW(d,timeTextId,label.str().c_str());
}
void timeRange(HWND d,DialogData& data,double selected) {
    const double limit=data.actions.maximumTimeScale(readControls(d,data).modules);
    selected=clamp(selected,1.,limit);data.rates={1.,selected,limit};
    for(double v:{2.,4.,8.,16.,32.,64.,120.,240.,600.,1800.,3600.,10800.,21600.,43200.}) if(v<limit) data.rates.push_back(v);
    std::sort(data.rates.begin(),data.rates.end());data.rates.erase(std::unique(data.rates.begin(),data.rates.end()),data.rates.end());
    SendDlgItemMessageW(d,timeId,TBM_SETRANGE,TRUE,MAKELPARAM(0,data.rates.size()-1));
    SendDlgItemMessageW(d,timeId,TBM_SETPOS,TRUE,std::find(data.rates.begin(),data.rates.end(),selected)-data.rates.begin());
    EnableWindow(GetDlgItem(d,timeId),data.rates.size()>1);timeLabel(d,data);
}
void requestPreview(HWND dialog,DialogData& data) {
    // Coalesce slider input instead of rendering once per queued mouse/key event.
    if(!data.previewPending) {
        if(!SetTimer(dialog,1,50,nullptr)) throw std::runtime_error("Cannot schedule settings preview");
        data.previewPending=true;
    }
}
void page(HWND dialog,const DialogData& data) {
    const int current=TabCtrl_GetCurSel(GetDlgItem(dialog,tabId));
    const auto group=static_cast<std::size_t>(SendDlgItemMessageW(dialog,groupId,CB_GETCURSEL,0,0));
    for(const auto& [window,index]:data.pages) {
        bool visible=index==current;
        const int id=GetDlgCtrlID(window);
        if(visible && index==experimentPage && id>=experimentId && id<experimentId+static_cast<int>(data.actions.experiments.size()))
            visible=group<data.groups.size() && data.actions.experiments[static_cast<std::size_t>(id-experimentId)].group==data.groups[group];
        ShowWindow(window,visible ? SW_SHOWNA : SW_HIDE);
    }
    SetDlgItemTextW(dialog,statusId,current==experimentPage ? L"Выбор опыта применит настройки и вернёт в мир." : L"ОК сохраняет настройки. Отмена отменяет предпросмотр.");
    RedrawWindow(dialog,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
}
void refreshSlots(HWND dialog,const DialogData& data) {
    for(unsigned i=0;i<saveSlotCount;++i) {
        const auto info=data.actions.slot(i);
        SetDlgItemTextW(dialog,slotTextId+static_cast<int>(i),info.description.c_str());
        EnableWindow(GetDlgItem(dialog,loadId+static_cast<int>(i)),info.available);
    }
}
INT_PTR CALLBACK procedure(HWND dialog,UINT message,WPARAM wParam,LPARAM lParam) {
    auto* data=reinterpret_cast<DialogData*>(GetWindowLongPtrW(dialog,DWLP_USER));
    try {
        if(message==WM_INITDIALOG) {
            data=reinterpret_cast<DialogData*>(lParam);SetWindowLongPtrW(dialog,DWLP_USER,reinterpret_cast<LONG_PTR>(data));
            SetWindowTextW(dialog,L"PlanetLab — Настройки");
            const auto tab=dialogControl(dialog,WC_TABCONTROLW,L"",WS_TABSTOP|WS_CLIPSIBLINGS,tabId,8,8,424,272);
            constexpr std::array titles{L"Звук",L"Графика",L"Модули",L"Интерфейс",L"Управление",L"Сохранения",L"Опытные"};
            for(unsigned i=0;i<titles.size();++i) {TCITEMW item{};item.mask=TCIF_TEXT;item.pszText=const_cast<wchar_t*>(titles[i]);SendMessageW(tab,TCM_INSERTITEMW,i,reinterpret_cast<LPARAM>(&item));}
            const auto add=[&](int p,const wchar_t* type,const wchar_t* text,DWORD style,int id,int x,int y,int w,int h) {
                const auto window=dialogControl(dialog,type,text,style,id,x,y,w,h);data->pages.emplace_back(window,p);return window;
            };
            const auto check=[&](int p,const wchar_t* text,int id,int x,int y,int w,bool checked) {add(p,L"BUTTON",text,WS_TABSTOP|BS_AUTOCHECKBOX,id,x,y,w,18);CheckDlgButton(dialog,id,checked ? BST_CHECKED : BST_UNCHECKED);};
            const auto slider=[&](int p,const wchar_t* text,int id,int label,int y,unsigned value,int low,int high) {
                add(p,L"STATIC",text,0,-1,20,y+5,75,18);add(p,TRACKBAR_CLASSW,L"",WS_TABSTOP|TBS_HORZ|TBS_NOTICKS,id,99,y,244,25);
                SendDlgItemMessageW(dialog,id,TBM_SETRANGE,TRUE,MAKELPARAM(low,high));SendDlgItemMessageW(dialog,id,TBM_SETPOS,TRUE,value);add(p,L"STATIC",L"",0,label,354,y+5,56,18);
            };
            check(0,L"Включить звук",soundId,20,46,380,data->preferences.modules.requested(Module::Sound));
            slider(0,L"Громкость",volumeId,volumeTextId,83,data->preferences.volume,0,100);
            add(0,L"STATIC",L"Процедурные звуки ветра, воды, погоды и окружающего мира.\nОК сохраняет выбранную громкость для следующего запуска.",0,-1,20,130,390,48);
            check(1,L"Grid — сетка ландшафта",gridId,20,44,390,data->preferences.grid);
            check(1,L"Небо и звёзды",skyId,20,66,390,data->preferences.sky);
            check(1,L"Тени объектов и рельефа",shadowsId,20,88,390,data->preferences.shadows);
            slider(1,L"Гамма",gammaId,gammaTextId,120,data->preferences.gamma,50,250);
            slider(1,L"Яркость",brightnessId,brightnessTextId,155,data->preferences.brightness,50,150);
            add(1,L"BUTTON",L"Гамма и яркость по умолчанию",WS_TABSTOP,resetId,20,198,210,22);
            add(1,L"STATIC",L"Предпросмотр применяется к миру. Отмена вернёт прежние значения.\nПо умолчанию: гамма 1,00; яркость 100 %; Grid выключена.",0,-1,20,234,390,35);
            constexpr std::array<const wchar_t*,moduleCount> labels{L"Рельеф",L"Океан",L"Атмосфера",L"Климат",L"Биомы",L"Детали поверхности",L"Ветер",L"Облака",L"Поверхностная вода",L"Эрозия",L"Формы рельефа",L"Пещеры",L"Волны и течения",L"Рост растений",L"Глобальная погода",L"Звук",L"Реки",L"Озёра и болота",L"Животные",L"Снег",L"Атмосферные явления",L"Лёд"};
            for(unsigned i=0;i<moduleCount;++i) check(2,labels[i],moduleId+static_cast<int>(i),20+static_cast<int>(i/moduleRows)*202,44+static_cast<int>(i%moduleRows)*17,194,data->preferences.modules.requested(static_cast<Module>(i)));
            add(2,L"STATIC",L"Зависимые модули работают, когда включены их основы.\nБазовая планета всегда активна.",0,-1,20,242,390,32);
            check(3,L"Показывать интерфейс (Alt+Z)",interfaceId,20,46,390,data->preferences.interfaceVisible);
            check(3,L"Перекрестие в центре экрана",crosshairId,20,68,390,data->preferences.crosshair);
            check(3,L"Показывать объект и расстояние под перекрестием",surfaceInfoId,32,90,378,data->preferences.surfaceInfo);
            EnableWindow(GetDlgItem(dialog,surfaceInfoId),data->preferences.crosshair);
            add(3,L"STATIC",L"Перекрестие остаётся на экране при скрытом интерфейсе.\n"
                L"Точка в центре отмечает поверхность в пределах 32 м.\n"
                L"На персонаже, созданном по F8, перекрестие становится золотым.",0,-1,20,126,390,55);
            add(3,L"STATIC",L"H показывает подсказки в мире. Esc открывает меню паузы.",0,-1,20,202,390,40);
            add(4,L"BUTTON",L"Игра и глобус",BS_GROUPBOX,-1,20,42,194,122);
            add(4,L"STATIC",L"Esc — пауза и меню\nAlt+Z — интерфейс\nH — подсказки\n"
                L"F5 — быстрое сохранение\nF9 — быстрая загрузка\n\n"
                L"Tab — открыть или закрыть глобус\nПКМ — вращать глобус\nЛКМ — выбрать точку перехода",
                SS_NOPREFIX,310,28,58,180,102);
            add(4,L"BUTTON",L"Перемещение",BS_GROUPBOX,-1,220,42,198,122);
            add(4,L"STATIC",L"Мышь — осмотреться\nW / S — вперёд / назад\nA / D — влево / вправо\n"
                L"Пробел — прыжок или подъём\nЛевый Alt — погружение или спуск\n"
                L"Левый Shift — бег или ускорение\nF4 — полёт / исследование\n"
                L"F2 / F3 — медленнее / быстрее\nK — верёвка у колодца\nL — фонарь",
                SS_NOPREFIX,-1,228,58,182,102);
            add(4,L"BUTTON",L"Руки, меч и противник",BS_GROUPBOX,-1,20,170,398,96);
            add(4,L"STATIC",L"F — поднять или опустить руки\n1 — свободные руки\n2 — достать меч",
                SS_NOPREFIX,-1,28,188,181,38);
            add(4,L"STATIC",L"Клик ЛКМ — секущий удар\nУдержание ЛКМ — колющий удар\nУдержание ПКМ — блок",
                SS_NOPREFIX,-1,228,188,182,38);
            add(4,L"STATIC",L"Колющий удар срабатывает один раз после 0,25 с удержания ЛКМ.\n"
                L"F8 — создать пассивного противника или перенести его перед собой.",
                SS_NOPREFIX,-1,28,237,382,22);
            add(5,L"STATIC",L"Снимок мира: Seed, исследователь, время и состояние симуляции.",0,-1,20,43,396,18);
            for(unsigned i=0;i<saveSlotCount;++i) {
                const int y=67+static_cast<int>(i)*23;
                const auto name=i<manualSlotCount ? L"Слот "+std::to_wstring(i+1) : (i==quickSlot ? std::wstring(L"Быстрый") : std::wstring(L"Авто"));
                add(5,L"STATIC",name.c_str(),0,-1,20,y+3,56,18);add(5,L"STATIC",L"",0,slotTextId+static_cast<int>(i),78,y+1,214,22);
                if(i!=autoSlot) add(5,L"BUTTON",L"Сохранить",WS_TABSTOP,saveId+static_cast<int>(i),296,y,58,21);
                else add(5,L"STATIC",L"При выходе",0,-1,296,y+3,58,18);
                add(5,L"BUTTON",L"Загрузить",WS_TABSTOP,loadId+static_cast<int>(i),360,y,58,21);
            }
            add(5,L"STATIC",L"Слоты записываются сразу. Загрузка закрывает настройки.",0,-1,20,254,396,18);
            slider(experimentPage,L"Скорость времени",timeId,timeTextId,38,0,0,1);
            add(experimentPage,L"STATIC",L"Раздел",0,-1,20,72,48,16);
            const auto group=add(experimentPage,WC_COMBOBOXW,L"",CBS_DROPDOWNLIST|WS_VSCROLL|WS_TABSTOP,groupId,76,68,335,140);
            for(const auto& item:data->actions.experiments) {
                if(std::find(data->groups.begin(),data->groups.end(),item.group)!=data->groups.end()) continue;
                data->groups.push_back(item.group);
                SendMessageW(group,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(item.group.c_str()));
            }
            SendMessageW(group,CB_SETCURSEL,0,0);
            std::vector<int> counts(data->groups.size());
            for(std::size_t i=0;i<data->actions.experiments.size();++i) {
                const auto& item=data->actions.experiments[i];
                const auto section=std::find(data->groups.begin(),data->groups.end(),item.group)-data->groups.begin();
                const int pos=counts[static_cast<std::size_t>(section)]++;
                add(experimentPage,L"BUTTON",item.label.c_str(),WS_TABSTOP,experimentId+static_cast<int>(i),20+(pos%2)*198,99+(pos/2)*25,192,22);
            }
            add(experimentPage,L"BUTTON",L"Сбросить все опыты и деморежимы",WS_TABSTOP,clearExperimentsId,20,244,390,24);
            timeRange(dialog,*data,data->actions.timeScale);
            dialogControl(dialog,L"STATIC",L"ОК сохраняет настройки. Отмена отменяет предпросмотр.",0,statusId,12,290,268,25);
            dialogControl(dialog,L"BUTTON",L"ОК",WS_TABSTOP|BS_DEFPUSHBUTTON,IDOK,292,290,64,22);
            dialogControl(dialog,L"BUTTON",L"Отмена",WS_TABSTOP,IDCANCEL,364,290,64,22);
            sliderLabels(dialog);refreshSlots(dialog,*data);page(dialog,*data);return TRUE;
        }
        if(!data) return FALSE;
        if(message==WM_NOTIFY && reinterpret_cast<NMHDR*>(lParam)->idFrom==tabId && reinterpret_cast<NMHDR*>(lParam)->code==TCN_SELCHANGE) {page(dialog,*data);return TRUE;}
        if(message==WM_HSCROLL) {if(reinterpret_cast<HWND>(lParam)==GetDlgItem(dialog,timeId)) {timeLabel(dialog,*data);return TRUE;}sliderLabels(dialog);requestPreview(dialog,*data);return TRUE;}
        if(message==WM_TIMER && wParam==1) {KillTimer(dialog,1);data->previewPending=false;data->actions.preview(readControls(dialog,*data));return TRUE;}
        if(message==WM_CLOSE || (message==WM_COMMAND && LOWORD(wParam)==IDCANCEL)) {EndDialog(dialog,IDCANCEL);return TRUE;}
        if(message==WM_COMMAND) {
            const int id=LOWORD(wParam);
            if(id==groupId && HIWORD(wParam)==CBN_SELCHANGE) {page(dialog,*data);return TRUE;}
            if(HIWORD(wParam)==BN_CLICKED) {
                if(id==crosshairId) EnableWindow(GetDlgItem(dialog,surfaceInfoId),IsDlgButtonChecked(dialog,crosshairId)==BST_CHECKED);
                if(id==interfaceId || id==crosshairId || id==surfaceInfoId) {requestPreview(dialog,*data);return TRUE;}
                if(id>=moduleId && id<moduleId+static_cast<int>(moduleCount)) timeRange(dialog,*data,timeValue(dialog,*data));
                if(id==clearExperimentsId || (id>=experimentId && id<experimentId+static_cast<int>(data->actions.experiments.size()))) {
                    data->actions.commit(readControls(dialog,*data),timeValue(dialog,*data));
                    if(id==clearExperimentsId) data->actions.resetExperiments();
                    else data->actions.experiments[static_cast<std::size_t>(id-experimentId)].run();
                    EndDialog(dialog,experimentResult);return TRUE;
                }
                const int soundModuleId=moduleId+static_cast<int>(Module::Sound);
                if(id==soundId || id==soundModuleId) CheckDlgButton(dialog,id==soundId ? soundModuleId : soundId,IsDlgButtonChecked(dialog,id));
                if(id==resetId) {SendDlgItemMessageW(dialog,gammaId,TBM_SETPOS,TRUE,100);SendDlgItemMessageW(dialog,brightnessId,TBM_SETPOS,TRUE,100);sliderLabels(dialog);requestPreview(dialog,*data);return TRUE;}
                if(id>=saveId && id<saveId+static_cast<int>(autoSlot)) {data->actions.save(static_cast<unsigned>(id-saveId));refreshSlots(dialog,*data);SetDlgItemTextW(dialog,statusId,L"Состояние мира сохранено. ОК сохраняет настройки.");return TRUE;}
                if(id>=loadId && id<loadId+static_cast<int>(saveSlotCount)) {data->actions.load(static_cast<unsigned>(id-loadId));EndDialog(dialog,loadedResult);return TRUE;}
            }
            if(id==IDOK) {
                data->actions.commit(readControls(dialog,*data),timeValue(dialog,*data));
                EndDialog(dialog,IDOK);return TRUE;
            }
        }
    } catch(const std::exception& e) {dialogError(dialog,e);if(message==WM_INITDIALOG) EndDialog(dialog,IDCANCEL);return TRUE;}
    return FALSE;
}
INT_PTR show(HWND owner,DialogData& data) {
    const INITCOMMONCONTROLSEX controls{sizeof(INITCOMMONCONTROLSEX),ICC_BAR_CLASSES|ICC_TAB_CLASSES};
    if(!InitCommonControlsEx(&controls)) throw std::runtime_error("Cannot initialize settings controls");
    const auto layout=dialogTemplate(WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER|DS_SETFONT,440,322);
    const auto result=DialogBoxIndirectParamW(GetModuleHandleW(nullptr),reinterpret_cast<const DLGTEMPLATE*>(layout.data()),owner,procedure,reinterpret_cast<LPARAM>(&data));
    if(result==-1) throw std::runtime_error("Cannot open dialog");
    return result;
}
}
std::filesystem::path defaultPreferencesPath() {
    wchar_t folder[MAX_PATH]{};
    if(FAILED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,folder))) throw std::runtime_error("Cannot locate the Windows settings folder");
    return std::filesystem::path(folder)/L"PlanetLab"/L"settings.ini";
}
SettingsResult settingsDialog(HWND owner,const Preferences& initial,const SettingsActions& actions) {
    DialogData data;data.preferences=initial;data.actions=actions;const auto result=show(owner,data);
    return result==IDOK ? SettingsResult::Applied : result==loadedResult ? SettingsResult::Loaded : result==experimentResult ? SettingsResult::Experiment : SettingsResult::Cancelled;
}
} // namespace planet
