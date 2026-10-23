"""Prepare a frame-addressable H.264/AAC MP4 without altering source assets.
Requires ffmpeg/ffprobe in PATH. Python 3.10+; standard library only.
"""
import argparse, hashlib, json, subprocess
from fractions import Fraction
from pathlib import Path

def probe(path, frames=False):
    args=['ffprobe','-v','error','-show_streams','-show_format']
    if frames: args += ['-select_streams','v:0','-show_frames','-show_entries','stream=time_base,width,height:frame=best_effort_timestamp']
    return json.loads(subprocess.check_output(args+['-of','json',str(path)]))
def fingerprint(path):
    h=hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda:f.read(8*1024*1024), b''): h.update(block)
    return h.hexdigest()
def inspect(path):
    d=probe(path,True); frames=d['frames'];tb=Fraction(d['streams'][0]['time_base'])
    return d,frames,tb

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('source',type=Path);p.add_argument('output',type=Path);p.add_argument('--verify-only',action='store_true');a=p.parse_args()
    source=a.source.resolve();output=a.output.resolve()
    if source==output:raise ValueError('Source and output must differ')
    src=probe(source);vs=next(s for s in src['streams'] if s['codec_type']=='video');audio=next(s for s in src['streams'] if s['codec_type']=='audio')
    if (vs['width'],vs['height'],vs['avg_frame_rate'])!=(760,488,'30000/1001'):raise ValueError('Unrecognised source geometry or rate; review frame mapping first')
    d,frames,tb=inspect(source)
    origin=Fraction(next(f['best_effort_timestamp'] for f in frames if 'best_effort_timestamp' in f))*tb
    if not a.verify_only:
        if output.exists():raise FileExistsError(output)
        output.parent.mkdir(parents=True,exist_ok=True)
        partial=output.with_name(output.stem+'.partial.mp4')
        if partial.exists():raise FileExistsError(partial)
        # Preserve decoded display order. Rebase video to frame zero and trim
        # audio by the SAME origin; separate STARTPTS resets would alter A/V offset.
        subprocess.run(['ffmpeg','-hide_banner','-nostdin','-n','-i',str(source),'-map','0:v:0','-map','0:a:0',
            '-vf','setpts=PTS-STARTPTS','-af',f'atrim=start={float(origin):.15f},asetpts=PTS-STARTPTS',
            '-c:v','libx264','-preset','medium','-crf','18','-g','15','-keyint_min','15','-sc_threshold','0','-bf','0',
            '-fps_mode','passthrough','-c:a','aac','-b:a','192k','-movflags','+faststart',str(partial)],check=True)
        candidate=partial
    else:candidate=output
    out,oframes,otb=inspect(candidate)
    stamps=[Fraction(f['best_effort_timestamp'])*otb for f in oframes]
    if len(stamps)!=len(frames):raise ValueError('Decoded frame count changed')
    if not all(t==Fraction(n*1001,30000) for n,t in enumerate(stamps)):raise ValueError('Noncanonical output timestamps')
    if not a.verify_only:partial.rename(output)
    Path(str(output)+'.frames').write_text(''.join(str(round(t*10000000))+'\n' for t in stamps),encoding='ascii')
    manifest={'source_sha256':fingerprint(source),'output_sha256':fingerprint(output),'source_bytes':source.stat().st_size,'output_bytes':output.stat().st_size,
      'decoded_frames':len(stamps),'rate':'30000/1001','dimensions':[760,488],'audio_source_origin_seconds':str(origin),'frame_zero':'first decoded presentation frame',
      'codec':'H.264 CRF18 GOP15 no B frames; stereo AAC192k','ffmpeg':subprocess.check_output(['ffmpeg','-version'],text=True).splitlines()[0]}
    Path(str(output)+'.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print(json.dumps(manifest,indent=2))
if __name__=='__main__':main()
