# Indexed LaserDisc video

This emulator requires a specially composed MP4 file that is not distributed here.

The file is a 720×524 H.264/AAC MP4 with a timed Star Rider metadata track. The track
preserves source field order and carries the Manchester bytes that are in the bar codes within the video,
extracted before (minimally) lossy encoding. The emulator reads `video/StarRider_Indexed.mp4` beneath the
asset directory. Use `--rf-media FILE` if you want the emulator to read a different file for some reason, but
it will reject files that don't have the required attributes.

Windows, Linux and Raspberry Pi accept versions with 8-bit planar 4:2:0 and 4:2:2
video. The decoder selects the format from the stream automatically. Raspberry Pi 4 may run marginally more smoothly
with a 4:2:0 encoding due to the decreased complexity.

Video presentation is decidedly not "hardware accurate" but has several behaviors to improve overall picture quality.
The original backgrounds are of course NTSC interlaced SD video and the original hardware presented these one field at a time,
where each field contained alternating lines of half of the full frame. The CRT display had some residual glow and persistence
of vision effects tended to blend them visually.  Today's LCD displays look dreadful when displayed in this fashion.

We have two display methods supported by the config file options currently, and the default is the better of the two in my opinion.
1. (Default) The decoded picture retains the disc's two fields. The presenter waits for consecutive valid A and B fields of the same picture and applies one road transform (expansion of the main view and selection of the portion of the image to show based on steering input.) A horizontal interpolation is applied by the GPU to smooth jagged edges when upscaled to a higher resolution than the original NTSC monitor. Also, a gaussian filter is applied to foreground objects drawn on top of the laserdisc video to give them somewhat softer edges, which looks much less harsh than unadulterated foreground graphics.  The strength of the filter is adjustable in the config file and can also be disabled completely.

2. Rolling weave is available through the [deinterlacing options](OPTIONS.md#deinterlacing). In this algorithm, we draw each interlaced field as it's presented by the emulated hardware at a 60hz cadence. The leftover field from the prior draw dims at an adjustable value in order to simulate residual glow of the CRT as the new field is drawn. You will definitely see more artifacts in this view that appear to be bugs of the original hardware, such as objects that are occasionally  erased from their field before the "CRT beam" reaches them, leaving blank or background stripes that last for just one frame before the next one gets drawn. Crash "sparks" are particularly prone to this, as are some of the game's text messages in attract mode for coin insertion.

The game media is supplied separately. See the [options reference](OPTIONS.md#indexed-laserdisc-media-both)
and [display composition](DISPLAY-COMPOSITION.md).
