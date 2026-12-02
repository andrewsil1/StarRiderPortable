// license:BSD-3-Clause
// Blitter mask and traversal adapted from MAME williamsblitter.cpp,
// copyright Aaron Giles. License: ../../third_party/mame6809/BSD-3-Clause.
// Upstream: mamedev/mame src/mame/williams/williamsblitter.cpp,
// revision 96df6a708bdd2bcfa8a8a75a2330e0a6b806ac86.
// The board adapter retains Star Rider's source bank and <A000 destination map.
void blitter_pixel(int address,int value,int flags,int inhibit,int solid) {
    address &= 0xffff;
    value &= 255;
    // Transparent zero XORs the nibble inhibit decision in the Williams chip.
    // A transparent zero with NO_EVEN set writes zero rather than preserving it.
    unsigned keep = 255;
    if (bool(inhibit & 0xf0) == bool((flags & blit_transparent) && !(value & 0xf0)))
        keep &= 0x0f;
    if (bool(inhibit & 0x0f) == bool((flags & blit_transparent) && !(value & 0x0f)))
        keep &= 0xf0;
    const unsigned source = (flags & blit_solid) ? (solid & 255) : value;
    if (address < 0xa000)
        vram[address] = (vram[address] & keep) | (source & (255 ^ keep));
}
void blitter(int n) {
    const int base = n * 8;
    const unsigned flags = blitter_reg[base] & 255;
    const unsigned solid = blitter_reg[base + 1] & 255;
    std::uint16_t source_row = (blitter_reg[base + 2] << 8) | blitter_reg[base + 3];
    std::uint16_t dest_row = (blitter_reg[base + 4] << 8) | blitter_reg[base + 5];
    const int width = blitter_reg[base + 6] ? blitter_reg[base + 6] : 1;
    const int height = blitter_reg[base + 7] ? blitter_reg[base + 7] : 1;
    const bool source_columns = flags & blit_source_columns, dest_columns = flags & blit_dest_columns;
    const int source_x = source_columns ? 256 : 1, dest_x = dest_columns ? 256 : 1;
    const int source_y = source_columns ? 1 : width, dest_y = dest_columns ? 1 : width;
    const unsigned inhibit = ((flags & blit_no_even) ? 0xf0 : 0) | ((flags & blit_no_odd) ? 0x0f : 0);
    // The shift register carries between rows in the MAME Williams model.
    // Exactly width bytes are written; there is no extra tail write.
    std::uint16_t shift = 0;
    // Solid fills can use an invalid source address because no pixel is read.
    // The condition depends only on command flags, not on each pixel.
    const bool needs_source = blit_requires_source(flags);
    for (int y = 0; y < height; ++y) {
        std::uint16_t source = source_row, dest = dest_row;
        for (int x = 0; x < width; ++x) {
            unsigned raw = !needs_source ? 0 : blitter_reads_vram() ? vram[source] : ram[source + 0x10000];
            raw &= 255;
            // PROM remapping precedes the shift register; shifted padding must
            // not become a palette entry when remap[0] is nonzero.
            const unsigned mapped = ((prom[(raw >> 4) + colormask * 16] & 15) << 4) |
                                     (prom[(raw & 15) + colormask * 16] & 15);
            unsigned pixel = mapped;
            if (flags & blit_shift) {
                shift = (shift << 8) | mapped;
                pixel = (shift >> 4) & 255;
            }
            blitter_pixel(dest, pixel, flags, inhibit, solid);
            source = (source + source_x) & 0xffff;
            dest = (dest + dest_x) & 0xffff;
        }
        source_row = source_columns ? (source_row & 0xff00) | ((source_row + source_y) & 255)
                                    : (source_row + source_y) & 0xffff;
        dest_row = dest_columns ? (dest_row & 0xff00) | ((dest_row + dest_y) & 255)
                                : (dest_row + dest_y) & 0xffff;
    }
}
