#pragma once
#include "field_pipeline.hpp"
#include <optional>

namespace sr {
// One disposable cache, owned by the board thread after initial restore.
class StartupCache {
    std::filesystem::path path;
    std::array<std::uint8_t,32> identity{};
    bool active=false;
    void publish(PreparedField field,std::vector<unsigned char> board);
public:
    StartupCache(const std::filesystem::path& nvram,bool enabled);
    std::optional<PreparedField> restore();
    void observe(const PreparedField& field);
};
}
