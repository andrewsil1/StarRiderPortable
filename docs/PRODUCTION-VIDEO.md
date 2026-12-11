# Indexed LaserDisc video

Supply a 720×524 H.264/AAC MP4 with a timed Star Rider metadata track. The track
preserves source field order and carries the Manchester bytes extracted before
lossy encoding. The emulator reads `video/StarRider_Indexed.mp4` beneath the
asset directory. Use `--rf-media FILE` for another indexed file.

Windows, Linux and Raspberry Pi accept 8-bit planar 4:2:0 and 4:2:2
video. The decoder selects the format from the stream automatically.

The decoded picture retains the disc's two fields. The presenter waits for
consecutive valid A and B fields of the same picture and applies one road
transform to both by default. Rolling weave is available through the
[deinterlacing options](OPTIONS.md#deinterlacing). The road and rearview use separate mappings. OpenGL ES,
OpenGL and Direct3D interpolate horizontally between adjacent samples on
the selected source line, keeping the two fields separate. Overlay coverage
and bezel filtering operate independently at the final viewport size.

The game media is supplied separately. See the [options reference](OPTIONS.md#indexed-laserdisc-media-both)
and [display composition](DISPLAY-COMPOSITION.md).
