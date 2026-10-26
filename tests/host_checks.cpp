#include "frontend.hpp"
#include "sha256.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
void require(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
std::string hex(const std::array<std::uint8_t,32>& bytes) {
    std::string result;
    for(auto b:bytes) { result += "0123456789abcdef"[b>>4]; result += "0123456789abcdef"[b&15]; }
    return result;
}
}
int main() {
    auto file=std::filesystem::temp_directory_path()/"starrider-sha256-check.bin";
    struct Cleanup { std::filesystem::path file; ~Cleanup(){std::error_code e;std::filesystem::remove(file,e);} } cleanup{file};
    try {
        {std::ofstream out(file,std::ios::binary);}
        require(hex(sr::sha256_file(file))=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","Empty SHA-256");
        {std::ofstream out(file,std::ios::binary);out<<"prefixabc";}
        require(hex(sr::sha256_file(file,6))=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","Offset SHA-256");
        {std::ofstream out(file,std::ios::binary);for(unsigned i=0;i<1000000;++i)out.put('a');}
        require(hex(sr::sha256_file(file))=="cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0","Multiblock SHA-256");
        require(hex(sr::sha256_bytes({}))=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","Empty memory SHA-256");
        const std::vector<unsigned char> million(1000000,'a');
        require(sr::sha256_bytes(million)==sr::sha256_file(file),"Memory/stream multiblock SHA-256 differs");
        for(unsigned length:{1u,55u,56u,63u,64u,65u,65535u,65536u,65537u}) {
            std::vector<unsigned char> data(length);
            for(unsigned n=0;n<length;++n)data[n]=static_cast<unsigned char>(n*37);
            {std::ofstream out(file,std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<const char*>(data.data()),data.size());}
            require(sr::sha256_bytes(data)==sr::sha256_file(file),"Memory/stream SHA-256 padding or buffer boundary differs");
        }
        std::vector<std::uint32_t> base{0x102030,0x405060},bezel{0xff00ff,0xabcdef},output;
        sr::FieldRenderer::cabinet(base,bezel,false,output);
        require(output==std::vector<std::uint32_t>({0x102030,0xabcdef}),"Cabinet transparency");
        sr::FieldRenderer::cabinet(base,bezel,true,output);require(output==base,"Debug cabinet bypass");
        std::vector<std::uint32_t> full(640*480),mask(full.size()),expected;
        for(unsigned n=0;n<full.size();++n) {
            full[n]=0xff000000u|((n*2654435761u)&0xffffffu);
            mask[n]=n%3?0x12ff00ffu:0x80112233u;
        }
        expected=full;
        for(unsigned n=0;n<full.size();++n)if((mask[n]&0xffffffu)!=0xff00ffu)expected[n]=mask[n];
        sr::FieldRenderer::cabinet(full,mask,false,output);require(output==expected,"Whole cabinet selection differs");
        auto alias=full;sr::FieldRenderer::cabinet(alias,mask,false,alias);require(alias==expected,"In-place cabinet selection differs");
        alias=mask;sr::FieldRenderer::cabinet(full,alias,false,alias);require(alias==full,"Aliased bezel behavior changed");
        sr::FieldRenderer::cabinet(full,mask,true,output);require(output==full,"Whole cabinet debug bypass");
        sr::FieldRenderer::cabinet(full,{},false,output);require(output==full,"Missing bezel fallback changed");
        {
            sr::FieldRenderer renderer;renderer.retain_disc_source(true);
            std::vector<std::uint32_t> decoded(760*488,0xff123456u);
            renderer.background(decoded,{1,0,-433,true,true});
            auto queued=renderer.disc_source();
            decoded[0]=0xffabcdefu;
            require(queued && (*queued)[0]==0xff123456u,"Queued disc source aliases decoder buffer");
            renderer.background(decoded,{1,0,-435,true,true});
            require(renderer.disc_source()==queued,"Pan-only update copied unchanged disc frame");
            renderer.background(decoded,{2,0,-435,true,true});
            require(renderer.disc_source()!=queued && (*renderer.disc_source())[0]==0xffabcdefu,"New disc frame not retained");
            renderer.retain_disc_source(false);
            require(!renderer.disc_source() && (*queued)[0]==0xff123456u,"Source lifetime ended before queued field");
        }
        require(sr::bezel_to_output(full,480)==full,"Native bezel changed at load time");
        std::vector<std::uint32_t> legacy_bezel(640*520);
        for(unsigned y=0;y<520;++y)for(unsigned x=0;x<640;++x)
            legacy_bezel[y*640+x]=(y%3)?0xffff00ffu:0xff000000u|y;
        const auto converted=sr::bezel_to_output(legacy_bezel,520);
        require(converted.size()==640*480,"Converted bezel dimensions");
        for(unsigned y=0;y<480;++y)for(unsigned x=0;x<640;++x)
            require(converted[y*640+x]==legacy_bezel[((2*y+1)*520/960)*640+x],
                    "Bezel conversion changed coordinates or blended the transparency key");
        sr::FieldRenderer renderer;
        sr::VideoRequest r{68,1,-50,false,true};
        require(renderer.needs_background(r),"First frame must decode");
        renderer.background(std::vector<std::uint32_t>(760*488),r);
        require(!renderer.needs_background(r),"Held image should retain background");
        ++r.displacement;require(renderer.needs_background(r),"Pan invalidation");
        bool rejected=false;
        try{renderer.background({},r);}catch(const std::runtime_error&){rejected=true;}
        require(rejected,"Invalid image dimensions accepted");
        std::cout<<"Shared host image contracts and SHA-256 vectors passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
