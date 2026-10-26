#include "startup_cache.hpp"
#include "sha256.hpp"
#include "sound_board.hpp"
#include "disc_data.hpp"
#include "startup_cache_comparison.hpp"
#include "initialized_nvram.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <memory>

void require(bool v,const char* s) {if(!v)throw std::runtime_error(s);}
int main(int argc,char** argv) {try {
    require(argc==2 || (argc==3 && std::string(argv[2])=="--smoke"),"Assets required");
    const bool smoke=argc==3;const std::filesystem::path assets=argv[1];
    const auto video=assets/"video/StarRider_H264.mp4";
    const sr::VerifiedDiscData disc(std::filesystem::path(video).concat(".biphase"),video);
    const auto directory=std::filesystem::current_path()/
        ("sr-startup-cache-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(directory);
    struct Cleanup {std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}} cleanup{directory};
    const auto nvram=directory/"state.bin",file=directory/"state.bin.startup-cache";
    const auto factory=directory/"factory.bin";
    sr::test::initialize_nvram(assets,factory);
    std::unique_ptr<sr::SoundBoard> sound;
    struct Disconnect {~Disconnect(){sr::connect_sound(nullptr);}} disconnect;
    const auto initialize=[&](const std::filesystem::path& nv = std::filesystem::path{}) {
        sr::load(assets,nv.empty()?factory:nv);sr::use_disc_sync_timing();sr::load_disc_data(disc);
        sound=std::make_unique<sr::SoundBoard>(assets);sr::connect_sound(sound.get());
    };
    const auto persistent=[] {
        std::array<int,1024> bytes{};
        for(unsigned n=0;n<bytes.size();++n)bytes[n]=sr::read_memory(0xcc00+n);
        return bytes;
    };
    initialize();    sr::StartupCache cache(nvram,true);require(!cache.restore(),"Missing cache restored");
    sr::PreparedField milestone;unsigned boot=0;
    while(!sr::startup_ready() && boot<7200) {
        milestone=sr::prepare_field({});cache.observe(milestone);++boot;
    }
    require(sr::startup_persistent_accesses()==0,"ROM used CMOS before cache boundary");
    require(milestone.startup_ready && std::filesystem::exists(file),"Milestone cache was not written");
    const auto checkpoint=sr::startup_checkpoint();
    // The pre-CMOS milestone precedes the ROM's remaining initialization and
    // attract-mode delay. Send ordinary held switches after that delay, rather
    // than a one-field start pulse while the ROM is still ignoring Start.
    const auto input=[](unsigned f) {sr::Input i;i.coin=(f>=2100 && f<2220)||(f>=2600 && f<2720);i.start1=f>=3100 && f<3220;i.up=f>3100;i.left=f>=3400 && f<3600;return i;};
    const auto digest=sr::test::field_digest;
    std::vector<std::array<std::uint8_t,32>> outputs,boards;
    // The measured replay enters gameplay at 3223. Retain the full 3400..3599
    // steering interval and 400 released fields, rather than another 2000 fields
    // of steady gameplay. Coverage assertions guard this bound against drift.
    const unsigned fields=smoke?100:4000;
    unsigned gameplay_fields=0,steering_fields=0,released_fields=0;
    for(unsigned f=0;f<fields;++f) {
        const auto in=input(f);
        outputs.push_back(digest(sr::prepare_field(in)));
        const bool playing=sr::read_memory(0xa10e)==2;
        gameplay_fields+=playing;
        steering_fields+=playing && in.left;
        released_fields+=playing && f>=3600 && !in.left;
        if(f%100==0)boards.push_back(sr::sha256_bytes(sr::startup_checkpoint()));
    }
    if(!smoke) {
        require(gameplay_fields>=600,"Post-cache replay did not exercise sustained gameplay");
        require(steering_fields==200,"Post-cache replay did not exercise the complete gameplay steering interval");
        require(released_fields>=300,"Post-cache replay did not exercise gameplay after steering release");
    }
    initialize();sr::StartupCache restored(nvram,true);auto first=restored.restore();
    require(first && digest(*first)==digest(milestone),"Cached first field changed");
    require(sr::startup_checkpoint()==checkpoint,"Restored board state differs at milestone");
    unsigned board=0;
    for(unsigned f=0;f<fields;++f) {
        require(digest(sr::prepare_field(input(f)))==outputs[f],"Post-cache request/video/PCM differs");
        if(f%100==0)require(sr::sha256_bytes(sr::startup_checkpoint())==boards[board++],"Post-cache CPU/device/RAM state differs");
    }
    if(smoke) {std::cout<<"PASS Debug checkpoint round trip fields="<<fields<<'\n';return 0;}
    // Persistent data is independent of the cache and stays current on restore.
    const unsigned score=0xcd95,record=0xcd8c;
    sr::write_memory(score,((sr::read_memory(score)&15)+1)%10);
    unsigned sum=0;for(unsigned a=record;a<record+14;++a)if(a!=record+6)sum+=sr::read_memory(a)&15;
    sr::write_memory(record+6,sum&15);
    sr::write_memory(0xcd02,((sr::read_memory(0xcd02)&15)+1)%10);
    const auto before_persistent_change=sr::startup_checkpoint();
    const auto original_byte=sr::read_memory(0xcdff);
    sr::write_memory(0xcdff,original_byte^15);
    require(sr::startup_checkpoint()==before_persistent_change,"NVRAM leaked into checkpoint data");
    const auto changed_persistent=persistent();
    sr::restore_startup_checkpoint(before_persistent_change);
    require(persistent()==changed_persistent,"Checkpoint restore overwrote current NVRAM");
    sr::write_memory(0xcdff,original_byte);
    const auto latest=directory/"latest.bin";sr::save(latest);
    const auto latest_score=sr::read_memory(score),latest_count=sr::read_memory(0xcd02);
    initialize(latest);sr::StartupCache benign(nvram,true);auto reused=benign.restore();
    require(reused && sr::read_memory(score)==latest_score && sr::read_memory(0xcd02)==latest_count,
            "Score/accounting change invalidated cache or lost persistent data");
    require(digest(*reused)==digest(milestone),"Persistent changes altered the cached milestone");
    const auto benign_checkpoint=sr::startup_checkpoint();
    std::vector<std::array<std::uint8_t,32>> benign_outputs;
    for(unsigned f=0;f<800;++f)benign_outputs.push_back(digest(sr::prepare_field(input(f))));
    initialize(latest);sr::PreparedField ordinary;
    for(unsigned f=0;f<7200 && !sr::startup_ready();++f)ordinary=sr::prepare_field({});
    require(sr::startup_checkpoint()==benign_checkpoint,"Independent NVRAM differs from full boot milestone state");
    require(ordinary.startup_ready && digest(ordinary)==digest(*reused),"Benign rebase changed first field versus full boot");
    for(unsigned f=0;f<800;++f)require(digest(sr::prepare_field(input(f)))==benign_outputs[f],
        "Benign rebase differs from full boot with updated persistent data");
    initialize(latest);sr::write_memory(0xcd92,(sr::read_memory(0xcd92)+1)&15);
    const auto bad_checksum=sr::read_memory(0xcd92);
    sr::StartupCache invalid_score(nvram,true);require(invalid_score.restore().has_value() && sr::read_memory(0xcd92)==bad_checksum,
        "Current invalid CMOS was not passed to the ROM validation after milestone");
    initialize();const auto pristine=sr::startup_checkpoint();
    // Reject changed header identity and malformed/truncated payloads before
    // they can alter live state. None may poison the ordinary boot fallback.
    std::ifstream in(file,std::ios::binary);std::vector<char> valid{std::istreambuf_iterator<char>(in),{}};in.close();
    for(int failure=0;failure<4;++failure) {
        auto corrupt=valid;
        if(failure==0)corrupt[8]^=1;
        if(failure==1)corrupt.back()^=1;
        if(failure==2)corrupt.resize(32);
        if(failure==3) {
            std::vector<unsigned char> payload(valid.begin()+72,valid.end());
            sr::StateArchive read(payload);sr::PreparedField f;std::vector<unsigned char> board;
            read(f.request,f.overlay,f.effects,f.startup_ready,board);read.finish();
            board.pop_back(); // Valid file checksum, but a truncated device state.
            sr::StateArchive write;write(f.request,f.overlay,f.effects,f.startup_ready,board);
            payload=write.take();const auto hash=sr::sha256_bytes(payload);
            corrupt.resize(72+payload.size());
            std::copy(hash.begin(),hash.end(),corrupt.begin()+40);
            std::copy(payload.begin(),payload.end(),corrupt.begin()+72);
        }
        {std::ofstream out(file,std::ios::binary|std::ios::trunc);out.write(corrupt.data(),corrupt.size());}
        sr::StartupCache rejected(nvram,true);require(!rejected.restore(),"Invalid cache accepted");
        require(sr::startup_checkpoint()==pristine,"Rejected cache changed boot state");
    }
    {std::ofstream out(file,std::ios::binary|std::ios::trunc);out.write(valid.data(),valid.size());}
    sr::StartupCache bypass(nvram,false);require(!bypass.restore(),"Disabled cache restored");
    sr::write_memory(0xcc00,(sr::read_memory(0xcc00)+1)&255);
    const auto updated_setting=sr::read_memory(0xcc00);
    sr::StartupCache changed(nvram,true);require(changed.restore().has_value() && sr::read_memory(0xcc00)==updated_setting,"Latest operator setting was not passed to ROM initialization");
    // A cache created before CMOS initialization must replay the complete
    // original validation/first-run path, including reset-to-default actions.
    for(unsigned erased:{0u,255u}) {
        const auto blank=directory/("blank-"+std::to_string(erased)+".bin");
        const auto cache_nv=directory/("first-run-"+std::to_string(erased)+".bin");
        {std::array<char,1024> bytes;bytes.fill(char(erased));std::ofstream out(blank,std::ios::binary);out.write(bytes.data(),bytes.size());}
        initialize(blank);sr::StartupCache first_boot(cache_nv,true);require(!first_boot.restore(),"First-run cache unexpectedly existed");
        sr::PreparedField fresh;
        for(unsigned f=0;f<7200 && !sr::startup_ready();++f) {fresh=sr::prepare_field({});first_boot.observe(fresh);}
        require(fresh.startup_ready && !sr::startup_persistent_accesses(),"Blank CMOS took a pre-milestone path");
        for(unsigned f=0;f<800;++f)sr::prepare_field({});
        const auto initialized=sr::startup_checkpoint();
        bool written=false;for(unsigned n=0;n<1024;++n)written|=sr::read_memory(0xcc00+n)!=int(erased);
        require(written,"First-run CMOS initialization was not exercised");
        const auto initialized_nvram=persistent();
        initialize(blank);sr::StartupCache first_restore(cache_nv,true);auto restored_first=first_restore.restore();
        require(restored_first && digest(*restored_first)==digest(fresh),"Blank CMOS cache changed the first page");
        for(unsigned f=0;f<800;++f)sr::prepare_field({});
        require(sr::startup_checkpoint()==initialized && persistent()==initialized_nvram,
                "Cached first-run CMOS initialization differs from full boot");
        std::cout<<"PASS first-run CMOS fill="<<erased<<" exact_state_after_fields=800\n"<<std::flush;
    }
    std::cout<<"PASS boot_fields="<<boot<<" exact_restored_fields="<<fields<<" board_checkpoints="<<boards.size()
             <<" gameplay_fields="<<gameplay_fields<<" steering_fields="<<steering_fields
             <<" released_fields="<<released_fields<<'\n';
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
