#pragma once
static void toggleFull(Plugin&);
#ifdef __APPLE__
static NSAlert* prompt(const wstring& title){
    auto box=[NSAlert new];box.messageText=nsText(title);
    [box addButtonWithTitle:@"OK"];[box addButtonWithTitle:@"Cancel"];
    return box;
}
static bool ask(Plugin&,wstring title,wstring& value){
    auto box=prompt(title);
    auto field=[[NSTextField alloc] initWithFrame:NSMakeRect(0,0,320,26)];
    field.stringValue=nsText(value);box.accessoryView=field;
    box.window.initialFirstResponder=field;
    if([box runModal]!=NSAlertFirstButtonReturn)return false;
    value=toWide(field.stringValue.UTF8String).substr(0,48);return true;
}
static bool confirm(Plugin&,const wchar_t* question){
    auto box=prompt(question);
    box.buttons[0].keyEquivalent=@"";box.buttons[1].keyEquivalent=@"\r";
    return [box runModal]==NSAlertFirstButtonReturn;
}
static int menu(Plugin&,const std::vector<wstring>& items,int selected=-1){
    if(items.empty())return -1;
    auto box=prompt(L"Tank Pro MIDI");
    auto field=[[NSPopUpButton alloc] initWithFrame:NSMakeRect(0,0,350,28) pullsDown:NO];
    for(int i=0;i<int(items.size());i++)[field addItemWithTitle:nsText(to_wstring(i+1)+L"   "+items[i])];
    [field selectItemAtIndex:std::max(0,selected)];box.accessoryView=field;
    return [box runModal]==NSAlertFirstButtonReturn?int(field.indexOfSelectedItem):-1;
}
static std::string chooseFile(bool save){
    NSSavePanel* panel=save?[NSSavePanel savePanel]:[NSOpenPanel openPanel];
    panel.allowedFileTypes=@[@"json"];panel.nameFieldStringValue=@"Tank Pro.json";
    if([panel runModal]!=NSModalResponseOK)return {};
    return panel.URL.fileSystemRepresentation;
}
#else
// Pass each argument separately. No shell is involved, including for user-supplied names.
static bool dialog(std::vector<std::string> args,std::string& value){
    std::vector<char*> argv{const_cast<char*>("zenity")};
    for(auto& a:args)argv.push_back(a.data());
    argv.push_back(nullptr);
    int fd[2];if(pipe(fd))return false;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions,fd[1],STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&actions,fd[0]);
    posix_spawn_file_actions_addclose(&actions,fd[1]);
    pid_t pid;
    int err=posix_spawn(&pid,"/usr/bin/zenity",&actions,nullptr,argv.data(),environ);
    posix_spawn_file_actions_destroy(&actions);close(fd[1]);
    value.clear();char buf[512];ssize_t n;
    while((n=read(fd[0],buf,sizeof(buf)))>0)value.append(buf,n);
    close(fd[0]);
    if(err)return false;
    int status=0;
    while(waitpid(pid,&status,0)<0)if(errno!=EINTR)return false;
    if(!value.empty()&&value.back()=='\n')value.pop_back();
    return WIFEXITED(status)&&WEXITSTATUS(status)==0;
}
static bool ask(Plugin&,wstring title,wstring& value){
    std::string result;
    if(!dialog({"--entry","--title=Tank Pro MIDI","--text="+utf8(title),"--entry-text="+utf8(value)},result))return false;
    value=toWide(result).substr(0,48);return true;
}
static bool confirm(Plugin&,const wchar_t* question){
    std::string result;
    return dialog({"--question","--default-cancel","--title=Tank Pro MIDI","--text="+utf8(question)},result);
}
static int menu(Plugin& x,const std::vector<wstring>& items,int selected=-1){
    std::vector<std::string> args={"--list","--title=Tank Pro MIDI","--height=550","--width=460","--column=#","--column=Select","--print-column=1"};
    for(int i=0;i<int(items.size());i++){
        args.push_back(std::to_string(i+1));args.push_back((i==selected?"✓  ":"   ")+utf8(items[i]));
    }
    std::string result;
    if(access("/usr/bin/zenity",X_OK))x.status(L"Install zenity for menus and dialogs");
    if(!dialog(args,result))return -1;
    int i=atoi(result.c_str())-1;return i>=0&&i<int(items.size())?i:-1;
}
static std::string chooseFile(bool save){
    std::string result;
    std::vector<std::string> args={"--file-selection","--title=Tank Pro setlist","--file-filter=*.json"};
    if(save){args.push_back("--save");args.push_back("--confirm-overwrite");args.push_back("--filename=Tank Pro.json");}
    if(!dialog(args,result))return {};
    return result;
}
#endif
static int pick(Plugin& x,int id,int current,int a=0){
    int count=id==PickModel?catalog[blockOf(a)].count:id==PickKnob?modelFor(a).count:id==Channel?16:id==PickFX?10:id==PickPC?120:id==PickBank?30:128;
    std::vector<wstring> choices;
    for(int i=0;i<count;i++){
        wstring s=id==PickModel?catalog[blockOf(a)].models[i].name:
            id==PickKnob?modelFor(a).knobs[i].name:id==PickNote?noteName(i):id==PickFX?blocks[i]:id==PickPC?presetLabel(x.presetNames,i)+L"    PC "+to_wstring(i):
            to_wstring(i+(id==Channel||id==PickBank));
        choices.push_back(s);
    }
    int choice=menu(x,choices,current);return choice<0?current:choice;
}
