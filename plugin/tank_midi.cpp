#define NOMINMAX
#ifdef _WIN32
#include <windows.h>
#include <windowsx.h>
#include <gdiplus.h>
#endif
#include <clap/clap.h>
#include <algorithm>
#include <atomic>
#include <array>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>
#ifdef _WIN32
using namespace Gdiplus;
#else
#include "native.h"
#endif
using std::wstring;
using std::to_wstring;
using P = const clap_plugin_t*;

#ifdef _WIN32
#include "preset_names.h"
#else
#include "unix_names.h"
#endif

static const char* features[] = {CLAP_PLUGIN_FEATURE_NOTE_EFFECT, nullptr};
static const clap_plugin_descriptor_t descriptor = {
    CLAP_VERSION, "com.kristjankruuspriv.tank-pro-midi", "Tank Pro MIDI", "Tank Pro Manager",
    "https://github.com/KristjanKruusPriv/tank-pro-midi", "", "", "2.0.1",
    "Map notes and send Tank Pro preset and effect commands.", features
};
constexpr int W=808, H=510;
constexpr wchar_t className[]=L"TankProMidiEditor1";
#ifdef _WIN32
static HINSTANCE module;
static ULONG_PTR token;
#endif
static const wchar_t* blocks[]={L"WAH",L"FX1",L"FX2",L"DS",L"NAM",L"CAB",L"EQ",L"MOD",L"DLY",L"REV"};
enum Kind : int { Empty, Preset, Module, Drums, Custom, Parameter };
wstring semi(int n){return (n>0?L"+":L"")+to_wstring(n)+L" st";}

struct Knob {const wchar_t* name; int low,high,initial;};
struct Model {const wchar_t* name; int count; Knob knobs[12];};
struct Block {int count; Model models[32];};
struct Lane {clap_id id; int block,model,knob;};
#include "../build/effect_catalog.h"

constexpr uint32_t laneCount=uint32_t(std::size(lanes));
static uint32_t laneIndex(clap_id id){
    auto it=std::lower_bound(lanes,lanes+laneCount,id,[](const Lane& l,clap_id key){return l.id<key;});
    return it!=lanes+laneCount && it->id==id ? uint32_t(it-lanes) : laneCount;
}
static const Knob& control(uint32_t i){
    static constexpr Knob preset={L"Preset",0,119,0}, toggle={L"On/Off",0,1,0};
    const auto& l=lanes[i];
    if(l.model<0)return l.block<0?preset:toggle;
    return catalog[l.block].models[l.model].knobs[l.knob];
}
static int minimum(uint32_t i){return control(i).low-1;}
static int stepped(uint32_t i,double value){
    return int(std::round(std::clamp(value,double(minimum(i)),double(control(i).high))));
}

// Parameter mappings use one atomic word. The model describes the layout,
// it is never sent as a model change.
constexpr int parameterFlag=1<<25;
constexpr int blockOf(int a){return (a>>21)&15;}
constexpr int modelOf(int a){return (a>>16)&31;}
constexpr int knobOf(int a){return (a>>12)&15;}
constexpr int valueOf(int a){return (a&4095)-100;}
constexpr int parameter(int b,int m,int k,int v){
    return parameterFlag|(b<<21)|(m<<16)|(k<<12)|(v+100);
}
constexpr int pitch(int n){return parameter(2,15,0,n);}
const Model& modelFor(int a){return catalog[blockOf(a)].models[modelOf(a)];}
const Knob& knobFor(int a){return modelFor(a).knobs[knobOf(a)];}
int initial(int b,int m=0,int k=0){
    return parameter(b,m,k,catalog[b].models[m].knobs[k].initial);
}
wstring displayValue(int a){
    return !wcscmp(knobFor(a).name,L"Semi")?semi(valueOf(a)):to_wstring(valueOf(a));
}

// Firmware 40, temporary preset area 1, signed 16-bit parameter.
// Fixed header bytes sum to 22 before adding index and payload bytes.
static std::array<uint8_t,22> parameterMessage(int a){
    int index=64+24*blockOf(a)+2*knobOf(a);
    uint16_t data=uint16_t(valueOf(a));
    uint8_t check=uint8_t(233-(index&255)-(index>>8)-(data&255)-(data>>8));
    uint32_t bits=data|(uint32_t(check)<<16);
    return {0xf0,0,50,9,81,0,0,0,2,uint8_t(index&127),uint8_t(index>>7),0,0,33,0,0,0,
        uint8_t(bits&127),uint8_t((bits>>7)&127),uint8_t((bits>>14)&127),uint8_t(bits>>21),0xf7};
}
// A packed mapping can be replaced atomically while the host is processing.
constexpr int mapTo(Kind k,int number=0,int value=0) { return (k<<16)|(number<<8)|value; }
constexpr int kind(int a){return a&parameterFlag?Parameter:a>>16;}
constexpr int num(int a){return (a>>8)&255;}
constexpr int val(int a){return a&255;}
bool valid(int a){
    if(a<0||a>=(parameterFlag<<1))return false;
    switch(kind(a)){
    case Empty:return a==0;
    case Preset:return num(a)<120 && !val(a);
    case Module:return num(a)>=1 && num(a)<=10 && (val(a)==0||val(a)==127);
    case Drums:return num(a)==12 && (val(a)==0||val(a)==127);
    case Parameter:{
        int b=blockOf(a);
        if(!(a&parameterFlag)||b>=10||modelOf(a)>=catalog[b].count||knobOf(a)>=modelFor(a).count)return false;
        const auto& k=knobFor(a);
        return valueOf(a)>=k.low && valueOf(a)<=k.high;
    }
    case Custom:return num(a)<128 && val(a)<128;
    default:return false;
    }
}
wstring slot(int pc){
    wchar_t s[8]; swprintf_s(s,L"%02d%c",pc/4+1,L'A'+pc%4);return s;
}
wstring noteName(int n){
    static const wchar_t* names[]={L"C",L"C#",L"D",L"D#",L"E",L"F",L"F#",L"G",L"G#",L"A",L"A#",L"B"};
    return to_wstring(n)+L"   "+names[n%12]+to_wstring(n/12-1);
}
wstring wire(int a){
    if(kind(a)==Parameter)return L"SysEx";
    if (!a) return L"Unassigned";
    if (kind(a)==Preset) return L"PC "+to_wstring(num(a));
    return L"CC "+to_wstring(num(a))+L"   /   "+to_wstring(val(a));
}
wstring presetName(const names::List& names,int pc){
#ifndef _WIN32
    return toWide(names[pc]);
#else
    wchar_t result[36]{};
    MultiByteToWideChar(CP_UTF8,0,names[pc],-1,result,36);
    return result;
#endif
}
wstring presetLabel(const names::List& names,int pc){
    auto name=presetName(names,pc);
    return name.empty()?slot(pc):slot(pc)+L"  "+name;
}
wstring nameOf(int a,const names::List& names){
    switch(kind(a)){
    case Parameter:return wstring(blocks[blockOf(a)])+L" "+knobFor(a).name+L" "+displayValue(a);
    case Preset:return presetLabel(names,num(a));
    case Module:return wstring(blocks[num(a)-1])+(val(a)?L" on":L" off");
    case Drums:return val(a)?L"Drums play":L"Drums stop";
    default:return wire(a);
    }
}
#include "setlist.h"
struct Plugin {
    clap_plugin_t api{};
    const clap_host_t* host;
    std::atomic<int> notes[128]{}, channel{0}, learn{-1}, activity{0};
    // Single GUI producer, single process consumer. Never lock or allocate in process().
    int commands[64]{};
    std::atomic<unsigned> head{0}, tail{0};
    // Store offsets from the Off position. Zero never sends a pedal edit.
    std::atomic<int> automation[laneCount]{};
    std::atomic<bool> pending[laneCount]{}, hasPending{false};
    names::List presetNames{};
    HWND hwnd=nullptr;
    double scale=1;
    int selected=60, page=0, bank=4, hover=-1;
    bool labelsDirty=true;
    int dragModel=-1,previousIn=-1;
    ULONGLONG ignoreUntil=0;
    int pedal=-1,followed=-1;
    Setlist book;
    std::deque<std::string> undo,redo;
    Scene clipboard;
    int tab=0,step=0,board=2,filter=0,firstLane=0,laneTotal=0,preview=0,showPage=0,drag=-1;
    int draggingY=0,starting=0,sentValue=0;
    ULONGLONG sentAt=0;
    HWND originalParent=nullptr;
    RECT originalRect{};
    double originalScale=1;
    bool locked=false,labels=false,armed=false,dragSaved=false;
    wstring search,message,route;
    ULONGLONG checkRoute=0;
    ULONGLONG until=0;
    std::array<std::string,128> ownedLabels;
    std::vector<int> recent;
    std::vector<PointChange> take;
    std::deque<wstring> log;
    HostAPI reaper;
    ImageAsset art[10];
    names::Snapshot rig;
    unsigned revision=0;
    std::atomic<bool> cancelScenes{false};
    std::atomic<int> triggered{-1},lastIn{-1},generation{0};
    std::atomic<int64_t> macros[128][16]{};
    std::atomic<int> modelIds[10]{};
    std::atomic<bool> connected{false};
    std::atomic<int> blocked{0};
    std::atomic<int64_t> history[128]{};
    int logged=0;
    struct Event {int64_t due;int action,note;};
    Event queue[256]{};
    int queued=0;
    int64_t frame=0;
    double rate=48000;
    bool running=false;
    void status(wstring msg){message=std::move(msg);until=GetTickCount64()+3500;}
    Scene& scene(){return book.song().scenes[selected];}
    int action(){
        auto& steps=scene().steps;
        return step<int(steps.size())?steps[step].action:0;
    }
    void publishMap(){
        labelsDirty=true;
        generation++;
        for(int i=0;i<128;i++){
            auto& seq=book.song().scenes[i].steps;
            notes[i]=seq.empty()?0:seq[0].action;
            for(size_t j=0;j<16;j++)macros[i][j]=j<seq.size()?
                (int64_t(seq[j].delay)<<32)|seq[j].action:0;
        }
        generation++;
    }
    void checkpoint(){
        undo.push_back(book.encode());if(undo.size()>30)undo.pop_front();redo.clear();
    }
    void changed(){publishMap();dirty();}
    void setAction(int a,bool remember=true){
        auto& steps=scene().steps;
        if(remember)checkpoint();
        if(!a){
            if(step<int(steps.size()))steps.erase(steps.begin()+step);
            if(steps.empty())scene().title.clear();
            step=std::max(0,std::min(step,int(steps.size())-1));
        }else if(step==int(steps.size())){
            steps.push_back({a,step&&kind(steps.back().action)==Preset?350:0});
        }else steps[step].action=a;
        changed();
    }
    wstring title(int n){
        auto& sc=book.song().scenes[n];
        if(!sc.title.empty())return sc.title;
        if(sc.steps.empty())return L"";
        return nameOf(sc.steps[0].action,presetNames)+(sc.steps.size()>1?L" +"+to_wstring(sc.steps.size()-1):L"");
    }
    std::vector<int> assigned(){
        std::vector<int> v;
        for(int i=0;i<128;i++)if(notes[i])v.push_back(i);
        return v;
    }
    int liveModel(int b)const{
        int m=layout(b,rig.models[b]);
        return pedal>=0&&m<catalog[b].count?m:-1;
    }
    int fromPedal(int b,int k=0){
        int m=liveModel(b);
        if(m<0)return initial(b);
        int a=parameter(b,m,k,rig.values[b][k]);
        return valid(a)&&valueOf(a)==rig.values[b][k]?a:initial(b,m,k);
    }
    bool loaded(int i)const{
        auto& l=lanes[i];return l.model<0||liveModel(l.block)==l.model;
    }
    int readValue(int i)const{
        auto& l=lanes[i];
        if(l.block<0)return pedal&127;
        if(l.model<0)return rig.flags[l.block];
        return rig.values[l.block][l.knob];
    }
    void recordOutput(int a,int note,bool accepted){
        int64_t result=accepted?a|(int64_t(note+1)<<32):-1;
        history[unsigned(activity.load())%128]=result;
        ++activity;
    }
    void trigger(int note,uint32_t time){
        int version=generation.load();
        if(version&1)return;
        Event temp[16];int count=0;
        int64_t due=frame+time;
        for(auto& stepData:macros[note]){
            auto data=stepData.load();if(!data)break;
            due+=int64_t((data>>32)*rate/1000.);
            temp[count++]={due,int(data),note};
        }
        if(!count||version!=generation.load())return;
        if(queued+count>256){recordOutput(0,note,false);return;}
        triggered=note;
        for(int j=0;j<count;j++){
            int i=queued++;
            while(i&&queue[i-1].due>temp[j].due){queue[i]=queue[i-1];--i;}
            queue[i]=temp[j];
        }
    }
    void drain(const clap_output_events_t* out,uint32_t through){
        int i=0;
        while(i<queued&&queue[i].due<=frame+through){
            auto e=queue[i++];emit(out,uint32_t(e.due-frame),e.action,e.note);
        }
        if(i){queued-=i;memmove(queue,queue+i,sizeof(Event)*queued);}
    }
    explicit Plugin(const clap_host_t* h):host(h){
        notes[60]=mapTo(Preset,16); notes[62]=mapTo(Preset,17);
        notes[64]=mapTo(Module,9,127); notes[65]=mapTo(Module,9);
        for(int i=0;i<128;i++)if(notes[i])book.song().scenes[i].steps.push_back({notes[i],0});
        publishMap();
    }
    void dirty(){
        auto state=static_cast<const clap_host_state_t*>(host->get_extension(host,CLAP_EXT_STATE));
        if(state) state->mark_dirty(host);
    }
    void send(int a){
        unsigned h=head.load();
        bool full=h-tail.load()>=64;
        if(full)status(L"Command queue full. Check track processing.");
        if(!full){
            commands[h%64]=a;
            head.store(h+1);
            host->request_process(host);
        }
    }
    void emit(const clap_output_events_t* out,uint32_t time,int a,int note=-1){
        if(!a) return;
        if(kind(a)==Parameter){
            if(connected && modelIds[blockOf(a)]!=modelOf(a)){
                blocked=blockOf(a)+1;return;
            }
            auto data=parameterMessage(a);
            clap_event_midi_sysex_t syx{};
            syx.header={sizeof(syx),time,CLAP_CORE_EVENT_SPACE_ID,CLAP_EVENT_MIDI_SYSEX,0};
            syx.buffer=data.data();
            syx.size=uint32_t(data.size());
            recordOutput(a,note,out->try_push(out,&syx.header));
            return;
        }
        clap_event_midi_t ev{};
        ev.header={sizeof(ev),time,CLAP_CORE_EVENT_SPACE_ID,CLAP_EVENT_MIDI,0};
        ev.data[0]=uint8_t((kind(a)==Preset?0xc0:0xb0)|channel.load());
        ev.data[1]=uint8_t(num(a));ev.data[2]=uint8_t(val(a));
        recordOutput(a,note,out->try_push(out,&ev.header));
    }
    void sendLane(const clap_output_events_t* out,uint32_t time,uint32_t i,int offset){
        if(!offset)return;
        const auto& l=lanes[i];
        int value=minimum(i)+offset;
        if(l.block<0)emit(out,time,mapTo(Preset,value));
        else if(l.model<0)emit(out,time,mapTo(Module,l.block+1,value?127:0));
        else emit(out,time,parameter(l.block,l.model,l.knob,value));
    }
    void automate(const clap_event_header_t* e,const clap_output_events_t* out){
        auto param=reinterpret_cast<const clap_event_param_value_t*>(e);
        auto i=laneIndex(param->param_id);
        if(i==laneCount||!std::isfinite(param->value))return;
        int offset=stepped(i,param->value)-minimum(i);
        if(automation[i].exchange(offset)==offset)return;
        if(out)sendLane(out,e->time,i,offset);
        else {pending[i]=true;hasPending=true;}
    }
    clap_process_status process(const clap_process_t* p){
        auto out=p->out_events;
        bool play=p->transport&&(p->transport->flags&CLAP_TRANSPORT_IS_PLAYING);
        if(cancelScenes.exchange(false)||(running&&!play))queued=0;
        running=play;
        if(hasPending.exchange(false)){
            for(uint32_t i=0;i<laneCount;i++)
                if(pending[i].exchange(false))sendLane(out,0,i,automation[i]);
        }
        unsigned stop=head.load();
        for(unsigned t=tail.load();t!=stop;++t) {
            int cmd=commands[t%64];
            if(cmd<0)trigger(-cmd-1,0);
            else {if(kind(cmd)==Preset)queued=0;emit(out,0,cmd);}
            tail.store(t+1);
        }
        auto in=p->in_events;
        for(uint32_t i=0,n=in->size(in);i<n;++i){
            auto e=in->get(in,i);
            if(!e || e->space_id!=CLAP_CORE_EVENT_SPACE_ID) continue;
            int note=-1;
            drain(out,e->time);
            if(e->type==CLAP_EVENT_PARAM_VALUE)automate(e,out);
            else if(e->type==CLAP_EVENT_MIDI){
                auto d=reinterpret_cast<const clap_event_midi_t*>(e)->data;
                int status=d[0]&0xf0;
                if(status==0x80 || (status==0x90 && !d[2])) continue;
                if(status==0x90) note=d[1];
                else out->try_push(out,e);
            } else if(e->type==CLAP_EVENT_NOTE_ON){
                auto event=reinterpret_cast<const clap_event_note_t*>(e);
                if(event->velocity>0) note=event->key;
            } else if(e->type==CLAP_EVENT_MIDI_SYSEX) out->try_push(out,e);
            if(note>=0 && note<128){
                lastIn=note;
                int waiting=-2;
                if(!learn.compare_exchange_strong(waiting,note) && waiting==-1)
                    trigger(note,e->time);
            }
        }
        if(p->frames_count)drain(out,p->frames_count-1);
        frame+=p->frames_count;
        return CLAP_PROCESS_CONTINUE;
    }
};
static Plugin& self(P p){return *static_cast<Plugin*>(p->plugin_data);}

constexpr size_t mapEnd=5+128*4;
using Saved=std::array<uint8_t,mapEnd+2+4*laneCount>;
static bool save(P p,const clap_ostream_t* stream){
    auto& x=self(p);
    Saved s={'T','P','M',5,uint8_t(x.channel.load())};
    size_t end=mapEnd+2;
    for(uint32_t i=0;i<laneCount;i++){
        int offset=x.automation[i];
        if(!offset)continue;
        s[end++]=uint8_t(lanes[i].id);s[end++]=uint8_t(lanes[i].id>>8);
        s[end++]=uint8_t(offset);s[end++]=uint8_t(offset>>8);
    }
    size_t count=(end-mapEnd-2)/4;
    s[mapEnd]=uint8_t(count);s[mapEnd+1]=uint8_t(count>>8);
    for(int i=0;i<128;i++){
        int a=x.notes[i];
        for(int j=0;j<4;j++)s[5+i*4+j]=uint8_t(a>>(8*j));
    }
    auto data=x.book.encode();
    uint32_t length=uint32_t(data.size());
    std::string bytes(reinterpret_cast<char*>(s.data()),end);
    bytes.append(reinterpret_cast<char*>(&length),4);bytes+=data;
    end=bytes.size();
    for(size_t pos=0;pos<end;){
        auto n=stream->write(stream,bytes.data()+pos,end-pos);
        if(n<=0) return false;
        pos+=n;
    }
    return true;
}
static bool load(P p,const clap_istream_t* stream){
    Saved s{};
    size_t pos=0;
    auto readTo=[&](size_t size){
        while(pos<size){
            auto n=stream->read(stream,s.data()+pos,size-pos);
            if(n<=0)return false;
            pos+=n;
        }
        return true;
    };
    if(!readTo(5)||memcmp(s.data(),"TPM",3)||s[3]<1||s[3]>5||s[4]>15)return false;
    int stride=s[3]>=3?4:3;
    if(!readTo(5+128*stride))return false;
    std::array<int,laneCount> offsets{};
    if(s[3]>=4){
        if(!readTo(mapEnd+2))return false;
        uint32_t count=s[mapEnd]|(s[mapEnd+1]<<8);
        if(count>laneCount||!readTo(mapEnd+2+4*count))return false;
        for(size_t j=mapEnd+2;j<pos;j+=4){
            auto i=laneIndex(s[j]|(s[j+1]<<8));
            int offset=s[j+2]|(s[j+3]<<8);
            if(i==laneCount||offsets[i]||!offset||offset>control(i).high-minimum(i))return false;
            offsets[i]=offset;
        }
    }else if(s[3]>1){
        if(!readTo(pos+1)||s[pos-1]>25)return false;
        offsets[0]=s[pos-1];
    }
    int values[128];
    for(int i=0;i<128;i++){
        auto bytes=s.data()+5+i*stride;
        if(stride==4){
            if(bytes[3]>3)return false;
            values[i]=bytes[0]|(bytes[1]<<8)|(bytes[2]<<16)|(bytes[3]<<24);
        }else if(bytes[0]==5){
            if(bytes[1]>24||bytes[2])return false;
            values[i]=pitch(bytes[1]-12);
        }else values[i]=mapTo(Kind(bytes[0]),bytes[1],bytes[2]);
        if(!valid(values[i]))return false;
    }
    Setlist book;
    if(s[3]==5){
        auto readExact=[&](void* data,size_t length){
            for(size_t j=0;j<length;){
                auto n=stream->read(stream,static_cast<char*>(data)+j,length-j);
                if(n<=0)return false;j+=n;
            }
            return true;
        };
        uint32_t size=0;
        if(!readExact(&size,4)||size>16*1024*1024)return false;
        std::string data(size,0);
        if(!readExact(data.data(),size)||!book.decode(data))return false;
    }else for(int i=0;i<128;i++)if(values[i])book.song().scenes[i].steps.push_back({values[i],0});
    auto& x=self(p);
    x.cancelScenes=true;x.book=std::move(book);x.step=0;x.undo.clear();x.redo.clear();
    x.publishMap();
    x.channel=s[4];
    x.hasPending=false;
    for(uint32_t i=0;i<laneCount;i++){
        x.automation[i]=offsets[i];
        x.pending[i]=false;
    }
    x.showPage=0;x.triggered=-1;
    x.learn=-1;
    if(x.hwnd) InvalidateRect(x.hwnd,nullptr,FALSE);
    return true;
}
static const clap_plugin_params_t params={
    [](P)->uint32_t{return laneCount;},
    [](P,uint32_t i,clap_param_info_t* info){
        if(i>=laneCount)return false;
        const auto& l=lanes[i];
        *info={};info->id=l.id;
        info->flags=CLAP_PARAM_IS_STEPPED|CLAP_PARAM_IS_AUTOMATABLE;
        if(l.model<0){
            info->flags|=CLAP_PARAM_IS_ENUM;
            strcpy_s(info->module,"Preset and effects");
            if(l.block<0)strcpy_s(info->name,"Preset Select");
            else snprintf(info->name,sizeof(info->name),"%ls - On/Off",blocks[l.block]);
        }else{
            const auto& model=catalog[l.block].models[l.model];
            snprintf(info->module,sizeof(info->module),"%ls/%ls",blocks[l.block],model.name);
            if(!i)strcpy_s(info->name,"FX2 Pitch Shifter - Semitones (USB-Midi)");
            else snprintf(info->name,sizeof(info->name),"%ls %ls - %ls",blocks[l.block],model.name,control(i).name);
        }
        info->min_value=minimum(i);info->max_value=control(i).high;info->default_value=minimum(i);
        return true;
    },
    [](P p,clap_id id,double* value){
        auto i=laneIndex(id);
        if(i==laneCount)return false;
        *value=minimum(i)+self(p).automation[i].load();return true;
    },
    [](P p,clap_id id,double v,char* buf,uint32_t size){
        auto i=laneIndex(id);
        if(i==laneCount||!size||!std::isfinite(v))return false;
        int n=stepped(i,v);
        int len;
        if(n==minimum(i))len=snprintf(buf,size,"%s",lanes[i].model<0?"Idle":"Off");
        else if(lanes[i].block<0){
            const auto& name=self(p).presetNames[n];
            len=snprintf(buf,size,"%02d%c%s%s",n/4+1,'A'+n%4,*name?" ":"",name);
            if(len>=int(size))len=snprintf(buf,size,"%02d%c",n/4+1,'A'+n%4);
        }
        else if(lanes[i].model<0)len=snprintf(buf,size,"%s",n?"On":"Off");
        else len=
            snprintf(buf,size,!wcscmp(control(i).name,L"Semi")?"%+d st":"%d",n);
        return len>=0 && uint32_t(len)<size;
    },
    [](P,clap_id id,const char* s,double* value){
        auto i=laneIndex(id);
        if(i==laneCount)return false;
        const auto& l=lanes[i];
        if(!_stricmp(s,l.model<0?"Idle":"Off")){*value=minimum(i);return true;}
        if(l.model<0 && l.block>=0){
            if(!_stricmp(s,"On")){*value=1;return true;}
            if(!_stricmp(s,"Off")){*value=0;return true;}
        }
        char* end=nullptr;
        long n=strtol(s,&end,10);
        if(l.block<0 && n>=1 && n<=30 && *end && (!end[1]||end[1]==' ')){
            int letter=toupper(static_cast<unsigned char>(*end));
            if(letter<'A'||letter>'D')return false;
            *value=(n-1)*4+(letter-'A');return true;
        }
        if(end==s||(*end&&(wcscmp(control(i).name,L"Semi")||strcmp(end," st")))||
            n<control(i).low||n>control(i).high)return false;
        *value=n;return true;
    },
    [](P p,const clap_input_events_t* in,const clap_output_events_t*){
        for(uint32_t i=0;i<in->size(in);i++){
            auto e=in->get(in,i);
            if(e && e->space_id==CLAP_CORE_EVENT_SPACE_ID && e->type==CLAP_EVENT_PARAM_VALUE)
                self(p).automate(e,nullptr);
        }
        if(self(p).hasPending)self(p).host->request_process(self(p).host);
    }
};
static const clap_plugin_state_t stateExt={save,load};
static const clap_plugin_note_ports_t ports={
    [](P,bool)->uint32_t{return 1;},
    [](P,uint32_t i,bool input,clap_note_port_info_t* info){
        if(i) return false;
        *info={};info->id=0;
        info->supported_dialects=info->preferred_dialect=CLAP_NOTE_DIALECT_MIDI;
        strcpy_s(info->name,input?"Note input":"Tank Pro MIDI");
        return true;
    }
};

constexpr ARGB bg=0xff0d111a, panel=0xff171e2b, tile=0xff243044, hot=0xff344762,
    text=0xffedf4ff, dim=0xffa4b4cc, blue=0xff59b4ff, ink=0xff071624, mint=0xff57dfc3, active=0xff193b57;
enum TankControl { MapTab=1,LiveTab,Channel,Learn,PickNote,Clear,PrevPage,NextPage,SendNow,
    PickPC,PickFX,TurnOn,TurnOff,PickCC,PickValue,PrevBank,NextBank,PickBank,SetValue,PickModel,PickKnob,DownValue,UpValue,ValueBar,
    BoardTab=40,LanesTab,StageTab,ActivityTab,Tools,StepPick,AddStep,DelayStep,SceneTitle,Run,
    Search,Filter=55,Arm=60,LanePrev,LaneNext,Discard,Commit,SongPrev,Songs,SongNext,SongEdit,Lock,Expand,PadPrev,PadNext,Safe,Labels,
    BoardBlock=500,BoardSwitch=520,KnobStart=540,Pad=600,Star=800,Expose=1500,
    Type=30,Row=100,Grid=300,Switch=400 };
#ifndef _WIN32
#include "graphics.h"
#endif
struct View {
    Plugin& x;
    Graphics* g;
    int mx,my,hit=-1;
    void box(int a,int b,int w,int h,ARGB color,int radius=8){
        if(!g)return;
#ifndef _WIN32
        g->box(a,b,w,h,color,radius);
#else
        SolidBrush brush(color);
        int d=radius*2;
        GraphicsPath path;
        path.AddArc(a,b,d,d,180,90);path.AddArc(a+w-d,b,d,d,270,90);
        path.AddArc(a+w-d,b+h-d,d,d,0,90);path.AddArc(a,b+h-d,d,d,90,90);
        path.CloseFigure();g->FillPath(&brush,&path);
#endif
    }
    void label(int a,int b,int w,int h,const wstring& s,ARGB color=text,int size=14,bool bold=false,bool center=false){
        if(!g)return;
#ifndef _WIN32
        g->label(a,b,w,h,s,color,size,bold,center);
#else
        Font font(L"Segoe UI",float(size),bold?FontStyleBold:FontStyleRegular,UnitPixel);
        SolidBrush brush(color);
        StringFormat fmt;fmt.SetAlignment(center?StringAlignmentCenter:StringAlignmentNear);
        fmt.SetLineAlignment(StringAlignmentCenter);fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        g->DrawString(s.c_str(),-1,&font,RectF(float(a),float(b),float(w),float(h)),&fmt,&brush);
#endif
    }
    void btn(int id,int a,int b,int w,int h,const wstring& s,ARGB fill=tile,ARGB fg=text,int size=14){
        if(mx>=a&&mx<a+w&&my>=b&&my<b+h)hit=id;
        box(a,b,w,h,x.hover==id?(fill==blue?0xff94d3ff:fg==ink?text:hot):fill,7);
        label(a,b,w,h,s,fg,size,true,true);
    }
#include "views.inl"
    void draw(){
        const wchar_t* tabs[]={L"Note Map",L"Live",L"Pedals",L"Automation",L"Perform",L"Activity"};
        int ids[]={MapTab,LiveTab,BoardTab,LanesTab,StageTab,ActivityTab};
        label(22,16,128,42,L"TANK PRO",text,20,true);
        for(int i=0;i<6;i++)btn(ids[i],147+94*i,18,90,39,tabs[i],x.tab==i?active:panel,x.tab==i?blue:dim,13);
        btn(Channel,713,18,73,39,L"Ch "+to_wstring(x.channel+1)+L" ▾",tile,text,13);
        switch(x.tab){
        case 0:mapView();break;
        case 1:liveView();break;
        case 2:boardView();break;
        case 3:automationView();break;
        case 4:stage();break;
        case 5:activityView();break;
        }
        box(22,451,764,41,panel);
        label(34,451,175,41,x.pedal<0?L"○  USB offline":L"●  USB-Midi   "+slot(x.pedal&127),x.pedal<0?dim:mint,13,true);
        int n=x.lastIn.load();
        label(210,451,100,41,n<0?L"IN   —":L"IN   "+noteName(n),dim,13,true);
        label(316,451,460,41,x.until>GetTickCount64()?x.message:x.log.empty()?(x.route.empty()?L"Ready":x.route):x.log.front(),text,13,true);
    }
    void mapView(){
        box(22,76,306,358,panel);
        btn(Tools,34,87,180,34,L"Mappings   ▾",active,blue);
        int count=0;
        for(int i=0;i<128;i++) if(x.notes[i])count++;
        label(243,87,74,34,to_wstring(count)+L" / 128",dim,13,true);
        int pages=std::max(1,(count+3)/4);
        x.page=std::clamp(x.page,0,pages-1);
        int index=0;
        for(int i=0;i<128;i++){
            int a=x.notes[i];if(!a)continue;
            int k=index++-x.page*4;if(k<0||k>=4)continue;
            int y=133+k*40;
            btn(Row+i,34,y,282,36,L"",x.selected==i?active:panel);
            label(46,y,84,36,noteName(i),x.selected==i?blue:dim,14,true);
            label(130,y,180,36,x.title(i),text,13,true);
        }
        if(!count)label(38,136,265,50,L"Select a note to add a mapping.",dim);
        btn(SceneTitle,34,301,282,34,x.scene().title.empty()?L"Name scene…":x.scene().title);
        btn(Run,34,342,282,34,L"▶   Run scene",active,mint);
        if(pages>1){
            btn(PrevPage,40,384,42,32,L"‹"); btn(NextPage,267,384,42,32,L"›");
            label(90,384,170,32,to_wstring(x.page+1)+L" / "+to_wstring(pages),dim,13,true,true);
        }
        box(342,76,444,358,panel);
        label(362,90,130,22,L"INPUT NOTE",dim,11,true);
        btn(PickNote,362,118,184,39,noteName(x.selected)+L"     ▾",tile,text,17);
        bool learning=x.learn!=-1;
        btn(Learn,556,118,210,39,learning?L"Waiting…  Cancel":L"Learn next note",learning?blue:active,learning?ink:blue);
        auto& steps=x.scene().steps;
        int a=x.action(),k=kind(a);
        if(k==Parameter&&x.pedal>=0){
            int b=blockOf(a),m=x.liveModel(b);
            label(501,90,265,22,m==modelOf(a)?L"Pedal   "+displayValue(x.fromPedal(b,knobOf(a))):L"Different model on pedal",m==modelOf(a)?mint:0xffffb16b,12,true);
        }
        btn(StepPick,362,163,124,29,L"Step "+to_wstring(x.step+1)+L" / "+to_wstring(std::max(int(steps.size()),x.step+1))+L"  ▾",tile,text,12);
        btn(AddStep,493,163,104,29,L"+ Step",active,blue,12);
        btn(DelayStep,604,163,162,29,L"Wait   "+to_wstring(a?steps[x.step].delay:0)+L" ms   ▾",tile,text,12);
        const wchar_t* names[]={L"Preset",L"Effect",L"Drums",L"Custom CC"};
        for(int i=0;i<4;i++){
            bool chosen=(k==Parameter?Module:k)==i+1;
            btn(Type+i,362+i*102,198,98,36,names[i],chosen?blue:tile,chosen?ink:text,13);
        }
        switch(k){
        case Empty:
            label(362,254,404,58,L"Choose an action above to map this note.",dim);
            break;
        case Preset:
            btn(PickPC,362,254,294,48,L"");
            label(374,254,248,48,presetLabel(x.presetNames,num(a)),text,15,true);
            label(623,254,28,48,L"▾",dim,15,true,true);
            label(661,254,107,48,L"Program "+to_wstring(num(a)),mint,14,true,true);
            break;
        case Module:case Parameter:{
            bool edit=k==Parameter;
            int b=edit?blockOf(a):num(a)-1;
            btn(PickFX,362,243,120,34,wstring(blocks[b])+L"   ▾");
            btn(TurnOn,490,243,68,34,L"On",!edit&&val(a)?active:tile,!edit&&val(a)?mint:dim);
            btn(TurnOff,564,243,68,34,L"Off",!edit&&!val(a)?active:tile,!edit&&!val(a)?mint:dim);
            btn(SetValue,638,243,128,34,edit&&x.pedal>=0?L"Read pedal":L"Set value",edit?active:tile,edit?mint:dim);
            if(edit){
                const auto& knob=knobFor(a);
                btn(PickModel,362,284,198,34,wstring(modelFor(a).name)+L"   ▾",tile,text,13);
                btn(PickKnob,568,284,198,34,wstring(knob.name)+L"   ▾",tile,text,13);
                btn(DownValue,362,325,36,33,L"−",tile,blue,18);
                btn(ValueBar,404,325,320,33,L"");
                int width=std::max(2,320*(valueOf(a)-knob.low)/(knob.high-knob.low));
                box(404,325,width,33,active,std::min(6,width/2));
                label(412,325,60,33,to_wstring(knob.low),dim,12);
                label(404,325,320,33,displayValue(a),mint,15,true,true);
                label(665,325,58,33,to_wstring(knob.high),dim,12,false,true);
                btn(UpValue,730,325,36,33,L"+",tile,blue,18);
            }
            break;
        }
        case Drums:
            label(362,254,180,48,L"Drum machine",text,15,true);
            btn(TurnOn,552,254,102,48,L"Play",val(a)?active:tile,val(a)?mint:dim);
            btn(TurnOff,664,254,102,48,L"Stop",val(a)?tile:active,val(a)?dim:mint);
            break;
        case Custom:
            btn(PickCC,362,254,197,48,L"CC   "+to_wstring(num(a))+L"     ▾");
            btn(PickValue,569,254,197,48,L"Value   "+to_wstring(val(a))+L"     ▾");
            break;
        }
        if(k!=Parameter)label(362,314,406,34,x.book.song().title+L"   /   All input channels",dim,13);
        if(a){
            btn(Clear,362,368,112,44,L"Remove",tile,dim);
            btn(SendNow,486,368,280,44,L"Send now     "+(k==Parameter?displayValue(a):wire(a)),blue,ink);
        }
    }
    void liveView(){
        box(22,76,764,157,panel);
        int current=x.pedal<0?-1:x.pedal&127;
        bool online=current>=0;
        box(40,97,76,23,online?0xff153e3d:tile,6);
        label(40,97,76,23,online?L"ACTIVE":L"NO DATA",online?mint:dim,11,true,true);
        label(126,90,384,36,online?presetLabel(x.presetNames,current):L"Waiting for Tank Pro via USB-Midi",online?text:dim,online?17:14,true);
        btn(PrevBank,520,90,40,34,L"‹");
        btn(PickBank,568,90,152,34,L"Bank   "+to_wstring(x.bank+1)+L"   ▾");
        btn(NextBank,728,90,40,34,L"›");
        for(int i=0;i<4;i++){
            int pc=x.bank*4+i;
            bool lit=current==pc;
            int left=40+i*184;
            auto name=presetName(x.presetNames,pc);
            btn(Grid+i,left,140,176,72,L"",lit?blue:tile);
            if(name.empty())label(left,140,176,72,slot(pc),lit?ink:text,24,true,true);
            else{
                label(left,147,176,23,slot(pc),lit?ink:blue,14,true,true);
                label(left+4,170,168,34,name,lit?ink:text,name.size()>13?13:16,true,true);
            }
        }
        box(22,247,764,187,panel);
        label(40,257,220,32,L"Effects and drums",text,17,true);
        label(490,257,280,32,online?L"Live via USB-Midi":L"Switch states unavailable",online?mint:dim,13,false,true);
        for(int i=0;i<11;i++){
            int a=40+(i%6)*123,b=291+(i/6)*66;
            bool known=online&&i<10;
            bool on=known&&(x.pedal&(1<<(7+i)));
            bool off=known&&!on;
            label(a,b,114,23,i<10?blocks[i]:L"DRUMS",on?mint:dim,12,true,true);
            btn(Switch+2*i,a,b+24,55,31,i<10?L"On":L"Play",on?mint:tile,on?ink:dim,13);
            btn(Switch+2*i+1,a+59,b+24,55,31,i<10?L"Off":L"Stop",off?0xffb3c1d5:tile,off?ink:dim,13);
        }
    }
};

#ifndef _WIN32
#include "dialogs.h"
#else
int pick(const Plugin& x,int id,int current,int a=0){
    HMENU root=CreatePopupMenu(),sub=root;
    int count=id==PickModel?catalog[blockOf(a)].count:id==PickKnob?modelFor(a).count:id==Channel?16:id==PickFX?10:id==PickPC?120:id==PickBank?30:128;
    int group=id==PickPC?12:16;
    for(int i=0;i<count;i++){
        if(count>32 && i%group==0){
            sub=CreatePopupMenu();
            int last=i+group-1;
            wstring title=id==PickPC?slot(i)+L" – "+slot(last):to_wstring(i)+L" – "+to_wstring(last);
            AppendMenuW(root,MF_POPUP,reinterpret_cast<UINT_PTR>(sub),title.c_str());
        }
        wstring s=id==PickModel?catalog[blockOf(a)].models[i].name:
            id==PickKnob?modelFor(a).knobs[i].name:id==PickNote?noteName(i):id==PickFX?blocks[i]:id==PickPC?presetLabel(x.presetNames,i)+L"    PC "+to_wstring(i):
            to_wstring(i+(id==Channel||id==PickBank));
        if(id==PickPC){
            for(size_t j=0;j<s.size();j++)if(s[j]==L'&')s.insert(j++,1,L'&');
        }
        AppendMenuW(sub,MF_STRING|(i==current?MF_CHECKED:0),i+1,s.c_str());
    }
    POINT pt;GetCursorPos(&pt);
    int choice=TrackPopupMenu(root,TPM_RETURNCMD|TPM_NONOTIFY,pt.x,pt.y,0,x.hwnd,nullptr);
    DestroyMenu(root);
    return choice?choice-1:current;
}
#endif
void reveal(Plugin& x){
    int prev=0;
    for(int i=0;i<x.selected;i++) if(x.notes[i])prev++;
    x.page=prev/4;
}
#include "actions.inl"
void click(Plugin& x,int id){
    if(id<0)return;
    int a=x.action(),next=a;
    if(x.locked && id!=Lock && id!=Expand && id!=SongNext && id!=SongPrev && id!=Songs && id!=Safe && id!=PadNext && id!=PadPrev && !(id>=Pad&&id<Pad+128))return;
    if(extraClick(x,id))return;
    if(id==Learn){ x.learn=x.learn==-1?-2:-1;return; }
    x.learn=-1;
    if(id>=Switch){
        int i=(id-Switch)/2;
        x.send(mapTo(i==10?Drums:Module,i==10?12:i+1,(id-Switch)%2?0:127));
    }else if(id>=Grid)x.send(mapTo(Preset,4*x.bank+id-Grid));
    else if(id>=Row){x.selected=id-Row;x.step=0;}
    else switch(id){
    case MapTab:x.tab=0;break;
    case LiveTab:x.tab=1;if(x.pedal>=0)x.bank=(x.pedal&127)/4;break;
    case Channel:x.channel=pick(x,id,x.channel);x.dirty();break;
    case PrevPage:x.page--;break;
    case NextPage:x.page++;break;
    case PrevBank:x.bank=(x.bank+29)%30;break;
    case NextBank:x.bank=(x.bank+1)%30;break;
    case PickBank:x.bank=pick(x,id,x.bank);break;
    case PickNote:x.step=0;x.selected=pick(x,id,x.selected);reveal(x);break;
    case Type:if(kind(a)!=Preset)next=mapTo(Preset,x.bank*4);break;
    case Type+1:if(kind(a)!=Module && kind(a)!=Parameter)next=mapTo(Module,1,127);break;
    case Type+2:if(kind(a)!=Drums)next=mapTo(Drums,12,127);break;
    case Type+3:if(kind(a)!=Custom)next=mapTo(Custom,1,127);break;
    case SetValue:
        if(kind(a)==Module)next=x.fromPedal(num(a)-1);
        else if(kind(a)==Parameter&&x.liveModel(blockOf(a))>=0)next=x.fromPedal(blockOf(a),x.liveModel(blockOf(a))==modelOf(a)?knobOf(a):0);
        break;
    case PickModel:{
        int m=pick(x,id,modelOf(a),a);
        if(m!=modelOf(a))next=x.liveModel(blockOf(a))==m?x.fromPedal(blockOf(a)):initial(blockOf(a),m);
        break;
    }
    case PickKnob:{
        int k=pick(x,id,knobOf(a),a);
        if(k!=knobOf(a))next=x.liveModel(blockOf(a))==modelOf(a)?x.fromPedal(blockOf(a),k):initial(blockOf(a),modelOf(a),k);
        break;
    }
    case DownValue:if(valueOf(a)>knobFor(a).low)next=a-1;break;
    case UpValue:if(valueOf(a)<knobFor(a).high)next=a+1;break;
    case Clear:next=0;break;
    case SendNow:x.send(a);break;
    case PickPC:next=mapTo(Preset,pick(x,id,num(a)));break;
    case PickFX:{
        int b=kind(a)==Parameter?blockOf(a):num(a)-1;
        int choice=pick(x,id,b);
        if(b!=choice)next=kind(a)==Parameter?x.fromPedal(choice):mapTo(Module,choice+1,val(a));
        break;
    }
    case TurnOn:case TurnOff:
        next=mapTo(kind(a)==Drums?Drums:Module,kind(a)==Parameter?blockOf(a)+1:num(a),id==TurnOn?127:0);
        break;
    case PickCC:next=mapTo(Custom,pick(x,id,num(a)),val(a));break;
    case PickValue:next=mapTo(Custom,num(a),pick(x,id,val(a)));break;
    }
    if(next!=a){x.setAction(next);reveal(x);}
}
static void tick(Plugin& x,HWND h){
    if(!IsWindowVisible(h)){x.armed=false;x.connected=false;x.pedal=-1;return;}
    auto now=GetTickCount64();
    names::watchUntil=now+500;
    bool refresh=false;
    auto log=[&](wstring s){
        x.log.push_front(std::move(s));if(x.log.size()>8)x.log.pop_back();refresh=true;
    };
    if(now>=x.checkRoute){
        x.checkRoute=now+1000;
        wstring route;
        auto& r=x.reaper;
        if(r.bind(x.host)){
            int output=int(r.get<double(*)(void*,const char*)>("GetMediaTrackInfo_Value")(r.track,"I_MIDIHWOUT"));
            char port[256]{};
            if(output<0)route=L"No direct MIDI output. Check track sends or select a hardware output.";
            else if(r.get<bool(*)(int,char*,int)>("GetMIDIOutputName")(output>>5,port,256))
                route=L"Output   /   "+toWide(port)+L"      ·      Use USB-Midi for parameter edits.";
            else route=L"MIDI output unavailable. Check REAPER preferences.";
        }
        if(route!=x.route){x.route=route;refresh=true;}
    }
    if(x.until&&now>=x.until){x.until=0;x.message.clear();refresh=true;}
    if(x.labels&&x.labelsDirty&&!x.dragSaved){x.labelsDirty=false;syncLabels(x);refresh=true;}
    int in=x.lastIn.load();if(in!=x.previousIn){x.previousIn=in;refresh=true;}
    int n=x.learn.load();
    if(n>=0){x.selected=n;x.step=0;x.learn=-1;reveal(x);refresh=true;}
    int seq=x.activity.load();
    if(seq!=x.logged){
        x.ignoreUntil=now+450;
        x.logged=std::max(x.logged,seq-8);
        while(x.logged<seq){
            auto e=x.history[unsigned(x.logged++)%128].load();
            int note=int(e>>32)-1;
            log(e<0?L"Host rejected output or scene queue full":
                (note>=0?noteName(note)+L"   →   ":L"To host   /   ")+nameOf(int(e),x.presetNames));
        }
    }
    int blocked=x.blocked.exchange(0);
    if(blocked){x.status(wstring(blocks[blocked-1])+L" model mismatch. Command skipped.");log(x.message);}
    names::Snapshot next;
    bool updated;
    {
        std::lock_guard guard(names::lock);
        updated=x.revision!=names::revision||x.pedal!=names::snapshot.state;
        if(updated){x.revision=names::revision;next=names::snapshot;}
    }
    if(x.armed&&(x.pedal<0||(updated&&next.state<0)||!x.reaper.bind(x.host))){
        x.armed=false;x.status(L"Capture stopped. Check the pedal and track.");refresh=true;
    }
    if(updated){
        if(x.armed&&now>x.ignoreUntil&&(x.reaper.playing()&1)){
            double time=x.reaper.position();
            auto add=[&](int i,int v){
                if(i<int(laneCount)&&v>=control(i).low&&v<=control(i).high&&x.take.size()<50000)
                    x.take.push_back({i,v,time});
            };
            if((x.pedal&127)!=(next.state&127))add(laneIndex(4096),next.state&127);
            else for(int b=0;b<10;b++){
                if(next.flags[b]!=x.rig.flags[b])add(laneIndex(4097+b),next.flags[b]);
                int m=x.liveModel(b);
                if(m<0||next.models[b]!=x.rig.models[b])continue;
                for(int k=0;k<catalog[b].models[m].count;k++)
                    if(next.values[b][k]!=x.rig.values[b][k])add(laneFor(b,m,k),next.values[b][k]);
            }
            if(x.take.size()>=50000){x.armed=false;x.status(L"Capture full");}
        }
        if(next.state<0){if(x.pedal>=0)log(L"USB feedback unavailable. Check cable and close other editors.");}
        else if(x.pedal!=next.state){
            wstring on;
            for(int b=0;b<10;b++)if(next.flags[b])on+=wstring(L" ")+blocks[b];
            log(L"USB   /   "+slot(next.state&127)+L"   /   "+(on.empty()?L"All off":on));
        }
        x.rig=next;x.pedal=next.state;
        for(int b=0;b<10;b++)x.modelIds[b]=x.liveModel(b);
        x.connected=x.pedal>=0;
        if(x.connected&&(x.pedal&127)!=x.followed){x.followed=x.pedal&127;x.bank=x.followed/4;}
        refresh=true;
    }
    if(refresh)InvalidateRect(h,nullptr,FALSE);
}
#ifndef _WIN32
#include "editor.h"
#else
LRESULT CALLBACK editor(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    auto ptr=reinterpret_cast<Plugin*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(msg==WM_NCCREATE){
        ptr=static_cast<Plugin*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(ptr));
    }
    if(!ptr)return DefWindowProcW(h,msg,wp,lp);
    Plugin& x=*ptr;
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps;HDC dc=BeginPaint(h,&ps);
        RECT r;GetClientRect(h,&r);
        HDC buf=CreateCompatibleDC(dc);
        HBITMAP image=CreateCompatibleBitmap(dc,r.right,r.bottom);
        auto old=SelectObject(buf,image);
        {
            Graphics g(buf);g.Clear(bg);g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
            g.TranslateTransform(float((r.right-W*x.scale)/2),float((r.bottom-H*x.scale)/2));
            g.ScaleTransform(float(x.scale),float(x.scale));
            View{x,&g,-1,-1}.draw();
        }
        BitBlt(dc,0,0,r.right,r.bottom,buf,0,0,SRCCOPY);
        SelectObject(buf,old);DeleteObject(image);DeleteDC(buf);EndPaint(h,&ps);
        return 0;
    }
    case WM_CAPTURECHANGED:x.drag=-1;x.dragSaved=false;return 0;
    case WM_LBUTTONDBLCLK:case WM_LBUTTONDOWN:case WM_MOUSEMOVE:case WM_LBUTTONUP:{
        RECT rect;GetClientRect(h,&rect);
        View v{x,nullptr,int((GET_X_LPARAM(lp)-rect.right/2)/x.scale+W/2),int((GET_Y_LPARAM(lp)-rect.bottom/2)/x.scale+H/2)};
        v.draw();
        if(msg==WM_LBUTTONDOWN||msg==WM_LBUTTONDBLCLK){
            SetFocus(h);
            if(v.hit==ValueBar)SetCapture(h);
            if(v.hit>=KnobStart&&v.hit<KnobStart+12){
                int b=x.board,k=v.hit-KnobStart,m=x.liveModel(b);
                if(m<0)return 0;
                if(msg==WM_LBUTTONDBLCLK){x.send(initial(b,m,k));return 0;}
                x.drag=k;x.dragModel=m;x.draggingY=v.my;x.sentAt=0;x.sentValue=x.preview=x.starting=x.rig.values[b][k];SetCapture(h);
            }
        }
        if(GetCapture()==h&&x.drag>=0){
            int b=x.board,k=x.drag,m=x.dragModel;
            auto& knob=catalog[b].models[m].knobs[k];
            double step=(wp&MK_SHIFT)?0.25:std::max(1.,(knob.high-knob.low)/140.);
            x.preview=std::clamp(x.starting+int(std::round((x.draggingY-v.my)*step)),knob.low,knob.high);
            auto now=GetTickCount64();
            if(x.liveModel(b)!=m)ReleaseCapture();
            else if(x.preview!=x.sentValue&&(msg==WM_LBUTTONUP||now-x.sentAt>=45)){
                x.send(parameter(b,m,k,x.preview));x.sentAt=now;x.sentValue=x.preview;
            }
            if(msg==WM_LBUTTONUP)ReleaseCapture();
            InvalidateRect(h,nullptr,FALSE);
        }else if(GetCapture()==h){
            int a=x.action();
            if(kind(a)==Parameter){
                const auto& knob=knobFor(a);
                int value=knob.low+int(std::round(std::clamp((v.mx-404)/319.,0.,1.)*(knob.high-knob.low)));
                if(value!=valueOf(a)){
                    x.setAction(a+value-valueOf(a),!x.dragSaved);x.dragSaved=true;InvalidateRect(h,nullptr,FALSE);
                }
            }
            if(msg==WM_LBUTTONUP)ReleaseCapture();
        }else if(msg==WM_LBUTTONUP)click(x,v.hit);
        if(msg==WM_LBUTTONUP || x.hover!=v.hit){
            x.hover=v.hit;InvalidateRect(h,nullptr,FALSE);
        }
        SetCursor(LoadCursor(nullptr,v.hit<0?IDC_ARROW:IDC_HAND));return 0;
    }
    case WM_TIMER:tick(x,h);return 0;
    case WM_CLOSE:if(x.originalParent)toggleFull(x);return 0;
    case WM_KEYDOWN:
        if(wp==VK_ESCAPE){x.locked=false;if(x.originalParent)toggleFull(x);}
        else if(x.tab!=4)return DefWindowProcW(h,msg,wp,lp);
        else if(lp&(1<<30))return 0;
        else if(wp==VK_F11)toggleFull(x);
        else if(wp==VK_LEFT||wp==VK_RIGHT)click(x,wp==VK_LEFT?SongPrev:SongNext);
        else if(wp>='1'&&wp<='8'){
            int i=x.showPage*8+int(wp-'1');auto list=x.assigned();
            if(i<int(list.size()))x.send(-list[i]-1);
        }
        InvalidateRect(h,nullptr,FALSE);return 0;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
static void destroyGui(P p){
    auto& x=self(p);
    x.armed=false;x.locked=false;x.connected=false;x.pedal=-1;if(x.originalParent)toggleFull(x);
    if(x.hwnd){DestroyWindow(x.hwnd);x.hwnd=nullptr;}
    x.learn=-1;
}
static bool guiSupported(P,const char* api,bool floating){
    return !floating && api && !strcmp(api,CLAP_WINDOW_API_WIN32);
}
static const clap_plugin_gui_t gui={
    guiSupported,
    [](P,const char** api,bool* floating){*api=CLAP_WINDOW_API_WIN32;*floating=false;return true;},
    guiSupported,destroyGui,
    [](P p,double s){
        auto& x=self(p);
        if(!(s>=0.65 && s<=4))return false;
        x.scale=s;
        if(x.hwnd)SetWindowPos(x.hwnd,nullptr,0,0,int(W*s),int(H*s),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        return true;
    },
    [](P p,uint32_t* w,uint32_t* h){*w=uint32_t(W*self(p).scale);*h=uint32_t(H*self(p).scale);return true;},
    [](P){return true;},[](P,clap_gui_resize_hints_t* hints){*hints={true,true,true,W,H};return true;},
    [](P,uint32_t* w,uint32_t* h){
        double s=std::clamp(std::min(double(*w)/W,double(*h)/H),0.65,4.);
        *w=uint32_t(std::round(W*s));*h=uint32_t(std::round(H*s));return true;
    },[](P p,uint32_t w,uint32_t h){
        auto& x=self(p);if(!w||!h||x.originalParent)return false;
        x.scale=std::min(double(w)/W,double(h)/H);
        if(x.hwnd)SetWindowPos(x.hwnd,nullptr,0,0,w,h,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        return true;
    },
    [](P p,const clap_window_t* parent){
        auto& x=self(p);
        if(!guiSupported(p,parent->api,false)||x.hwnd)return false;
        x.hwnd=CreateWindowExW(0,className,L"Tank Pro MIDI",WS_CHILD|WS_CLIPSIBLINGS,
            0,0,int(W*x.scale),int(H*x.scale),static_cast<HWND>(parent->win32),nullptr,module,&x);
        if(!x.hwnd)return false;
        SetTimer(x.hwnd,1,33,nullptr);return true;
    },
    [](P,const clap_window_t*){return false;},[](P,const char*){},
    [](P p){if(!self(p).hwnd)return false;ShowWindow(self(p).hwnd,SW_SHOWNA);return true;},
    [](P p){auto& x=self(p);if(x.originalParent)toggleFull(x);x.armed=false;x.connected=false;x.pedal=-1;if(self(p).hwnd)ShowWindow(self(p).hwnd,SW_HIDE);self(p).learn=-1;return true;}
};
#endif
static const void* extension(P,const char* id){
    if(!strcmp(id,CLAP_EXT_PARAMS))return &params;
    if(!strcmp(id,CLAP_EXT_NOTE_PORTS))return &ports;
    if(!strcmp(id,CLAP_EXT_STATE))return &stateExt;
    if(!strcmp(id,CLAP_EXT_GUI))return &gui;
    return nullptr;
}
static const clap_plugin_factory_t factory={
    [](const clap_plugin_factory_t*)->uint32_t{return 1;},
    [](const clap_plugin_factory_t*,uint32_t i){return i?nullptr:&descriptor;},
    [](const clap_plugin_factory_t*,const clap_host_t* host,const char* id)->P{
        if(strcmp(id,descriptor.id)||!clap_version_is_compatible(host->clap_version))return nullptr;
        auto x=new(std::nothrow) Plugin(host);
        if(!x)return nullptr;
        x->api={&descriptor,x,[](P p){names::start(self(p).host,self(p).presetNames);return true;},[](P p){names::stop(self(p).host);destroyGui(p);delete &self(p);},
            [](P p,double rate,uint32_t,uint32_t){self(p).rate=rate;self(p).queued=0;return true;},[](P){},[](P){return true;},[](P){},
            [](P p){self(p).queued=0;self(p).tail=self(p).head.load();},
            [](P p,const clap_process_t* process){return self(p).process(process);},extension,[](P p){
                auto& plugin=self(p);
#ifdef _WIN32
                plugin.labelsDirty=true;
                names::update(plugin.host,plugin.presetNames);
                if(plugin.hwnd)InvalidateRect(plugin.hwnd,nullptr,FALSE);
#else
                if(names::update(plugin.host,plugin.presetNames)){
                    plugin.labelsDirty=true;
                    InvalidateRect(plugin.hwnd,nullptr,false);
                }
                if(plugin.hwnd)pump(plugin);
#endif
            }};
        return &x->api;
    }
};
static int users=0;
extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry={
    CLAP_VERSION,
    [](const char*){
        if(users){users++;return true;}
#ifdef _WIN32
        GdiplusStartupInput input;
        if(GdiplusStartup(&token,&input,nullptr)!=Ok)return false;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,className,&module);
        WNDCLASSW cls{};cls.style=CS_DBLCLKS;cls.hInstance=module;cls.lpszClassName=className;cls.lpfnWndProc=editor;
        if(!RegisterClassW(&cls)){GdiplusShutdown(token);return false;}
#endif
        users=1;return true;
    },
    [](){
        if(--users==0){
#ifdef _WIN32
            UnregisterClassW(className,module);GdiplusShutdown(token);
#endif
        }
    },
    [](const char* id)->const void*{return !strcmp(id,CLAP_PLUGIN_FACTORY_ID)?&factory:nullptr;}
};
