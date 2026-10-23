// Included by main_win32.cpp only in Debug.
sr::Input scripted_input(int tick) {
    return {false,
            false,
            tick > 6000,
            false,
            tick > 6000,
            false,
            tick >= 6000 && tick < 6120,
            false,
            (tick >= 5000 && tick < 5120) || (tick >= 5500 && tick < 5620)};
}
sr::Input field_input(int field) {
    sr::Input in;
    in.coin = (field >= 800 && field < 814) || (field >= 850 && field < 864);
    in.start1 = field >= 900 && field < 914;
    in.up = in.turbo = field > 900;
    in.left = field >= 1700 && field < 1780;
    in.right = field >= 1900 && field < 1980;
    return in;
}
sr::Input disc_sync_input(int field) {
    // Nominal CPU timing runs the ROM memory test longer than compatibility
    // timing. Validation inputs follow boot; interactive input is unchanged.
    auto in=scripted_input(field-2000);
    in.left=field>=9000 && field<9080;
    in.right=field>=9500 && field<9580;
    return in;
}
void save_ppm(const std::filesystem::path &path, const std::vector<std::uint32_t> &image, int width,
              int height) {
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << width << ' ' << height << "\n255\n";
    for (auto pixel : image) {
        file.put(char(pixel >> 16));
        file.put(char(pixel >> 8));
        file.put(char(pixel));
    }
    if (!file)
        throw std::runtime_error("Cannot write presentation snapshot");
}
