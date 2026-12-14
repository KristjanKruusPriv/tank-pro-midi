#include "tank_midi.cpp"
#include <cassert>
#ifndef _WIN32
static void testEditor(){
    clap_host_t host{};
    host.get_extension=[](const clap_host_t*,const char*)->const void*{return nullptr;};
    host.request_callback=[](const clap_host_t*){};
    Plugin x(&host);
    x.api.plugin_data=&x;
    auto p=&x.api;
    clap_window_t parent{};
    parent.api=platform;
#ifdef __APPLE__
    [NSApplication sharedApplication];
    auto view=[[NSView alloc] initWithFrame:NSMakeRect(0,0,W,H)];
    parent.cocoa=(__bridge void*)view;
#else
    auto display=XOpenDisplay(nullptr);
    assert(display);
    parent.x11=DefaultRootWindow(display);
#endif
    assert(gui.create(p,platform,false));
    assert(gui.set_parent(p,&parent));
    assert(gui.show(p));
    names::Snapshot rig;
    rig.state=16;rig.models[2]=15;rig.values[2][0]=-3;
    for(int i=0;i<10;i++)rig.order[i]=i;
    names::publish(rig);
    for(int i=0;i<6;i++){
        pointerEvent(x,1,190+i*94,35,false,false);
        pointerEvent(x,2,190+i*94,35,false,false);
        pump(x);
        assert(x.tab==i);
#ifdef __APPLE__
        NSImage* image=[[NSImage alloc] initWithSize:NSMakeSize(W,H)];
        [image lockFocusFlipped:YES];
        [x.hwnd->view drawRect:NSMakeRect(0,0,W,H)];
        [image unlockFocus];
#else
        XSync(x.hwnd->display,False);
#endif
    }
    assert(x.fromPedal(2)==pitch(-3));
    assert(gui.hide(p));
    gui.destroy(p);
#ifndef __APPLE__
    XCloseDisplay(display);
#endif
}
#endif
int main(){
#ifndef _WIN32
    if(std::getenv("TP_TEST_GUI")){
#ifdef __APPLE__
        @autoreleasepool {testEditor();}
#else
        testEditor();
#endif
    }
#endif
    for(int b=0;b<10;b++)for(int m=0;m<catalog[b].count;m++){
        auto& model=catalog[b].models[m];
        for(int k=0;k<model.count;k++){
            auto& knob=model.knobs[k];
            assert(valid(initial(b,m,k)));
            for(int v:{knob.low,knob.initial,knob.high}){
                int a=parameter(b,m,k,v);
                assert(valid(a)&&blockOf(a)==b&&modelOf(a)==m&&knobOf(a)==k&&valueOf(a)==v);
            }
            assert(laneFor(b,m,k)<int(laneCount));
        }
    }
    assert(!valid(parameter(10,0,0,0))&&!valid(parameter(2,15,1,0))&&!valid(pitch(13)));
    clap_host_t host{};
    host.get_extension=[](const clap_host_t*,const char*)->const void*{return nullptr;};
    Plugin x(&host);
    x.pedal=16;x.rig.models[2]=15;x.rig.values[2][0]=-3;
    assert(x.fromPedal(2)==pitch(-3));
    click(x,AddStep);click(x,Type+1);
    assert(x.scene().steps.size()==2&&x.scene().steps[1].delay==350);
    click(x,Clear);
    assert(x.step==0&&x.scene().steps.size()==1);
    x.book.songs.push_back(Song{});
    click(x,SongNext);
    assert(x.assigned().empty());
    click(x,SongPrev);
    assert(x.assigned().size()==4);
    x.book.songs.pop_back();
    x.selected=60;
    click(x,StageTab);click(x,Lock);click(x,MapTab);assert(x.tab==4);
    click(x,Lock);click(x,MapTab);assert(x.tab==0);
    x.api.plugin_data=&x;
    std::vector<uint8_t> bytes;
    clap_ostream_t out{&bytes,[](const clap_ostream_t* s,const void* p,uint64_t len)->int64_t{
        auto& data=*static_cast<std::vector<uint8_t>*>(s->ctx);
        data.assign(static_cast<const uint8_t*>(p),static_cast<const uint8_t*>(p)+len);return len;
    }};
    x.scene().steps={{pitch(-2),0},{mapTo(Module,9,127),350}};
    x.scene().title=L"Chorus";
    x.book.songs.push_back(Song{});
    x.book.stars={0,642};
    x.book.safe=16;
    x.publishMap();
    auto serialized=x.book.encode();
    Setlist trial;
    assert(trial.decode(serialized)&&trial.encode()==serialized);
    auto invalid=Json::parse(serialized);
    auto& rows=invalid["songs"][0]["notes"];
    rows.push_back(Json(rows[0]));
    assert(!trial.decode(invalid.dump()));
    rows.erase(rows.end()-1);
    rows[0]["steps"][1]["delay_ms"]=5001;
    assert(!trial.decode(invalid.dump()));
    x.trigger(60,12);
    assert(x.queued==2&&x.queue[0].due==12&&x.queue[1].due==16812);
    assert(x.queue[0].action==pitch(-2)&&x.queue[1].action==mapTo(Module,9,127));
    x.queued=0;
    x.connected=true;x.modelIds[2]=0;
    x.emit(nullptr,0,pitch(-2));
    assert(x.blocked==3);
    x.connected=false;
    x.automation[0]=16;
    assert(save(&x.api,&out));
    auto pos=bytes.data();
    clap_istream_t in{&pos,[](const clap_istream_t* s,void* p,uint64_t len)->int64_t{
        auto& ptr=*static_cast<uint8_t**>(s->ctx);
        memcpy(p,ptr,len);ptr+=len;return len;
    }};
    x.book=Setlist{};x.publishMap();
    assert(load(&x.api,&in)&&x.notes[60]==pitch(-2)&&x.automation[0]==16);
    assert(x.book.encode()==serialized);
    pos=bytes.data();bytes[248]=255;
    assert(!load(&x.api,&in));
    bytes.assign(512,0);memcpy(bytes.data(),"TPM",3);bytes[3]=2;bytes[185]=5;bytes[186]=10;pos=bytes.data();
    assert(load(&x.api,&in)&&x.notes[60]==pitch(-2));
    pos=bytes.data();bytes[3]=1;bytes[185]=Preset;bytes[186]=16;
    assert(load(&x.api,&in)&&x.notes[60]==mapTo(Preset,16)&&x.automation[0]==0);
    assert(laneCount==653 && lanes[0].id==1);
    struct Result {int count;std::array<uint8_t,22> data;} result{};
    clap_output_events_t events{&result,[](const clap_output_events_t* o,const clap_event_header_t* h){
        assert(h->type==CLAP_EVENT_MIDI_SYSEX && h->time==42);
        auto& got=*static_cast<Result*>(o->ctx);
        auto syx=reinterpret_cast<const clap_event_midi_sysex_t*>(h);
        assert(syx->size==got.data.size());
        memcpy(got.data.data(),syx->buffer,syx->size);got.count++;return true;
    }};
    for(uint32_t i=0;i<642;i++){
        clap_param_info_t info{};
        assert(params.get_info(&x.api,i,&info));
        assert(laneIndex(info.id)==i);
        const auto& l=lanes[i];
        clap_event_param_value_t event{};
        event.header.time=42;
        event.param_id=info.id;
        result.count=0;
        for(int v=minimum(i);v<=control(i).high;v++){
            char label[32];double parsed;
            assert(params.value_to_text(&x.api,info.id,v,label,32));
            assert(params.text_to_value(&x.api,info.id,label,&parsed)&&parsed==v);
            event.value=v;
            x.automate(&event.header,&events);
            x.automate(&event.header,&events);
            assert(result.count==v-minimum(i));
            if(result.count)assert(result.data==parameterMessage(parameter(l.block,l.model,l.knob,v)));
        }
    }
    struct Midi {int count; unsigned char status,number,value;} midi{};
    clap_output_events_t outMidi{&midi,[](const clap_output_events_t* o,const clap_event_header_t* h){
        assert(h->type==CLAP_EVENT_MIDI && h->time==42);
        auto& got=*static_cast<Midi*>(o->ctx);
        auto evt=reinterpret_cast<const clap_event_midi_t*>(h);
        got={got.count+1,evt->data[0],evt->data[1],evt->data[2]};return true;
    }};
    x.channel=4;
    for(uint32_t i=642;i<laneCount;i++){
        clap_param_info_t info{};
        assert(params.get_info(&x.api,i,&info));
        assert(info.flags & CLAP_PARAM_IS_ENUM);
        assert(info.min_value==-1 && info.default_value==-1 && info.max_value==(i==642?119:1));
        clap_event_param_value_t event{};
        event.header.time=42;event.param_id=info.id;midi.count=0;
        for(int v=-1;v<=info.max_value;v++){
            char label[32];double parsed;
            assert(params.value_to_text(&x.api,info.id,v,label,32));
            assert(params.text_to_value(&x.api,info.id,label,&parsed)&&parsed==v);
            event.value=v;
            x.automate(&event.header,&outMidi);
            x.automate(&event.header,&outMidi);
            assert(midi.count==v+1);
            if(v<0)continue;
            if(i==642)assert(midi.status==0xc4 && midi.number==v);
            else assert(midi.status==0xb4 && midi.number==i-642 && midi.value==v*127);
        }
    }
    assert(save(&x.api,&out));
    for(auto& a:x.automation)a=0;
    pos=bytes.data();
    assert(load(&x.api,&in));
    for(uint32_t i=0;i<laneCount;i++)assert(x.automation[i]==control(i).high-minimum(i));
    bytes[3]=4;pos=bytes.data();assert(load(&x.api,&in)&&x.notes[60]==mapTo(Preset,16));
    bytes[3]=3;bytes[mapEnd]=16;pos=bytes.data();
    assert(load(&x.api,&in)&&x.automation[0]==16&&x.automation[1]==0);
}