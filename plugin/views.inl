    void boardView(){
        if(x.pedal<0){
            label(30,170,748,55,L"Connect Tank Pro via USB-Midi",text,24,true,true);
            label(30,226,748,38,L"Live pedal order, switches and knobs appear here.",dim,16,false,true);
            return;
        }
        for(int i=0;i<10;i++){
            int b=x.rig.order[i],left=22+i*77;
            bool on=x.rig.flags[b]!=0;
            btn(BoardBlock+b,left,78,71,98,L"",x.board==b?active:panel);
            if(g){
#ifndef _WIN32
                g->pedal(b,left);
#else
                auto image=x.art[b].get(b);
                if(image&&image->GetWidth()&&image->GetHeight()){
                    double factor=std::min(65./image->GetWidth(),62./image->GetHeight());
                    int w=int(image->GetWidth()*factor),h=int(image->GetHeight()*factor);
                    g->DrawImage(image,left+(71-w)/2,85+(62-h)/2,w,h);
                }
#endif
            }
            label(left,144,71,30,blocks[b],x.board==b?blue:text,13,true,true);
            btn(BoardSwitch+b,left,180,71,28,on?L"●  On":L"○  Off",on?0xff153e3d:tile,on?mint:dim,12);
        }
        box(22,220,764,214,panel);
        int b=x.board,m=x.liveModel(b);
        if(m<0){label(44,238,600,48,L"Model not in the current catalog",dim);return;}
        auto& model=catalog[b].models[m];
        label(40,231,430,32,wstring(blocks[b])+L"   /   "+model.name,text,18,true);
        label(432,231,335,32,L"Drag knobs up or down  ·  Double-click to reset",dim,12);
        int cols=std::min(6,model.count>6?(model.count+1)/2:model.count);
        for(int i=0;i<model.count;i++){
            auto& k=model.knobs[i];
            int value=x.rig.values[b][i];
            if(x.drag==i)value=x.preview;
            int cx=40+726*(2*(i%cols)+1)/(2*cols),cy=model.count>6?293+i/cols*80:327;
            int radius=model.count>6?23:39;
            if(abs(mx-cx)<radius+6&&abs(my-cy)<radius+6)hit=KnobStart+i;
            if(g){
                Pen base(hot,4),amount(x.hover==KnobStart+i?mint:blue,4);
                g->DrawArc(&base,cx-radius,cy-radius,radius*2,radius*2,135,270);
                g->DrawArc(&amount,REAL(cx-radius),REAL(cy-radius),REAL(radius*2),REAL(radius*2),135.f,
                    270.f*std::clamp(float(value-k.low)/(k.high-k.low),0.f,1.f));
            }
            label(cx-45,cy-14,90,28,to_wstring(value),text,radius==23?13:18,true,true);
            label(cx-60,cy+radius-1,120,26,k.name,dim,13,true,true);
        }
    }
    void automationView(){
        btn(Search,22,76,230,36,x.search.empty()?L"Search parameters…":x.search,tile,x.search.empty()?dim:text);
        const wchar_t* filters[]={L"Loaded",L"All",L"Favorites",L"Recent"};
        for(int i=0;i<4;i++)btn(Filter+i,260+i*91,76,86,36,filters[i],x.filter==i?blue:tile,x.filter==i?ink:text,13);
        btn(Arm,627,76,159,36,x.armed?L"● Stop capture":L"○ Capture pedal",x.armed?0xff75364b:tile,text,13);
        int count=0;
        for(int j=0;j<(x.filter==3?int(x.recent.size()):int(laneCount));j++){
            int i=x.filter==3?x.recent[j]:j;
            bool star=std::find(x.book.stars.begin(),x.book.stars.end(),i)!=x.book.stars.end();
            if((x.filter==0&&!x.loaded(i))||(x.filter==2&&!star))continue;
            auto title=laneTitle(i);
            if(!x.search.empty()&&!StrStrIW(title.c_str(),x.search.c_str()))continue;
            int row=count++-x.firstLane;if(row<0||row>=6)continue;
            int y=124+row*42;
            box(22,y,764,38,panel);
            btn(Star+i,26,y+2,38,34,star?L"★":L"☆",panel,star?0xffffc15b:dim,19);
            label(76,y,380,38,title,text,14,true);
            if(x.pedal>=0&&x.loaded(i)){
                int v=x.readValue(i);
                label(460,y,130,38,lanes[i].block<0?slot(v):lanes[i].model<0?(v?L"On":L"Off"):to_wstring(v),mint,14,true);
            }
            btn(Expose+i,605,y+3,175,32,L"Show envelope",active,blue,13);
        }
        if(!count)label(22,195,764,60,L"No matching parameters. Try All or clear the search.",dim,15,false,true);
        x.laneTotal=count;
        if(x.firstLane>=count&&x.firstLane){x.firstLane=0;InvalidateRect(x.hwnd,nullptr,FALSE);}
        btn(LanePrev,22,389,38,34,L"‹");btn(LaneNext,192,389,38,34,L"›");
        label(61,389,130,34,count?to_wstring(x.firstLane+1)+L"–"+to_wstring(std::min(count,x.firstLane+6))+L" / "+to_wstring(count):L"0",dim,13,true,true);
        label(250,389,225,34,to_wstring(x.take.size())+L" captured changes",dim,13);
        btn(Discard,483,389,110,34,L"Discard",tile,dim);
        btn(Commit,600,389,186,34,L"Insert points",x.take.empty()?tile:blue,x.take.empty()?dim:ink);
    }
    void stage(){
        auto list=x.assigned();
        int at=x.triggered.load();
        auto it=std::find(list.begin(),list.end(),at);
        int next=list.empty()?-1:it==list.end()?list.front():it+1==list.end()?-1:*(it+1);
        btn(SongPrev,22,78,46,42,L"‹");
        btn(Songs,74,78,314,42,to_wstring(x.book.current+1)+L"    "+x.book.song().title+L"   ▾",active,blue,16);
        btn(SongNext,394,78,46,42,L"›");
        btn(SongEdit,448,78,99,42,L"Setlist");
        btn(Lock,554,78,102,42,x.locked?L"Unlock":L"Lock",x.locked?active:tile,x.locked?mint:text);
        btn(Expand,662,78,124,42,x.originalParent?L"Exit full":L"Full screen");
        label(24,128,375,36,L"Current   "+(at<0?L"—":x.title(at)),mint,16,true);
        label(414,128,370,36,L"Next   "+(next<0?L"—":x.title(next)),dim,16,true);
        if(list.empty())label(22,207,764,74,L"Add a note or scene in Note Map.",dim,18,true,true);
        x.showPage=std::clamp(x.showPage,0,std::max(0,(int(list.size())-1)/8));
        for(int i=0;i<8&&x.showPage*8+i<int(list.size());i++){
            int n=list[x.showPage*8+i],left=22+(i%4)*193,y=172+(i/4)*101;
            bool lit=at==n;
            btn(Pad+n,left,y,185,93,L"",lit?blue:tile);
            label(left+12,y+7,160,24,to_wstring(i+1)+L"   /   "+noteName(n),lit?ink:dim,13,true);
            label(left+10,y+33,165,48,x.title(n),lit?ink:text,17,true,true);
        }
        btn(PadPrev,22,385,50,42,L"‹");btn(PadNext,167,385,50,42,L"›");
        label(72,385,95,42,to_wstring(x.showPage+1)+L" / "+to_wstring(std::max(1,(int(list.size())+7)/8)),dim,14,true,true);
        label(235,385,333,42,L"1–8   Scenes      ← →   Songs",dim,13);
        btn(Safe,578,385,208,42,x.book.safe<0?L"Set emergency preset":L"Emergency   "+slot(x.book.safe),0xff613144,text,13);
    }
    void activityView(){
        box(22,76,764,355,panel);
        label(40,89,500,40,x.pedal<0?L"USB-Midi unavailable":L"Tank Pro   /   "+presetLabel(x.presetNames,x.pedal&127),text,18,true);
        btn(Labels,545,88,220,39,x.labels?L"Auto labels on":L"Sync piano-roll labels",x.labels?active:tile,x.labels?mint:text);
        label(40,134,700,34,x.route.empty()?L"Check hardware output routing in the host.":x.route,x.route.find(L"No direct")==0?0xffffb16b:dim,13);
        for(int i=0;i<int(x.log.size())&&i<8;i++)label(40,171+i*30,715,29,x.log[i],i?dim:mint,14);
    }
