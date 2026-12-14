#ifdef _WIN32
struct Prompt {wstring title,value;};
static INT_PTR CALLBACK inputBox(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    if(msg==WM_INITDIALOG){
        auto data=reinterpret_cast<Prompt*>(lp);
        SetWindowLongPtrW(h,DWLP_USER,lp);
        SetWindowTextW(h,data->title.c_str());
        SendDlgItemMessageW(h,201,EM_SETLIMITTEXT,48,0);
        SetDlgItemTextW(h,201,data->value.c_str());return TRUE;
    }
    if(msg==WM_COMMAND&&(LOWORD(wp)==IDOK||LOWORD(wp)==IDCANCEL)){
        wchar_t value[49]{};
        GetDlgItemTextW(h,201,value,49);
        reinterpret_cast<Prompt*>(GetWindowLongPtrW(h,DWLP_USER))->value=value;
        EndDialog(h,LOWORD(wp));return TRUE;
    }
    return FALSE;
}
static bool ask(Plugin& x,wstring title,wstring& value){
    Prompt data{title,value};
    if(DialogBoxParamW(module,MAKEINTRESOURCEW(200),x.hwnd,inputBox,LPARAM(&data))!=IDOK)return false;
    value=data.value;return true;
}
static int menu(Plugin& x,const std::vector<wstring>& items,int selected=-1){
    HMENU popup=CreatePopupMenu();
    for(int i=0;i<int(items.size());i++){
        auto s=items[i];
        for(size_t j=0;j<s.size();j++)if(s[j]==L'&')s.insert(j++,1,L'&');
        AppendMenuW(popup,MF_STRING|(i==selected?MF_CHECKED:0),i+1,s.c_str());
    }
    POINT pt;GetCursorPos(&pt);
    int choice=TrackPopupMenu(popup,TPM_RETURNCMD|TPM_NONOTIFY,pt.x,pt.y,0,x.hwnd,nullptr);
    DestroyMenu(popup);return choice-1;
}
static bool confirm(Plugin& x,const wchar_t* question){
    return MessageBoxW(x.hwnd,question,L"Tank Pro MIDI",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES;
}
#endif
static void selectSong(Plugin& x,int index){
    x.cancelScenes=true;x.book.current=index;x.selected=60;x.step=x.page=x.showPage=0;x.triggered=-1;
    x.changed();
    auto list=x.assigned();if(!list.empty())x.selected=list.front();
    x.status(x.book.song().title);
}
static void restoreBook(Plugin& x,Setlist book){
    x.book=std::move(book);selectSong(x,x.book.current);
}
static void fileAction(Plugin& x,bool saveFile){
#ifdef _WIN32
    wchar_t file[MAX_PATH]{};
    OPENFILENAMEW dialog{};dialog.lStructSize=sizeof(dialog);dialog.hwndOwner=x.hwnd;
    dialog.lpstrFilter=L"Tank Pro setlist (*.json)\0*.json\0";
    dialog.lpstrFile=file;dialog.nMaxFile=MAX_PATH;dialog.lpstrDefExt=L"json";
    dialog.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(saveFile?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if(!(saveFile?GetSaveFileNameW(&dialog):GetOpenFileNameW(&dialog)))return;
#else
    std::string file=chooseFile(saveFile);
    if(file.empty())return;
#endif
    if(saveFile){
        std::ofstream out(file,std::ios::binary);
        out<<x.book.encode();out.close();x.status(out?L"Setlist exported":L"Could not write file");
    }else{
        std::ifstream in(file,std::ios::binary|std::ios::ate);
        auto size=in.tellg();
        if(size<=0||size>16*1024*1024){x.status(L"Invalid file size");return;}
        std::string data(size_t(size),0);in.seekg(0);
        Setlist book;
        if(!in.read(data.data(),size)||!book.decode(data)){x.status(L"Invalid setlist. Mappings unchanged.");return;}
        if(confirm(x,L"Replace this setlist with the imported songs and mappings?")){
            x.checkpoint();restoreBook(x,std::move(book));
        }
    }
}
static void syncLabels(Plugin& x){
    auto& r=x.reaper;
    if(!r.bind(x.host)){x.labels=false;x.status(L"Use as a REAPER track FX");return;}
    auto get=r.get<const char*(*)(void*,void*,int,int)>("GetTrackMIDINoteNameEx");
    auto set=r.get<bool(*)(void*,void*,int,int,const char*)>("SetTrackMIDINoteNameEx");
    bool changed=false;int conflicts=0;
    for(int i=0;i<128;i++){
        auto title=utf8(x.title(i));
        auto old=get(r.project,r.track,i,-1);
        std::string prev=old?old:"";
        if(title==prev)continue;
        if(!prev.empty()&&x.ownedLabels[i]!=prev){if(!title.empty())conflicts++;continue;}
        if(!changed)r.begin();
        changed=true;
        if(set(r.project,r.track,i,-1,title.c_str()))x.ownedLabels[i]=title;
    }
    if(changed)r.finish("Sync Tank Pro MIDI note labels");
    if(conflicts)x.status(to_wstring(conflicts)+L" existing note labels preserved");
}
static void showLane(Plugin& x,int i){
    auto& r=x.reaper;
    if(!r.bind(x.host)){x.status(L"Add Tank Pro MIDI as a REAPER track FX");return;}
    r.begin();
    auto env=r.envelope(i);
    if(env){
        auto get=r.get<bool(*)(void*,char*,int,bool)>("GetEnvelopeStateChunk");
        auto set=r.get<bool(*)(void*,const char*,bool)>("SetEnvelopeStateChunk");
        std::vector<char> buffer(1024*1024);
        if(get(env,buffer.data(),int(buffer.size()),false)){
            std::string chunk(buffer.data());
            auto pos=chunk.find("\nVIS 0 ");
            if(pos!=std::string::npos&&chunk.find('>')!=std::string::npos){
                chunk[pos+5]='1';set(env,chunk.c_str(),false);
            }
        }
        x.recent.erase(std::remove(x.recent.begin(),x.recent.end(),i),x.recent.end());
        x.recent.insert(x.recent.begin(),i);
        if(x.recent.size()>30)x.recent.pop_back();
        x.status(L"Envelope   /   "+laneTitle(i));
    }else x.status(L"Host could not create the envelope");
    r.finish("Show Tank Pro automation");
}
static void insertTake(Plugin& x){
    auto& r=x.reaper;
    if(x.take.empty()||x.armed||!r.bind(x.host)||r.playing()){
        x.status(L"Stop capture and transport before inserting points");return;
    }
    if(!confirm(x,L"Insert captured square points into this track's envelopes? Existing points are retained. Use REAPER Undo to revert."))return;
    std::array<void*,laneCount> envs{};
    auto insert=r.get<bool(*)(void*,double,double,int,double,bool,bool*)>("InsertEnvelopePoint");
    r.begin();bool ok=true,skipSort=true;
    for(auto pt:x.take){
        auto& env=envs[pt.lane];
        if(!env)env=r.envelope(pt.lane);
        if(!env||!insert(env,pt.time,pt.value,1,0,false,&skipSort)){ok=false;break;}
    }
    for(auto env:envs)if(env)r.get<bool(*)(void*)>("Envelope_SortPoints")(env);
    r.finish("Insert Tank Pro pedal capture");
    if(ok)x.take.clear();
    x.status(ok?L"Captured points inserted":L"Incomplete insert. Undo in REAPER before retrying.");
}
#ifdef _WIN32
static void toggleFull(Plugin& x){
    HWND h=x.hwnd;
    if(!x.originalParent){
        MONITORINFO m{};m.cbSize=sizeof(m);
        GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),&m);
        RECT rect=m.rcMonitor;
        x.originalParent=GetParent(h);GetWindowRect(h,&x.originalRect);x.originalScale=x.scale;
        SetParent(h,nullptr);SetWindowLongPtrW(h,GWL_STYLE,WS_POPUP|WS_VISIBLE);
        x.scale=std::min(double(rect.right-rect.left)/W,double(rect.bottom-rect.top)/H);
        SetWindowPos(h,HWND_TOP,rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top,SWP_FRAMECHANGED);
        SetFocus(h);
    }else{
        SetWindowLongPtrW(h,GWL_STYLE,WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS);
        SetParent(h,x.originalParent);x.originalParent=nullptr;x.scale=x.originalScale;
        auto& r=x.originalRect;
        SetWindowPos(h,nullptr,0,0,r.right-r.left,r.bottom-r.top,SWP_FRAMECHANGED|SWP_NOZORDER);
    }
}
#endif
static void toolsMenu(Plugin& x){
    int choice=menu(x,{L"Undo",L"Redo",L"Copy scene",L"Paste onto this note",L"Duplicate to note…",L"Export setlist JSON…",L"Import setlist JSON…",x.labels?L"Stop piano-roll sync":L"Sync piano-roll labels",L"Clear scene"});
    if(choice==0||choice==1){
        auto& from=choice?x.redo:x.undo;
        if(from.empty()){x.status(L"Nothing to restore");return;}
        Setlist book;if(!book.decode(from.back()))return;
        (choice?x.undo:x.redo).push_back(x.book.encode());from.pop_back();
        int n=x.selected;restoreBook(x,std::move(book));x.selected=n;reveal(x);
    }else if(choice==2){x.clipboard=x.scene();x.status(L"Scene copied");}
    else if(choice==3||choice==4){
        Scene sc=choice==3?x.clipboard:x.scene();
        if(sc.steps.empty()){x.status(L"Copy a mapped note first");return;}
        int n=choice==3?x.selected:pick(x,PickNote,x.selected);
        if(choice==4&&n==x.selected)return;
        if(x.notes[n]&&!confirm(x,L"Replace the existing assignment on this note?"))return;
        x.checkpoint();x.selected=n;x.step=0;x.scene()=sc;x.changed();reveal(x);
    }else if(choice==5||choice==6)fileAction(x,choice==5);
    else if(choice==7){x.labels=!x.labels;if(x.labels)syncLabels(x);}
    else if(choice==8){x.checkpoint();x.scene()={};x.step=0;x.changed();}
}
static void editSongs(Plugin& x){
    int choice=menu(x,{L"Add song",L"Rename song",L"Duplicate song",L"Move earlier",L"Move later",L"Remove song",L"Choose emergency preset",L"Disable emergency preset"});
    auto& songs=x.book.songs;int i=x.book.current;
    if(choice<0)return;
    if(choice==6||choice==7){
        int pc=choice==7?-1:pick(x,PickPC,x.book.safe);
        if(pc!=x.book.safe){x.checkpoint();x.book.safe=pc;x.dirty();}
        return;
    }
    if(choice<=2){
        if(choice!=1&&songs.size()>=128){x.status(L"Setlist full");return;}
        wstring s=choice?x.book.song().title:L"Song "+to_wstring(songs.size()+1);
        if(!ask(x,L"Song name",s)||s.empty())return;
        x.checkpoint();
        if(choice!=1){Song song;if(choice==2)song=songs[i];songs.push_back(std::move(song));i=int(songs.size())-1;}
        songs[i].title=s;
    }else if(choice==5){
        if(songs.size()==1||!confirm(x,L"Remove this song and all its scenes?"))return;
        x.checkpoint();songs.erase(songs.begin()+i);i=std::min(i,int(songs.size())-1);
    }else{
        int j=i+(choice==3?-1:1);if(j<0||j>=int(songs.size()))return;
        x.checkpoint();std::swap(songs[i],songs[j]);i=j;
    }
    selectSong(x,i);
}
static bool extraClick(Plugin& x,int id){
    if(id!=Learn)x.learn=-1;
    if(id>=BoardTab){
        if(id>=Expose){showLane(x,id-Expose);return true;}
        if(id>=Star){
            int i=id-Star;auto& stars=x.book.stars;
            x.checkpoint();auto it=std::find(stars.begin(),stars.end(),i);
            if(it==stars.end())stars.push_back(i);else stars.erase(it);
            x.dirty();return true;
        }
        if(id>=Pad){if(x.notes[id-Pad])x.send(-(id-Pad)-1);return true;}
        if(id>=KnobStart)return true;
        if(id>=BoardSwitch){
            int b=id-BoardSwitch;
            if(x.pedal>=0)x.send(mapTo(Module,b+1,x.rig.flags[b]?0:127));
            return true;
        }
        if(id>=BoardBlock){x.board=id-BoardBlock;return true;}
    }
    switch(id){
    case BoardTab:case LanesTab:case StageTab:case ActivityTab:x.tab=id-BoardTab+2;break;
    case Tools:toolsMenu(x);break;
    case SceneTitle:{
        if(x.scene().steps.empty()){x.status(L"Assign an action first");break;}
        auto title=x.scene().title;
        if(ask(x,L"Scene name",title)){x.checkpoint();x.scene().title=title;x.changed();}
        break;
    }
    case AddStep:
        if(x.scene().steps.size()<16){x.step=int(x.scene().steps.size());x.status(L"Choose the next action");}
        else x.status(L"16 steps per scene");
        break;
    case StepPick:{
        std::vector<wstring> choices;
        for(auto st:x.scene().steps)choices.push_back(to_wstring(st.delay)+L" ms   "+nameOf(st.action,x.presetNames));
        if(!choices.empty()){int step=menu(x,choices,x.step);if(step>=0)x.step=step;}
        break;
    }
    case DelayStep:{
        if(!x.action()){x.status(L"Choose an action first");break;}
        auto& d=x.scene().steps[x.step].delay;
        auto value=to_wstring(d);
        if(ask(x,L"Delay before this step (0–5000 ms)",value)){
            wchar_t* end=nullptr;long ms=wcstol(value.c_str(),&end,10);
            if(!value.empty()&&!*end&&ms>=0&&ms<=5000){x.checkpoint();d=int(ms);x.changed();}
            else x.status(L"Enter 0 to 5000 milliseconds");
        }break;
    }
    case Run:if(x.notes[x.selected])x.send(-x.selected-1);break;
    case Search:if(ask(x,L"Search module, model or parameter",x.search))x.firstLane=0;break;
    case Filter:case Filter+1:case Filter+2:case Filter+3:x.filter=id-Filter;x.firstLane=0;break;
    case LanePrev:x.firstLane=std::max(0,x.firstLane-6);break;
    case LaneNext:if(x.firstLane+6<x.laneTotal)x.firstLane+=6;break;
    case Arm:
        if(x.armed)x.armed=false;
        else if(x.pedal<0||!x.reaper.bind(x.host))x.status(L"Connect USB and use a REAPER track FX");
        else{x.armed=true;x.status(L"Play to capture hardware changes. Stop before inserting.");}
        break;
    case Commit:insertTake(x);break;
    case Discard:if(!x.take.empty()&&confirm(x,L"Discard buffered changes?")){x.armed=false;x.take.clear();}break;
    case SongEdit:editSongs(x);break;
    case Songs:{
        std::vector<wstring> names;
        for(auto& song:x.book.songs)names.push_back(song.title);
        int i=menu(x,names,x.book.current);
        if(i>=0)selectSong(x,i);
        break;
    }
    case SongNext:case SongPrev:{
        int i=x.book.current+(id==SongNext?1:-1);
        if(i>=0&&i<int(x.book.songs.size()))selectSong(x,i);
        break;
    }
    case PadPrev:case PadNext:x.showPage+=id==PadNext?1:-1;break;
    case Lock:x.locked=!x.locked;break;
    case Expand:toggleFull(x);break;
    case Safe:if(x.book.safe>=0)x.send(mapTo(Preset,x.book.safe));else if(!x.locked)editSongs(x);break;
    case Labels:x.labels=!x.labels;if(x.labels)syncLabels(x);break;
    default:return false;
    }
    return true;
}
