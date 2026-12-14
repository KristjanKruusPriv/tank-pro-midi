#pragma once
namespace names {
using List=char[120][36];
static std::thread worker;
static std::mutex lifecycle,lock;
static std::vector<const clap_host_t*> hosts;
static List latest{};
static std::atomic<ULONGLONG> watchUntil{0};
static std::atomic<bool> stopEvent{false};
struct Snapshot {
    int state=-1;
    uint8_t order[10]{},flags[10]{},models[10]{};
    int16_t values[10][12]{};
};
static Snapshot snapshot;
static unsigned revision;
static void publish(const Snapshot& s){
    std::lock_guard guard(lock);
    if(!memcmp(&snapshot,&s,sizeof(s)))return;
    snapshot=s;
    ++revision;
}

struct Reader {
    RtMidiIn in;
    RtMidiOut out;
    uint8_t bytes[2048]{};
    unsigned received=0;
    template<class T>static int port(T& device){
        int found=-1;
        for(unsigned i=0;i<device.getPortCount();++i){
            auto s=device.getPortName(i);
            if(!strcasestr(s.c_str(),"USB-Midi")&&!strcasestr(s.c_str(),"Sinco-Midi")&&!strcasestr(s.c_str(),"Tank Pro"))continue;
            if(found>=0)return -1;
            found=int(i);
        }
        return found;
    }
    bool open(){
        int a=port(in),b=port(out);
        if(a<0||b<0)return false;
        in.ignoreTypes(false,true,true);
        in.openPort(a,"TP feedback");
        out.openPort(b,"TP query");
        return true;
    }
    bool request(const uint8_t* data,unsigned length){
        out.sendMessage(data,length);
        std::vector<unsigned char> reply;
        auto until=GetTickCount64()+900;
        while(!stopEvent&&GetTickCount64()<until){
            in.getMessage(&reply);
            if(reply.size()>=10&&reply.size()<=sizeof(bytes)&&!memcmp(reply.data(),data,4)&&reply.back()==0xf7){
                received=unsigned(reply.size());memcpy(bytes,reply.data(),received);return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        return false;
    }
    bool unpack(unsigned start,unsigned bits,unsigned acc,uint8_t* dest,unsigned count){
        for(unsigned i=start;i+1<received;i++){
            if(bytes[i]>127)return false;
            acc|=unsigned(bytes[i])<<bits;
            bits+=7;
            if(bits>=8){
                *dest++=uint8_t(acc);
                if(!--count)return true;
                acc>>=8;bits-=8;
            }
        }
        return false;
    }
    bool identify(){
        static const uint8_t identify[]={0xf0,0,0x32,0x45,0,0,0,0x40,127,0xf7};
        uint8_t model[9];
        return request(identify,sizeof(identify))&&unpack(8,1,bytes[7]>>6,model,sizeof(model))
            && !memcmp(model,"TANK PRO_",9);
    }
    // Output needs one extra byte for the reply checksum.
    bool readChunk(const uint8_t (&cmd)[20],uint8_t* dest,unsigned size){
        if(!request(cmd,sizeof(cmd))||received<19||memcmp(bytes+6,cmd+6,11)
            ||(bytes[4]+128u*bytes[5])!=((size+8)*8+1)
            ||!unpack(17,0,0,dest,size+1))return false;
        uint8_t sum=0;
        for(unsigned j=0;j<=size;j++)sum+=dest[j];
        return sum==uint8_t(cmd[17]+128u*cmd[18]);
    }
    int status(Snapshot& s){
        // SETTINGS bytes 0..1 and PRESET_EDIT bytes 34..303.
        static constexpr uint8_t slot[]={240,0,50,13,65,0,0,0,2,0,0,0,0,34,0,0,0,89,1,247};
        static constexpr uint8_t edit[]={240,0,50,13,65,0,0,0,2,34,0,0,0,97,33,0,0,58,1,247};
        uint8_t before[3],after[3],raw[271];
        if(!readChunk(slot,before,2)||before[0]>=120||before[0]!=before[1]||
           !readChunk(edit,raw,270)||!readChunk(slot,after,2)||memcmp(before,after,2))return -1;
        memcpy(s.order,raw,10);memcpy(s.flags,raw+10,10);
        memcpy(s.models,raw+20,10);memcpy(s.values,raw+30,240);
        int state=before[0],seen=0;
        for(int i=0;i<10;i++){
            if(s.flags[i]>1||s.order[i]>=10||(seen&(1<<s.order[i])))return -1;
            seen|=1<<s.order[i];
            state|=s.flags[i]<<(7+i);
        }
        return state;
    }
    bool read(List& result){
        // GLOBAL preset name table at 1<<21. Requests match tankpro.sysex.encode
        // for chunks of 1015, 1015 and 10 bytes.
        static const uint8_t reads[][20]={
            {240,0,50,13,65,0,0,0,2,0,0,0,1,119,126,0,0,113,0,247},
            {240,0,50,13,65,0,0,0,2,119,7,0,1,119,126,0,0,119,0,247},
            {240,0,50,13,65,0,0,0,2,110,15,0,1,39,1,0,0,108,0,247}
        };
        uint8_t raw[120*17+1];
        unsigned offset=0;
        for(auto& cmd:reads){
            unsigned size=offset==2030?10:1015;
            if(!readChunk(cmd,raw+offset,size))return false;
            offset+=size;
        }
        for(int i=0;i<120;i++){
            wchar_t name[18]{};
            int n=0;
            for(;n<17 && raw[17*i+n];n++){
                unsigned c=raw[17*i+n];
                name[n]=wchar_t(c<32||(c>=127&&c<160)?32:c);
            }
            while(n && name[n-1]==' ')name[--n]=0;
            auto first=name;
            while(*first==' ')++first;
            strcpy_s(result[i],utf8(first).c_str());
        }
        return true;
    }
};


static void run(){
    uint64_t next=0;
    int failures=0;
    std::unique_ptr<Reader> reader;
    while(!stopEvent){
        bool watching=GetTickCount64()<watchUntil;
        try{
            if(!reader){
                reader=std::make_unique<Reader>();
                if(!reader->open()||!reader->identify())throw std::runtime_error("No pedal");
                next=0;
            }
            auto& r=*reader;
            if(!watching&&!r.identify())throw std::runtime_error("Disconnected");
            if(watching){
                Snapshot s;s.state=r.status(s);
                if(s.state<0)throw std::runtime_error("No feedback");
                publish(s);
            }else publish({});
            failures=0;
            List fresh{};
            if(GetTickCount64()>=next&&r.read(fresh)){
                next=GetTickCount64()+60000;
                std::lock_guard guard(lock);
                if(memcmp(latest,fresh,sizeof(fresh))){
                    memcpy(latest,fresh,sizeof(fresh));
                    for(auto h:hosts)h->request_callback(h);
                }
            }
        }catch(...){reader.reset();if(++failures>=3){publish({});next=0;}}
        for(int i=0;i<(watching&&failures<3?6:90)&&!stopEvent;i++){
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            if(!watching&&GetTickCount64()<watchUntil)break;
        }
    }
}
static void start(const clap_host_t* host,List& result){
    std::lock_guard outer(lifecycle);
    std::lock_guard guard(lock);
    if(hosts.empty()){
        stopEvent=false;
        try{worker=std::thread(run);}catch(...){}
    }
    hosts.push_back(host);memcpy(result,latest,sizeof(result));
}
static void stop(const clap_host_t* host){
    std::lock_guard outer(lifecycle);
    {
        std::lock_guard guard(lock);
        auto it=std::find(hosts.begin(),hosts.end(),host);
        if(it!=hosts.end())hosts.erase(it);
        if(!hosts.empty())return;
        stopEvent=true;snapshot={};++revision;
    }
    if(worker.joinable())worker.join();
}
static bool update(const clap_host_t* host,List& result){
    {
        std::lock_guard guard(lock);
        if(!memcmp(result,latest,sizeof(result)))return false;
        memcpy(result,latest,sizeof(result));
    }
    auto params=static_cast<const clap_host_params_t*>(host->get_extension(host,CLAP_EXT_PARAMS));
    if(params)params->rescan(host,CLAP_PARAM_RESCAN_TEXT);
    return true;
}
}
