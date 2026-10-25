#include "disc_data.hpp"
#include <fstream>
#include <string>
#include "sha256.hpp"

namespace sr {
VerifiedDiscData::VerifiedDiscData(const std::filesystem::path &sidecar,
                                 const std::filesystem::path &video) {
    std::ifstream input(sidecar,std::ios::binary);
    auto& header=identity_;
    if(!input.read(reinterpret_cast<char *>(header.data()),header.size()))
        throw std::runtime_error("Missing or truncated disc-data sidecar: "+sidecar.string());
    const auto word=[&](unsigned p){return std::uint32_t(header[p])|std::uint32_t(header[p+1])<<8|
        std::uint32_t(header[p+2])<<16|std::uint32_t(header[p+3])<<24;};
    const std::array<std::uint8_t,8> magic{'S','R','B','P','H','0','1',0};
    const auto frames=word(8);
    if(!std::equal(magic.begin(),magic.end(),header.begin()) || frames==0 || frames>80000 ||
       word(12)!=84 || word(16)!=30000 || word(20)!=1001 || word(24)!=760 || word(28)!=488 ||
       std::filesystem::file_size(sidecar)!=96+std::uint64_t(frames)*84)
        throw std::runtime_error("Unsupported disc-data format or length");
    const auto media_hash=sha256_file(video);
    if(!std::equal(media_hash.begin(),media_hash.end(),header.begin()+32))
        throw std::runtime_error("Disc-data sidecar belongs to different video content");
    packets_.resize(std::size_t(frames)*84);
    if(!input.read(reinterpret_cast<char *>(packets_.data()),packets_.size()))
        throw std::runtime_error("Cannot read disc-data payload");
    const auto packet_hash=sha256_bytes(packets_);
    if(!std::equal(packet_hash.begin(),packet_hash.end(),header.begin()+64))
        throw std::runtime_error("Disc-data sidecar payload hash mismatch");
}
std::vector<std::uint8_t> load_disc_packets(const std::filesystem::path &sidecar,
                                          const std::filesystem::path &video) {
    return VerifiedDiscData(sidecar,video).packets();
}
} // namespace sr
