#pragma once
#include "../build/json-sdk/single_include/nlohmann/json.hpp"
#ifdef _WIN32
#include <shlwapi.h>
#include <commdlg.h>
#endif
#include <deque>
#include <fstream>
#include <memory>

using Json=nlohmann::json;
#ifdef _WIN32
static std::string utf8(const wstring& s){
    std::string out(s.size()*4+1,0);
    int size=WideCharToMultiByte(CP_UTF8,0,s.c_str(),-1,out.data(),int(out.size()),nullptr,nullptr);
    out.resize(size?size-1:0);return out;
}
static wstring toWide(const std::string& s){
    wstring out(s.size()+1,0);
    int size=MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,out.data(),int(out.size()));
    out.resize(size?size-1:0);return out;
}
#endif
struct Step {int action=0,delay=0;};
struct Scene {wstring title;std::vector<Step> steps;};
struct Song {wstring title=L"Song 1";std::array<Scene,128> scenes;};
struct Setlist {
    std::vector<Song> songs{Song{}};
    int current=0,safe=-1;
    std::vector<int> stars;
    Song& song(){return songs[current];}
    std::string encode() const{
        Json j={{"format","TankPro MIDI 2"},{"current",current},{"emergency",safe},{"favorites",stars},{"songs",Json::array()}};
        for(auto& song:songs){
            Json row={{"title",utf8(song.title)},{"notes",Json::array()}};
            for(int i=0;i<128;i++){
                auto& sc=song.scenes[i];if(sc.steps.empty())continue;
                Json steps=Json::array();
                for(auto& st:sc.steps)steps.push_back({{"action",st.action},{"delay_ms",st.delay}});
                row["notes"].push_back({{"note",i},{"name",utf8(sc.title)},{"steps",steps}});
            }
            j["songs"].push_back(row);
        }
        return j.dump();
    }
    bool decode(const std::string& data){
        try{
            auto j=Json::parse(data);
            if(j.at("format")!="TankPro MIDI 2"||!j.at("songs").is_array()||j.at("songs").empty()||j.at("songs").size()>128)return false;
            auto integer=[](const Json& v,int lo,int hi){
                if(!v.is_number_integer()||v<lo||v>hi)throw std::invalid_argument("range");
                return v.get<int>();
            };
            current=integer(j.at("current"),0,int(j.at("songs").size())-1);
            safe=integer(j.at("emergency"),-1,119);
            songs.clear();stars.clear();
            if(!j.at("favorites").is_array()||j.at("favorites").size()>laneCount)return false;
            for(auto& v:j.at("favorites"))stars.push_back(integer(v,0,laneCount-1));
            for(auto& row:j.at("songs")){
                Song song;song.title=toWide(row.at("title").get<std::string>());
                if(song.title.empty()||song.title.size()>48||!row.at("notes").is_array())return false;
                for(auto& item:row.at("notes")){
                    int n=integer(item.at("note"),0,127);
                    auto& scene=song.scenes[n];
                    if(!scene.steps.empty()||!item.at("steps").is_array()||item.at("steps").empty()||item.at("steps").size()>16)return false;
                    scene.title=toWide(item.at("name").get<std::string>());
                    if(scene.title.size()>48)return false;
                    for(auto& st:item.at("steps")){
                        int a=integer(st.at("action"),1,(parameterFlag<<1)-1);
                        if(!valid(a))return false;
                        scene.steps.push_back({a,integer(st.at("delay_ms"),0,5000)});
                    }
                }
                songs.push_back(std::move(song));
            }
            return true;
        }catch(...){return false;}
    }
};
static int layout(int b,int m){return b>=3&&b<=5?0:m;}
static int laneFor(int b,int m,int k){
    return int(laneIndex(b==2&&m==15&&k==0?1:2+(b*32+m)*12+k));
}
static wstring laneTitle(int i){
    auto l=lanes[i];
    if(l.block<0)return L"Preset Select";
    if(l.model<0)return wstring(blocks[l.block])+L"  /  On or off";
    return wstring(blocks[l.block])+L"  /  "+catalog[l.block].models[l.model].name+L"  /  "+control(i).name;
}
struct PointChange {int lane,value;double time;};
struct HostAPI {
    struct Info {int version; HWND main; void* reg;void* (*get)(const char*);};
    const Info* api=nullptr;
    void* project=nullptr,*track=nullptr;
    int fx=-1;
    template<class T>T get(const char* key)const{return reinterpret_cast<T>(api->get(key));}
    bool bind(const clap_host_t* host){
        api=static_cast<const Info*>(host->get_extension(host,"cockos.reaper_extension"));
        if(!api)return false;
        auto ctx=get<void*(*)(const clap_host_t*,int)>("clap_get_reaper_context");
        if(!ctx)return false;
        project=ctx(host,3);track=ctx(host,1);fx=int(INT_PTR(ctx(host,6)))-1;
        char name[128]{};
        auto param=get<bool(*)(void*,int,int,char*,int)>("TrackFX_GetParamName");
        return track&&project&&param&&param(track,fx,0,name,128)&&strstr(name,"FX2 Pitch Shifter");
    }
    void* envelope(int i,bool create=true){
        return get<void*(*)(void*,int,int,bool)>("GetFXEnvelope")(track,fx,i,create);
    }
    void refresh(){
        get<void(*)(bool)>("TrackList_AdjustWindows")(false);
        get<void(*)()>("UpdateArrange")();
    }
    void begin(){get<void(*)(void*)>("Undo_BeginBlock2")(project);}
    void finish(const char* title){get<void(*)(void*,const char*,int)>("Undo_EndBlock2")(project,title,-1);refresh();}
    int playing(){return get<int(*)(void*)>("GetPlayStateEx")(project);}
    double position(){return get<double(*)(void*)>("GetPlayPositionEx")(project);}
};
#ifdef _WIN32
struct ImageAsset {
    IStream* stream=nullptr;
    std::unique_ptr<Bitmap> bitmap;
    Bitmap* get(int b){
        if(!stream){
            auto res=FindResourceW(module,MAKEINTRESOURCEW(101+b),RT_RCDATA);
            if(!res)return nullptr;
            stream=SHCreateMemStream(static_cast<BYTE*>(LockResource(LoadResource(module,res))),SizeofResource(module,res));
            if(stream)bitmap.reset(Bitmap::FromStream(stream));
        }
        return bitmap.get();
    }
    ~ImageAsset(){bitmap.reset();if(stream)stream->Release();}
};

#endif
