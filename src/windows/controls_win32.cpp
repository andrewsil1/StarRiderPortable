#include "controls_win32.hpp"
#include <mmsystem.h>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <iostream>
#include <set>
#include <optional>
#include <stdexcept>
#include <vector>
namespace sr::host {
namespace {
std::vector<std::string> split(const std::string& text,char delimiter) {
    std::vector<std::string> result;std::size_t start=0;
    for(;;) {const auto end=text.find(delimiter,start);result.push_back(text.substr(start,end-start));
        if(end==std::string::npos)return result;start=end+1;}
}
unsigned number(const std::string& text,unsigned maximum) {
    unsigned value=0;auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),value);
    if(error!=std::errc{} || end!=text.data()+text.size() || value>maximum)
        throw std::invalid_argument("Invalid input index: "+text);
    return value;
}
std::string utf8(const wchar_t* text) {
    const int size=WideCharToMultiByte(CP_UTF8,0,text,-1,nullptr,0,nullptr,nullptr);
    std::string result(size,'\0');WideCharToMultiByte(CP_UTF8,0,text,-1,result.data(),size,nullptr,nullptr);
    if(!result.empty())result.pop_back();return result;
}
unsigned keycode(std::string name) {
    std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return char(std::tolower(c));});
    if(name.starts_with("vk"))return number(name.substr(2),255);
    if(name.size()==1) {
        const auto code=VkKeyScanA(name[0]);if(code!=-1)return unsigned(code)&255;
    }
    if(name.size()>1 && name[0]=='f') {const auto n=number(name.substr(1),24);if(n)return VK_F1+n-1;}
    static const std::map<std::string,unsigned> names{{"left",VK_LEFT},{"right",VK_RIGHT},{"up",VK_UP},{"down",VK_DOWN},
        {"escape",VK_ESCAPE},{"return",VK_RETURN},{"enter",VK_RETURN},{"space",VK_SPACE},{"tab",VK_TAB},
        {"backspace",VK_BACK},{"delete",VK_DELETE},{"insert",VK_INSERT},{"home",VK_HOME},{"end",VK_END},
        {"pageup",VK_PRIOR},{"pagedown",VK_NEXT},{"page up",VK_PRIOR},{"page down",VK_NEXT},
        {"left shift",VK_LSHIFT},{"right shift",VK_RSHIFT},{"shift",VK_SHIFT},
        {"left ctrl",VK_LCONTROL},{"right ctrl",VK_RCONTROL},{"ctrl",VK_CONTROL},
        {"left alt",VK_LMENU},{"right alt",VK_RMENU},{"alt",VK_MENU},
        {"left gui",VK_LWIN},{"right gui",VK_RWIN},{"capslock",VK_CAPITAL},
        {"numlockclear",VK_NUMLOCK},{"scrolllock",VK_SCROLL},{"pause",VK_PAUSE},{"printscreen",VK_SNAPSHOT}};
    if(const auto found=names.find(name);found!=names.end())return found->second;
    throw std::invalid_argument("Unknown Windows key: "+name+"; use vkNN for any virtual-key code");
}
constexpr std::array<const char*,13> actions{"left","right","up","down","turbo","start1","start2","coin","test","advance","reset","quit","bezel"};
int resolve(const std::string& selector) {
    if(selector=="none")return -1;
    if(selector.starts_with("index:"))return int(number(selector.substr(6),65535));
    std::string name;unsigned occurrence=0;
    if(selector!="auto") {
        if(!selector.starts_with("name:"))throw std::invalid_argument("Windows joystick selector requires auto, none, index:N or name:NAME[#N]");
        name=selector.substr(5);const auto suffix=name.rfind('#');
        if(suffix!=std::string::npos) {occurrence=number(name.substr(suffix+1),65535);name.resize(suffix);}
    }
    for(unsigned i=0;i<joyGetNumDevs();++i) {
        JOYCAPSW caps{};JOYINFOEX info{};info.dwSize=sizeof(info);info.dwFlags=JOY_RETURNALL;
        if(joyGetDevCapsW(i,&caps,sizeof(caps))!=JOYERR_NOERROR || joyGetPosEx(i,&info)!=JOYERR_NOERROR)continue;
        if(selector=="auto" || (utf8(caps.szPname)==name && occurrence--==0))return int(i);
    }
    return -1;
}
Win32Controls::JoystickState joystick(int index) {
    Win32Controls::JoystickState state;JOYCAPSW caps{};JOYINFOEX info{};
    info.dwSize=sizeof(info);info.dwFlags=JOY_RETURNALL;
    if(index<0 || joyGetDevCapsW(index,&caps,sizeof(caps))!=JOYERR_NOERROR || joyGetPosEx(index,&info)!=JOYERR_NOERROR)return state;
    state.attached=true;state.axis_count=std::min(6u,unsigned(caps.wNumAxes));
    const std::array<DWORD,6> raw{info.dwXpos,info.dwYpos,info.dwZpos,info.dwRpos,info.dwUpos,info.dwVpos};
    const std::array<UINT,6> low{caps.wXmin,caps.wYmin,caps.wZmin,caps.wRmin,caps.wUmin,caps.wVmin};
    const std::array<UINT,6> high{caps.wXmax,caps.wYmax,caps.wZmax,caps.wRmax,caps.wUmax,caps.wVmax};
    for(unsigned i=0;i<6;++i)if(high[i]>low[i])state.axes[i]=std::clamp(int(std::lround((double(raw[i])-low[i])*65535/(high[i]-low[i])-32768)),-32768,32767);
    for(unsigned i=0;i<32;++i)state.buttons[i]=(info.dwButtons&(DWORD(1)<<i))!=0;
    if((caps.wCaps&JOYCAPS_HASPOV) && info.dwPOV!=JOY_POVCENTERED) {
        const unsigned octant=((info.dwPOV+2250)/4500)%8;
        constexpr unsigned hats[]{1,3,2,6,4,12,8,9};state.hat=hats[octant];
    }
    return state;
}
}
struct Win32Controls::Impl {
    struct Source {std::string kind,alias;unsigned index=0;int direction=0;bool negate=false;};
    using Chord=std::vector<Source>;
    HWND window;linux_host::Options options;std::map<std::string,std::string> selectors;
    std::array<std::vector<Chord>,13> bindings;
    bool quit=false,toggle=false,previous_bezel=false,steering_seen=false,throttle_seen=false,drive_seen=false;
    POINT mouse{};bool mouse_seen=false;
    Source source(std::string expression) {
        bool negate=false;while(!expression.empty() && expression[0]=='!') {negate=!negate;expression.erase(0,1);}
        const auto parts=split(expression,':');Source result;result.negate=negate;
        if(parts.size()==2 && parts[0]=="key") {result.kind="key";result.index=keycode(parts[1]);return result;}
        if(parts.size()==2 && parts[0]=="mouse") {result.kind="mouse";result.index=number(parts[1],5);if(!result.index)throw std::invalid_argument("Mouse button is 1..5");return result;}
        if(parts.size()==2 && (parts[0]=="mouse-x" || parts[0]=="mouse-y") && (parts[1]=="neg" || parts[1]=="pos")) {
            result.kind=parts[0];result.direction=parts[1]=="pos" ? 1 : -1;return result;
        }
        if(parts.size()<3 || !selectors.contains(parts[1]))throw std::invalid_argument("Unknown input/device: "+expression);
        result.kind=parts[0];result.alias=parts[1];result.index=number(parts[2],31);
        if(parts.size()==3 && parts[0]=="button")return result;
        if(parts.size()==4 && parts[0]=="axis" && result.index<6 && (parts[3]=="neg" || parts[3]=="pos")) {
            result.direction=parts[3]=="pos" ? 1 : -1;return result;
        }
        if(parts.size()==4 && parts[0]=="hat" && result.index==0) {
            const std::map<std::string,int> directions{{"up",1},{"right",2},{"down",4},{"left",8}};
            if(auto found=directions.find(parts[3]);found!=directions.end()) {result.direction=found->second;return result;}
        }
        throw std::invalid_argument("Invalid Windows binding: "+expression);
    }
    bool active(const Source& source,const State& state) const {
        bool held=false;
        if(source.kind=="key")held=state.keys[source.index];
        else if(source.kind=="mouse")held=(state.mouse_buttons&(1u<<(source.index-1)))!=0;
        else if(source.kind=="mouse-x")held=state.mouse_x*source.direction>=options.mouse_threshold;
        else if(source.kind=="mouse-y")held=state.mouse_y*source.direction>=options.mouse_threshold;
        else if(auto found=state.joysticks.find(source.alias);found!=state.joysticks.end() && found->second.attached) {
            const auto& device=found->second;
            if(source.kind=="button")held=device.buttons[source.index];
            else if(source.kind=="hat")held=(device.hat&source.direction)!=0;
            else if(source.index<device.axis_count)held=device.axes[source.index]*source.direction>=int(std::ceil(options.axis_threshold*32767));
        }
        return source.negate ? !held : held;
    }
    std::optional<int> axis(const std::string& expression,const State& state) const {
        if(expression=="none")return {};
        const auto parts=split(expression,':');const auto index=number(parts[1],5);
        if(const auto found=state.joysticks.find(parts[0]);found!=state.joysticks.end() && found->second.attached && index<found->second.axis_count)return found->second.axes[index];
        return {};
    }
    void validate_axis(const std::string& expression) const {
        if(expression=="none")return;
        const auto parts=split(expression,':');
        if(parts.size()!=2 || !selectors.contains(parts[0]))throw std::invalid_argument("Axis requires ALIAS:N or none: "+expression);
        number(parts[1],5);
    }
};
Win32Controls::Win32Controls(HWND owner,const linux_host::Options& options):p(std::make_unique<Impl>()) {
    p->window=owner;p->options=options;p->selectors["default"]="none";
    for(const auto& [alias,selector]:options.joysticks) {
        if(alias.empty() || alias.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)throw std::invalid_argument("Invalid joystick alias: "+alias);
        resolve(selector);p->selectors[alias]=selector;
    }
    if(p->options.drive_axis=="auto") {
        if(options.throttle_axis=="none" && options.steering_axis!="none") {
            auto parts=split(options.steering_axis,':');p->validate_axis(options.steering_axis);
            p->options.drive_axis=parts[0]+":"+std::to_string(number(parts[1],5)^1u);
        } else p->options.drive_axis="none";
    }
    p->validate_axis(options.steering_axis);p->validate_axis(options.throttle_axis);p->validate_axis(p->options.drive_axis);
    const std::array<std::string,13> defaults{"Left","Right","Up","Down","Z","1","2","3","Q","W","E","Escape","F1"};
    for(unsigned i=0;i<13;++i)p->bindings[i].push_back({p->source("key:"+defaults[i])});
    std::set<unsigned> replaced;
    for(const auto& [action,expression]:options.bindings) {
        auto found=std::find(actions.begin(),actions.end(),action);
        if(found==actions.end())throw std::invalid_argument("Unknown input action: "+action);
        const unsigned index=unsigned(found-actions.begin());if(replaced.insert(index).second)p->bindings[index].clear();
        if(expression=="none") {p->bindings[index].clear();continue;}
        Impl::Chord chord;for(const auto& part:split(expression,'&'))chord.push_back(p->source(part));
        p->bindings[index].push_back(std::move(chord));
    }
}
Win32Controls::~Win32Controls()=default;
Input Win32Controls::sample() {
    State state;state.focused=!p->window || GetForegroundWindow()==p->window;
    if(state.focused || p->options.background_input) {
        for(unsigned i=0;i<256;++i)state.keys[i]=(GetAsyncKeyState(i)&0x8000)!=0;
        const unsigned buttons[]{VK_LBUTTON,VK_MBUTTON,VK_RBUTTON,VK_XBUTTON1,VK_XBUTTON2};
        for(unsigned i=0;i<5;++i)if(state.keys[buttons[i]])state.mouse_buttons|=1u<<i;
        POINT point{};if(GetCursorPos(&point)) {
            if(p->mouse_seen) {state.mouse_x=point.x-p->mouse.x;state.mouse_y=point.y-p->mouse.y;}
            p->mouse=point;p->mouse_seen=true;
        }
    } else p->mouse_seen=false;
    for(const auto& [alias,selector]:p->selectors)state.joysticks[alias]=joystick(resolve(selector));
    return sample(state);
}
Input Win32Controls::sample(const State& snapshot) {
    const bool enabled=snapshot.focused || p->options.background_input;
    std::array<bool,13> state{};
    if(enabled)for(unsigned i=0;i<13;++i)for(const auto& chord:p->bindings[i])
        if(std::all_of(chord.begin(),chord.end(),[&](const auto& source){return p->active(source,snapshot);})) {state[i]=true;break;}
    p->quit|=state[11];p->toggle|=state[12] && !p->previous_bezel;p->previous_bezel=state[12];
    Input result{state[0],state[1],state[2],state[3],state[4],state[5],state[6],state[7],state[8],state[9],state[10]};
    const auto steering=p->axis(p->options.steering_axis,snapshot),throttle=p->axis(p->options.throttle_axis,snapshot),drive=p->axis(p->options.drive_axis,snapshot);
    p->steering_seen|=steering.has_value();p->throttle_seen|=throttle.has_value();p->drive_seen|=drive.has_value();
    if(p->steering_seen && !state[0] && !state[1])result.steering_position=enabled && steering ? p->options.steering.position(*steering) : 32;
    if(p->throttle_seen && !state[2])result.throttle_position=enabled && throttle ? p->options.throttle.position(*throttle) : 0;
    if(p->drive_seen) {if(!state[2])result.throttle_position=enabled && drive ? p->options.drive.throttle(*drive) : 0;
        result.brake_position=enabled && drive ? p->options.drive.brake_position(*drive) : 0;}
    return result;
}
bool Win32Controls::quit_requested() const {return p->quit;}
bool Win32Controls::take_bezel_toggle() {const bool value=p->toggle;p->toggle=false;return value;}
void Win32Controls::list_devices() {
    bool found=false;
    for(unsigned i=0;i<joyGetNumDevs();++i) {
        JOYCAPSW caps{};
        if(joyGetDevCapsW(i,&caps,sizeof(caps))!=JOYERR_NOERROR || !joystick(int(i)).attached)continue;
        found=true;
        std::cout<<"joystick index:"<<i<<" name:"<<utf8(caps.szPname)<<" axes="<<caps.wNumAxes<<" buttons="<<caps.wNumButtons<<" hats="<<((caps.wCaps&JOYCAPS_HASPOV) ? 1 : 0)<<'\n';
    }
    if(!found)std::cout<<"No active controllers found.\n";
}
}
