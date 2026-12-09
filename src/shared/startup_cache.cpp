#include "startup_cache.hpp"
#include "sha256.hpp"
#include <fstream>
#include <iostream>
#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#endif

// A startup snapshot belongs to the executable and inputs that produced it.
// ROM/media identity and the board's pre-NVRAM boundary keep this shortcut
// from replacing cabinet settings or loading unrelated game state.
namespace sr {
namespace {
constexpr std::array<unsigned char,8> magic{'S','R','B','O','O','T',4,0};
std::filesystem::path executable() {
#if defined(_WIN32)
    std::wstring name(32768,L'\0');const auto size=GetModuleFileNameW(nullptr,name.data(),DWORD(name.size()));
    if(!size || size==name.size())throw std::runtime_error("Cannot identify executable");
    name.resize(size);return name;
#else
    return "/proc/self/exe";
#endif
}
void prepared(StateArchive& a,PreparedField& f) {a(f.request,f.overlay,f.effects,f.startup_ready);}
struct CachedMilestone {PreparedField field;std::vector<unsigned char> board;};
CachedMilestone read_cache(const std::filesystem::path& path,const std::array<std::uint8_t,32>& identity) {
        const auto size=std::filesystem::file_size(path);
        if(size<72 || size>8*1024*1024)throw std::runtime_error("Invalid cache size");
        std::ifstream in(path,std::ios::binary);
        std::array<unsigned char,8> tag{};std::array<std::uint8_t,32> key{},hash{};
        in.read(reinterpret_cast<char*>(tag.data()),tag.size());
        in.read(reinterpret_cast<char*>(key.data()),key.size());
        in.read(reinterpret_cast<char*>(hash.data()),hash.size());
        if(tag!=magic || key!=identity)throw std::runtime_error("Build, ROM or disc data changed");
        std::vector<unsigned char> payload(std::size_t(size)-72);
        if(!in.read(reinterpret_cast<char*>(payload.data()),payload.size()) || sha256_bytes(payload)!=hash)
            throw std::runtime_error("Cache checksum mismatch");
        StateArchive a(payload);PreparedField field;std::vector<unsigned char> board;
        prepared(a,field);a(board);a.finish();
        if(!field.startup_ready || !field.request.redraw)throw std::runtime_error("Cache is not a success milestone");
        return {std::move(field),std::move(board)};
}

}
StartupCache::StartupCache(const std::filesystem::path& nvram,bool enabled) {
    if(!enabled || nvram.empty())return;
    try {
        path=nvram;path+=".startup-cache";
        auto board=startup_identity(),build=sha256_file(executable());
        StateArchive a;a(board,build);identity=sha256_bytes(a.take());active=true;
    }catch(const std::exception& e){std::cerr<<"Startup cache disabled: "<<e.what()<<'\n';}
}
std::optional<PreparedField> StartupCache::restore() {
    if(!active)return {};
    try {
        std::error_code error;
        if(!std::filesystem::exists(path,error))return {};
        auto [field,board]=read_cache(path,identity);
        // Restore is transactional: malformed/incompatible device state must
        // leave a pristine power-on board for the ordinary boot fallback.
        const auto pristine=startup_checkpoint();
        try {restore_startup_checkpoint(board);if(!startup_ready() || startup_persistent_accesses())throw std::runtime_error("Invalid pre-CMOS milestone");}
        catch(...) {restore_startup_checkpoint(pristine);throw;}
        active=false;
        std::cout<<"Startup cache: restored ALL SYSTEMS GO\n"<<std::flush;
        return field;
    }catch(const std::exception& e) {
        std::cout<<"Startup cache: ignored ("<<e.what()<<"); running ROM startup\n"<<std::flush;
        return {};
    }
}
void StartupCache::observe(const PreparedField& field) {
    if(!active)return;
    if(!field.startup_ready)return;
    active=false;
    if(startup_persistent_accesses()) {std::cout<<"Startup cache: ROM used CMOS before milestone; caching disabled\n";return;}
    try {publish(field,startup_checkpoint());}
    catch(const std::exception& e){std::cerr<<"Startup cache not captured: "<<e.what()<<'\n';}
}
void StartupCache::publish(PreparedField field,std::vector<unsigned char> board) {
    try {
        StateArchive a;prepared(a,field);a(board);
        auto payload=a.take();auto hash=sha256_bytes(payload);
        if(!path.parent_path().empty())std::filesystem::create_directories(path.parent_path());
        auto temporary=path;temporary+=".tmp";
        {
            std::ofstream out(temporary,std::ios::binary|std::ios::trunc);
            out.write(reinterpret_cast<const char*>(magic.data()),magic.size());
            out.write(reinterpret_cast<const char*>(identity.data()),identity.size());
            out.write(reinterpret_cast<const char*>(hash.data()),hash.size());
            out.write(reinterpret_cast<const char*>(payload.data()),payload.size());out.close();
            if(!out)throw std::runtime_error("Cannot write cache");
        }
        // Windows rename cannot replace an existing file. A cache is expendable;
        // loss between removal and publication just causes one ordinary boot.
        std::error_code error;std::filesystem::remove(path,error);
        std::filesystem::rename(temporary,path);
        std::cout<<"Startup cache: saved milestone\n"<<std::flush;
    }catch(const std::exception& e){std::cerr<<"Startup cache not saved: "<<e.what()<<'\n';}
}
}
