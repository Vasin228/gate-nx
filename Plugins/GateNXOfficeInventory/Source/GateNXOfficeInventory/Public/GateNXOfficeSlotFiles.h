#pragma once
#include "GateNXOfficeContinueCore.h"
#include <cerrno>
#include <cstdio>
#include <filesystem>
#if defined(_WIN32)
# if defined(PLATFORM_WINDOWS)
#  include "Windows/WindowsHWrapper.h"
# else
#  ifndef NOMINMAX
#   define NOMINMAX
#  endif
#  include <windows.h>
# endif
#endif
// Exact two-generation CP215 Office slot. Caller supplies a *dedicated pre-existing directory*.
// No auto directory creation, no environment-variable or home-directory fallback, no reads outside it.
namespace gatenx::office_continue {
class SlotFiles {
    std::filesystem::path dir_;
    std::string prefix_="gate-office.sav"; bool readOnly_=false;
    static FILE* open(const std::filesystem::path& p,bool write) noexcept {
#if defined(_WIN32)
        return ::_wfopen(p.c_str(),write?L"wbx":L"rb");
#else
        return std::fopen(p.c_str(),write?"wbx":"rb");
#endif
    }
    static bool absent(const std::error_code& ec) noexcept {
        return ec==std::errc::no_such_file_or_directory;
    }
    static Image from(const std::filesystem::path& path) {
#if defined(_WIN32)
        // GetFileAttributesW reports the link itself. Reject all reparse points, not just POSIX-style links.
        const auto attr=::GetFileAttributesW(path.c_str());
        if(attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_REPARSE_POINT))return {Status::Refused};
#endif
        namespace fs=std::filesystem;std::error_code ec;
        auto meta=fs::symlink_status(path,ec);
        if(ec)return {absent(ec)?Status::Missing:Status::IOFailure};
        if(!fs::exists(meta))return {};
        if(!fs::is_regular_file(meta)||fs::is_symlink(meta))return {Status::Refused};
        FILE* f=open(path,false);if(!f)return {Status::IOFailure};
        Image value{Status::Ready};const size_t n=std::fread(value.bytes.data(),1,value.bytes.size(),f);
        const int trailing=std::fgetc(f);const bool io=std::ferror(f)!=0;const bool okClose=!std::fclose(f);
        if(io||!okClose)return {Status::IOFailure};
        const auto span=std::span<const uint8_t>(value.bytes.data(),n);
        if(n>=12&&word(span,0)==0x38534241u&&(!recipeSchema(word(span,4))||word(span,8)!=wire::prog::ContentVersion))return {Status::Unsupported};
        if(n!=value.bytes.size()||trailing!=EOF)return {Status::Corrupt};
        return value;
    }
    std::filesystem::path path(unsigned i)const{return dir_/(prefix_+(i==0?"0":"1"));}
    bool permitted()const {
        namespace fs=std::filesystem;
        if(!dir_.is_absolute()||dir_!=dir_.lexically_normal())return false;
#if defined(_WIN32)
        // The user explicitly prohibits touching C:. Reject UNC, devices and other drives BEFORE the first filesystem query.
        const auto root=dir_.root_name().native();if(root!=L"D:"&&root!=L"d:")return false;
#endif
        fs::path current=dir_.root_path();std::error_code ec;
        for(const auto& part:dir_.relative_path()){
            if(part=="."||part==".."||part.empty())return false;
            current/=part;
#if defined(_WIN32)
            const auto attr=::GetFileAttributesW(current.c_str());
            if(attr==INVALID_FILE_ATTRIBUTES||(attr&FILE_ATTRIBUTE_REPARSE_POINT))return false;
#endif
            const auto s=fs::symlink_status(current,ec);
            if(ec||fs::is_symlink(s)||!fs::is_directory(s))return false;
        }
#if defined(_WIN32)
        return true; // Drive and every ancestor were checked without following reparse points.
#else
        auto real=fs::canonical(dir_,ec);
        return !ec&&real==dir_;
#endif
    }
public:
    explicit SlotFiles(std::filesystem::path root):dir_(std::move(root)){}
    bool selectOriginalReadOnly(const std::string& proof) {
        // Exact CP215 desktop.cpp --session validation; never turn a session label into a path.
        if(proof.empty()||proof.size()>40||proof.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-_")!=std::string::npos)return false;
        prefix_=proof+"-office-cp186";readOnly_=true;return true;
    }
    Image read(unsigned i)const {
        if(i>1||!permitted())return {Status::IOFailure};
        return from(path(i));
    }
    bool replaceChecked(unsigned i,const Image& before,const Bytes& bytes) const {
        namespace fs=std::filesystem;
        Snapshot checkFile{};if(readOnly_||i>1||!permitted()||decode(bytes,checkFile)!=Status::Ready)return false;
        auto target=path(i);auto stage=target;stage+=".new";auto backup=target;backup+=".previous";
        // Never open a potentially stale stage, symlink or parked previous file; no cleanup of pre-existing paths.
        auto staged=from(stage);if(staged.status!=Status::Missing||from(backup).status!=Status::Missing)return false;
        FILE* f=open(stage,true);if(!f)return false;
        bool ok=std::fwrite(bytes.data(),1,bytes.size(),f)==bytes.size();if(std::fflush(f)!=0)ok=false;
        if(std::fclose(f)!=0)ok=false;
        std::error_code ec;auto discard=[&]{std::error_code e;fs::remove(stage,e);};
        auto verified=from(stage);auto now=from(target);
        if(!ok||verified.status!=Status::Ready||verified.bytes!=bytes||now.status!=before.status||
           (now.status==Status::Ready&&now.bytes!=before.bytes)){
            discard();return false;
        }
        // Single game-thread writer; stage is exclusive. Newer sibling is never written or removed.
        fs::rename(stage,target,ec); bool parked=false;
        if(ec){
            if(before.status!=Status::Ready){discard();return false;}
            fs::rename(target,backup,ec);if(ec){discard();return false;}parked=true;
            fs::rename(stage,target,ec);if(ec){std::error_code recover;fs::rename(backup,target,recover);discard();return false;}
        }
        auto after=from(target);ok=after.status==Status::Ready&&after.bytes==bytes;
        if(ok&&parked)fs::remove(backup,ec);
        return ok;
    }
};
}
