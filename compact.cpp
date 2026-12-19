#include "common.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.FileProperties.h>
#include <winrt/Windows.Media.MediaProperties.h>
#include <winrt/Windows.Media.Transcoding.h>

namespace {
using namespace winrt;
using namespace Windows::Foundation;
using namespace Windows::Storage;
using namespace Windows::Media::MediaProperties;
using namespace Windows::Media::Transcoding;
struct Apartment {
    Apartment(){init_apartment();}
    ~Apartment(){uninit_apartment();}
};
struct Scratch {
    wstring path;
    ~Scratch(){if(!path.empty())DeleteFileW(path.c_str());}
};
struct Plan {
    int w,h,fps,rate;
};
Plan fit(int width,int height,int fps,int budget,int dest) {
    int shortSide=std::min(width,height);
    int cap=shortSide;
    if(budget<1300000)cap=480;
    else if(budget<3300000)cap=720;
    else if(budget<8500000)cap=1080;
    else if(budget<27000000)cap=1440;
    if(dest==5)cap=std::min(cap,1080);
    double ratio=std::min(1.,double(cap)/shortSide);
    int w=std::max(2,int(std::round(width*ratio/2))*2);
    int h=std::max(2,int(std::round(height*ratio/2))*2);
    int rate=std::min(fps,budget>=6000000?60:30);
    int ceiling=std::min(w,h)>=2000?60000000:std::min(w,h)>=1400?24000000:
                std::min(w,h)>=1000?12000000:std::min(w,h)>=700?7500000:4000000;
    return {w,h,rate,std::min(ceiling,budget)};
}
void transcode(const StorageFile& src,const StorageFile& dst,Plan plan,bool sound,bool hw,
               const Export& e,i64 ticks,Job& job) {
    MediaTranscoder encoder;
    encoder.HardwareAccelerationEnabled(hw);
    encoder.AlwaysReencode(true);
    if(e.end>e.start){
        if(e.start>0)encoder.TrimStartTime(TimeSpan{e.start});
        if(e.end<ticks)encoder.TrimStopTime(TimeSpan{e.end});
    }else if(e.seconds>0){
        i64 interval=e.seconds*10000000LL;
        if(e.fromEnd)encoder.TrimStartTime(TimeSpan{std::max<i64>(0,ticks-interval)});
        else encoder.TrimStopTime(TimeSpan{interval});
    }
    auto profile=MediaEncodingProfile::CreateMp4(VideoEncodingQuality::HD1080p);
    auto v=profile.Video();
    v.Width(plan.w); v.Height(plan.h); v.Bitrate(plan.rate);
    v.FrameRate().Numerator(plan.fps);v.FrameRate().Denominator(1);
    v.PixelAspectRatio().Numerator(1); v.PixelAspectRatio().Denominator(1);
    if(!sound)profile.Audio(nullptr);
    else profile.Audio(AudioEncodingProperties::CreateAac(48000,2,192000));
    auto prep=encoder.PrepareFileTranscodeAsync(src,dst,profile).get();
    if(!prep.CanTranscode())throw wstring(L"Windows couldn’t prepare this MP4. Try the original.");
    auto operation=prep.TranscodeAsync();
    operation.Progress([&job](auto const&,double p){ job.progress=std::clamp(int(p),0,99); });
    while(operation.Status()==AsyncStatus::Started) {
        if(job.cancel){operation.Cancel();break;}
        Sleep(60);
    }
    operation.get();
}
void convert(const Export& e,Job& job) {
    if(e.dest<0||e.dest>=int(std::size(choices))||e.mb<1||e.mb>256000)throw wstring(L"Choose a limit from 1 to 256000 MB.");
    auto limit=e.mb*1000000ULL; auto bytes=lengthOf(e.path);
    if(!bytes)throw wstring(L"This file was moved or deleted.");
    auto src=StorageFile::GetFileFromPathAsync(e.path).get();
    auto props=src.Properties().GetVideoPropertiesAsync().get();
    i64 ticks=props.Duration().count();
    if(ticks<=0)throw wstring(L"Couldn’t read clip length.");
    double seconds=double(ticks)/1e7;
    if(e.seconds>0)seconds=std::min(seconds,double(e.seconds));
    if(e.end>e.start)seconds=double(std::min(e.end,ticks)-e.start)/1e7;
    if(seconds<=0)throw wstring(L"Choose a longer range.");
    if(e.split) {
        int parts=splitCount(ticks,e.mb,bytes);
        if(ticks/parts<2000000)throw wstring(L"Too short to split. Copy the original instead.");
        job.parts=parts;
        for(int i=0;i<parts&&!job.cancel;++i){
            Export section=e;
            section.split=false;
            section.start=ticks*i/parts;section.end=ticks*(i+1)/parts;
            job.part=i+1;job.progress=0;
            job.result.clear();
            convert(section,job);
            if(!job.result.empty())job.outputs.push_back(job.result);
        }
        if(!job.outputs.empty())job.result=job.outputs.front();
        return;
    }
    if(e.dest==4&&seconds>43200){job.shorter=43200; throw wstring(L"YouTube allows up to 12 hours. Shorten this clip.");}
    if(bytes<=limit&&!e.seconds&&!e.end) {
        job.result=e.path;
        job.warning=L"Original fits. No extra compression.";
        return;
    }
    auto source=MediaEncodingProfile::CreateFromFileAsync(src).get();
    auto v=source.Video();
    if(!v)throw wstring(L"Couldn’t read MP4 video.");
    bool sound=source.Audio()!=nullptr;
    int fps=int(std::round(double(v.FrameRate().Numerator())/std::max(1u,v.FrameRate().Denominator())));
    if(fps<1||fps>240)fps=60;
    // Reserve headroom for the container, AAC, key frames and rate control.
    double bits=(limit-24000)*8.0*.93, audio=sound?196000.:0.;
    constexpr int minimum=700000;
    int shorter=std::max(1,int(bits/(minimum+audio)*.96));
    int budget=int(std::min(85000000.,bits/seconds-audio));
    auto tooLong=[&](int secs) {
        job.shorter=std::max(1,secs);
        throw fmt(L"To fit %d MB, shorten to about %s or raise the limit.",e.mb,duration(job.shorter).c_str());
    };
    if(budget<minimum)tooLong(shorter);
    wstring folder=e.path.substr(0,e.path.rfind(L'\\')+1);
    auto name=e.path.substr(folder.size(),e.path.size()-folder.size()-4);
    auto split=name.find(L" - "); if(split!=wstring::npos)name.resize(split);
    wstring label=job.parts>0?fmt(L"Part%03d-of-%03d",job.part.load(),job.parts.load()):e.end||e.seconds?L"Trim":choices[e.dest].name;
    auto final=uniquePath(folder+name+fmt(L" - %s %dMB",label.c_str(),e.mb));
    if(!hasSpace(final,std::min<uint64_t>(limit,uint64_t(seconds*(budget+audio)/8.0)+1000000)+50000000))
        throw wstring(L"Free more space before preparing a copy.");
    auto dir=StorageFolder::GetFolderFromPathAsync(folder).get();
    bool hw=true;
    for(int attempt=0;attempt<4 && !job.cancel;++attempt) {
        auto plan=fit(v.Width(),v.Height(),fps,budget,e.dest);
        job.progress=0; job.count=attempt+1;
        Scratch tmp;
        auto dst=dir.CreateFileAsync(fmt(L"Preparing-%lu-%llu.mp4",GetCurrentProcessId(),GetTickCount64()),CreationCollisionOption::GenerateUniqueName).get();
        tmp.path=dst.Path().c_str();
        try {
            transcode(src,dst,plan,sound,hw,e,ticks,job);
        } catch(...) {
            if(job.cancel)return;
            if(!hw)throw;
            hw=false;continue;
        }
        if(job.cancel)return;
        auto actual=lengthOf(tmp.path);
        if(!actual)throw wstring(L"No output received from the video encoder.");
        if(actual<=limit) {
            auto info=dst.Properties().GetVideoPropertiesAsync().get();
            if(std::abs(double(info.Duration().count())/1e7-seconds)>.35 || !info.Width() || !info.Height()) {
                if(hw){hw=false;continue;}
                throw wstring(L"The export was incomplete. Your original is safe.");
            }
            if(sound&&!MediaEncodingProfile::CreateFromFileAsync(dst).get().Audio())throw wstring(L"Audio missing from export. Original kept.");
            dst=nullptr;
            if(!MoveFileW(tmp.path.c_str(),final.c_str()))throw wstring(L"Couldn’t save the share copy. Check file access.");
            tmp.path.clear();
            job.result=final; job.progress=100; return;
        }
        int revised=int((budget+audio)*double(limit)/actual*.92-audio);
        if(revised<minimum&&attempt<3&&budget>minimum)revised=minimum;
        if(revised<minimum||attempt==3)tooLong(std::min(shorter,int(seconds*double(limit)/actual*.93)));
        budget=revised;
    }
}
}
void compact(const Export& e,Job& job) {
    try { Apartment apartment; convert(e,job); }
    catch(const wstring& err){if(!job.cancel)job.error=err;}
    catch(const winrt::hresult_error& err){if(!job.cancel)job.error=fmt(L"Windows export failed (0x%08X). Original kept.",unsigned(err.code().value));}
    catch(...){if(!job.cancel)job.error=L"Couldn’t make a copy. Original kept.";}
}


#include <winrt/Windows.Media.Editing.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Foundation.Collections.h>
FrameView frameAt(const wstring& path,i64 when) {
    FrameView frame;
    try {
        using namespace winrt::Windows::Media::Editing;
        using namespace winrt::Windows::Graphics::Imaging;
        Apartment apt;
        auto src=StorageFile::GetFileFromPathAsync(path).get();
        auto props=src.Properties().GetVideoPropertiesAsync().get();
        frame.duration=props.Duration().count();
        if(frame.duration<=0||!props.Width()||!props.Height()||when<0)return frame;
        double ratio=std::min(680./props.Width(),370./props.Height());
        int w=std::max(2,2*int(ratio*props.Width()/2)),h=std::max(2,2*int(ratio*props.Height()/2));
        auto clip=MediaClip::CreateFromFileAsync(src).get();
        MediaComposition film;
        film.Clips().Append(clip);
        auto pos=std::clamp<i64>(when,0,std::max<i64>(0,clip.OriginalDuration().count()-500000));
        auto photo=film.GetThumbnailAsync(TimeSpan{pos},w,h,VideoFramePrecision::NearestFrame).get();
        auto decoder=BitmapDecoder::CreateAsync(photo).get();
        auto pixels=decoder.GetPixelDataAsync(BitmapPixelFormat::Bgra8,BitmapAlphaMode::Ignore,BitmapTransform(),
            ExifOrientationMode::IgnoreExifOrientation,ColorManagementMode::DoNotColorManage).get().DetachPixelData();
        if(pixels.size()==decoder.PixelWidth()*decoder.PixelHeight()*4){
            frame.width=decoder.PixelWidth();frame.height=decoder.PixelHeight();
            frame.pixels.assign(pixels.begin(),pixels.end());
        }
    } catch(...) {}
    return frame;
}
