"""Prepare a hash-bound VGG biphase sidecar from the original 760x488 capture.

Requires FFmpeg and NumPy. Keeps both sampled row parities and invalid packets.
The playback MP4 must have the same ordinal-to-payload mapping as the source.
"""
import argparse, hashlib, json, struct, subprocess
from pathlib import Path
import numpy as np

def fingerprint(path):
    with path.open('rb') as f: return hashlib.file_digest(f,'sha256').digest()

def extract(video):
    cmd=['ffmpeg','-v','error','-i',str(video),'-an','-vf',
         'crop=760:28:0:456,format=gray','-fps_mode','passthrough',
         '-f','rawvideo','-pix_fmt','gray','-']
    p=subprocess.Popen(cmd,stdout=subprocess.PIPE)
    x=np.rint(33+(2*np.arange(24)+.5)*14.665).astype(int)
    result=bytearray()
    try:
        while True:
            raw=p.stdout.read(760*28)
            if not raw: break
            if len(raw)!=760*28: raise ValueError('Truncated decoded frame')
            rows=np.frombuffer(raw,np.uint8).reshape(28,760)
            for parity in range(2):
                result.extend(np.packbits(rows[parity::2,x]>100,axis=1).tobytes())
    finally:
        p.stdout.close()
        if p.wait(): raise RuntimeError('FFmpeg failed')
    return bytes(result)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('source',type=Path);p.add_argument('video',type=Path)
    p.add_argument('--output',type=Path)
    a=p.parse_args(); output=a.output or Path(str(a.video)+'.biphase')
    if output.resolve() in (a.source.resolve(),a.video.resolve(),Path(str(a.video)+'.frames').resolve()):
        raise ValueError('The sidecar output must not overwrite source media or the frame index')
    if output.exists() and output.read_bytes()[:8]!=b'SRBPH01\0':
        raise ValueError('Refusing to overwrite a file that is not a biphase sidecar')
    for video in (a.source,a.video):
        probe=json.loads(subprocess.check_output(['ffprobe','-v','error','-select_streams','v:0',
            '-show_entries','stream=width,height,avg_frame_rate','-of','json',str(video)]))['streams'][0]
        if (probe['width'],probe['height'],probe['avg_frame_rate'])!=(760,488,'30000/1001'):
            raise ValueError('Unsupported capture geometry/rate; review the mapping before preparing data')
    records=extract(a.source); playback=extract(a.video)
    if not records or len(records)!=len(playback): raise ValueError('Frame count changed')
    frames=len(records)//84
    # The sampled even rows define the original experiment's verified mapping.
    top=lambda b:b''.join(b[n:n+42] for n in range(0,len(b),84))
    if top(records)!=top(playback): raise ValueError('Source/playback payload ordinal mapping differs')
    stamps=[int(s) for s in Path(str(a.video)+'.frames').read_text().splitlines()]
    if len(stamps)!=frames or stamps!=[round(n*1001*10000000/30000) for n in range(frames)]:
        raise ValueError('Playback frame index is not the verified 30000/1001 ordinal mapping')
    media_hash=fingerprint(a.video); payload_hash=hashlib.sha256(records).digest()
    header=struct.pack('<8s6I32s32s',b'SRBPH01\0',frames,84,30000,1001,760,488,media_hash,payload_hash)
    output.write_bytes(header+records)
    report=dict(format='SRBPH01',frames=frames,bytes_per_frame=84,
        source=str(a.source.resolve()),source_sha256=fingerprint(a.source).hex(),
        video=str(a.video.resolve()),video_sha256=media_hash.hex(),
        payload_sha256=payload_hash.hex(),sidecar_sha256=fingerprint(output).hex(),
        frame_mapping='zero-based presentation ordinal; picture number synthesized from ordinal',
        fields='even capture rows assigned top; odd capture rows assigned bottom; unverified original field identity',
        invalid_packets='retained unchanged; not repaired or interpolated',
        odd_row_source_playback_differing_bytes=sum(records[n]!=playback[n] for n in range(len(records)) if n%84>=42))
    Path(str(output)+'.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))
if __name__=='__main__':main()
