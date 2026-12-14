#pragma once
#include <chrono>
#include <thread>
#include <codecvt>
#include <locale>
#include <cstdlib>
#include <strings.h>
#include <mutex>
#include <vector>
#include <fstream>
#include <memory>
#include <RtMidi.h>
#ifdef __APPLE__
#import <Cocoa/Cocoa.h>
#else
#include <X11/Xlib.h>
#include <X11/keysym.h>
#undef Expose
#include <cairo/cairo-xlib.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif
using ARGB=uint32_t;
using REAL=float;
using ULONGLONG=uint64_t;
using INT_PTR=intptr_t;
using UINT=unsigned;
struct Native;
using HWND=Native*;
struct RECT {};
static uint64_t GetTickCount64(){
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
static std::string utf8(const std::wstring& s){
    return std::wstring_convert<std::codecvt_utf8<wchar_t>>{}.to_bytes(s);
}
static std::wstring toWide(const std::string& s){
    try{return std::wstring_convert<std::codecvt_utf8<wchar_t>>{}.from_bytes(s);}
    catch(...){return {};}
}
static bool StrStrIW(const wchar_t* a,const wchar_t* b){
    return strcasestr(utf8(a).c_str(),utf8(b).c_str())!=nullptr;
}
#define _stricmp strcasecmp
template<size_t N>static void strcpy_s(char (&a)[N],const char* b){snprintf(a,N,"%s",b);}
template<size_t N>static void swprintf_s(wchar_t (&a)[N],const wchar_t* fmt,int n,int c){swprintf(a,N,fmt,n,c);}
static void InvalidateRect(HWND,void*,bool);
static bool IsWindowVisible(HWND);
#ifndef FALSE
#define FALSE false
#endif
struct Pen{ARGB color;int width;Pen(ARGB c,int w):color(c),width(w){}};
struct Graphics;
struct ImageAsset{};
