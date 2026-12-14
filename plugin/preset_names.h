#pragma once
#include <mmsystem.h>
#include <mutex>
#include <thread>
#include <vector>

// The name reader owns the WinMM ports only during a read. No preset writes.
namespace names {
using List = char[120][36];
static HANDLE stopEvent;
static std::thread worker;
static std::mutex lifecycle,lock;
static std::vector<const clap_host_t*> hosts;
static List latest{};
// Visible editor instances renew this shared polling request.
static std::atomic<ULONGLONG> watchUntil{0};

static wstring cachePath(){
    wchar_t folder[MAX_PATH];
    DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",folder,MAX_PATH);
    if(!n||n>=MAX_PATH)return {};
    return wstring(folder)+L"\\TankProMIDI";
}
static void readCache(List& result){
    auto folder=cachePath();
    FILE* file=nullptr;
    if(folder.empty()||_wfopen_s(&file,(folder+L"\\preset-names.bin").c_str(),L"rb"))return;
    if(fread(result,1,sizeof(result),file)!=sizeof(result))memset(result,0,sizeof(result));
    fclose(file);
    for(auto& name:result)name[sizeof(name)-1]=0;
}
static void saveCache(const List& names){
    auto folder=cachePath();
    if(folder.empty())return;
    CreateDirectoryW(folder.c_str(),nullptr);
    auto tmp=folder+L"\\names-"+to_wstring(GetCurrentProcessId())+L".tmp";
    FILE* file=nullptr;
    if(_wfopen_s(&file,tmp.c_str(),L"wb"))return;
    bool ok=fwrite(names,1,sizeof(names),file)==sizeof(names);
    if(!fclose(file)&&ok&&MoveFileExW(tmp.c_str(),(folder+L"\\preset-names.bin").c_str(),MOVEFILE_REPLACE_EXISTING))return;
    DeleteFileW(tmp.c_str());
}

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
    HMIDIIN in=nullptr;
    HMIDIOUT out=nullptr;
    MIDIHDR rx{};
    uint8_t bytes[2048]{};
    ~Reader(){
        if(in){
            midiInReset(in);
            if(rx.dwFlags&MHDR_PREPARED)midiInUnprepareHeader(in,&rx,sizeof(rx));
            midiInClose(in);
        }
        if(out)midiOutClose(out);
    }
    bool open(UINT input,UINT output){
        rx.lpData=reinterpret_cast<char*>(bytes);
        rx.dwBufferLength=sizeof(bytes);
        return !midiOutOpen(&out,output,0,0,CALLBACK_NULL)
            && !midiInOpen(&in,input,0,0,CALLBACK_NULL)
            && !midiInPrepareHeader(in,&rx,sizeof(rx)) && !midiInStart(in);
    }
    bool request(const uint8_t* data,DWORD length){
        if(midiInAddBuffer(in,&rx,sizeof(rx)))return false;
        MIDIHDR tx{};
        tx.lpData=reinterpret_cast<LPSTR>(const_cast<uint8_t*>(data));
        tx.dwBufferLength=length;
        if(midiOutPrepareHeader(out,&tx,sizeof(tx)))return false;
        bool sent=!midiOutLongMsg(out,&tx,sizeof(tx));
        auto deadline=GetTickCount64()+900;
        while(sent && (!(rx.dwFlags&MHDR_DONE)||!(tx.dwFlags&MHDR_DONE))){
            if(WaitForSingleObject(stopEvent,5)!=WAIT_TIMEOUT||GetTickCount64()>=deadline){
                sent=false;break;
            }
        }
        if(!(tx.dwFlags&MHDR_DONE))midiOutReset(out);
        midiOutUnprepareHeader(out,&tx,sizeof(tx));
        return sent && rx.dwBytesRecorded>=10 && !memcmp(data,bytes,4)
            && bytes[rx.dwBytesRecorded-1]==0xf7;
    }
    bool unpack(unsigned start,unsigned bits,unsigned acc,uint8_t* dest,unsigned count){
        for(unsigned i=start;i+1<rx.dwBytesRecorded;i++){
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
        if(!request(cmd,sizeof(cmd))||rx.dwBytesRecorded<19||memcmp(bytes+6,cmd+6,11)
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
            if(!WideCharToMultiByte(CP_UTF8,0,first,-1,result[i],36,nullptr,nullptr))return false;
        }
        return true;
    }
};

static bool ports(UINT& input,UINT& output){
    input=output=UINT_MAX;
    for(UINT i=0;i<midiInGetNumDevs();i++){
        MIDIINCAPSW caps{};
        if(!midiInGetDevCapsW(i,&caps,sizeof(caps))&&!_wcsicmp(caps.szPname,L"USB-Midi")){
            if(input!=UINT_MAX)return false;
            input=i;
        }
    }
    for(UINT i=0;i<midiOutGetNumDevs();i++){
        MIDIOUTCAPSW caps{};
        if(!midiOutGetDevCapsW(i,&caps,sizeof(caps))&&!_wcsicmp(caps.szPname,L"USB-Midi")){
            if(output!=UINT_MAX)return false;
            output=i;
        }
    }
    return input!=UINT_MAX&&output!=UINT_MAX;
}

static void run(){
    ULONGLONG next=0,probe=0;
    int failures=0;
    do{
        auto now=GetTickCount64();
        bool watching=now<watchUntil.load();
        if(!watching){
            publish({});
            if(now<probe)continue;
        }
        probe=now+2000;
        UINT input,output;
        if(!ports(input,output)){next=0;publish({});continue;}
        bool refresh=now>=next;
        if(!refresh&&!watching)continue;
        List fresh{};
        {
            Reader reader;
            if(!reader.open(input,output)||!reader.identify()){if(++failures>=3)publish({});continue;}
            if(watching){
                Snapshot s;s.state=reader.status(s);
                if(s.state>=0){failures=0;publish(s);}
                else if(++failures>=3)publish({});
            }
            if(!refresh||!reader.read(fresh))continue;
        }
        next=GetTickCount64()+60000;
        if(!memcmp(latest,fresh,sizeof(fresh)))continue;
        saveCache(fresh);
        std::lock_guard guard(lock);
        memcpy(latest,fresh,sizeof(fresh));
        for(auto host:hosts)host->request_callback(host);
    }while(WaitForSingleObject(stopEvent,115)==WAIT_TIMEOUT);
}

static void start(const clap_host_t* host,List& result){
    std::lock_guard lifecycleGuard(lifecycle);
    std::lock_guard guard(lock);
    if(hosts.empty()){
        snapshot={};++revision;
        watchUntil=0;
        readCache(latest);
        stopEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if(stopEvent){
            try {worker=std::thread(run);}
            catch(const std::system_error&){CloseHandle(stopEvent);stopEvent=nullptr;}
        }
    }
    hosts.push_back(host);
    memcpy(result,latest,sizeof(result));
}
static void stop(const clap_host_t* host){
    std::lock_guard lifecycleGuard(lifecycle);
    {
        std::lock_guard guard(lock);
        auto it=std::find(hosts.begin(),hosts.end(),host);
        if(it!=hosts.end())hosts.erase(it);
        if(!hosts.empty()||!stopEvent)return;
        SetEvent(stopEvent);
    }
    worker.join();
    CloseHandle(stopEvent);
    stopEvent=nullptr;
}
static void update(const clap_host_t* host,List& result){
    {
        std::lock_guard guard(lock);
        if(!memcmp(result,latest,sizeof(result)))return;
        memcpy(result,latest,sizeof(result));
    }
    auto params=static_cast<const clap_host_params_t*>(host->get_extension(host,CLAP_EXT_PARAMS));
    if(params)params->rescan(host,CLAP_PARAM_RESCAN_TEXT);
}
}
