"""Build or verify the production selective-cleanup MP4 and hash-bound sidecars.

Requires Python 3.11+, tools/requirements-video-cleanup.txt and ffmpeg/ffprobe.
Build to a fresh staging destination. Never run against an installed output.
"""
import argparse
import concurrent.futures as cf
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import time
from fractions import Fraction

import video_cleanup as k

TOTAL=31961
SOURCE_SHA='1f2d3803977579d77ba71523af1e8b4b9b2dd1722ad7194a8a1d599f6f0bb439'
REFERENCE_SHA='f8bd74b8f7cea7a73e3540989a9bb2286969f7e796e63c1ab30e859d30173739'
ACCEPTED_SHA='29f2993c4f3b8355212689787cf42f23a41b5a4aec6644237c739ad5cd407d24'
PREVIOUS_SELECTIVE_SHA='2a2a314628689c5e6011c0c3801609cb4aeceb9a777e697ed62ee6e6f3c63f2e'
SUFFIXES=['','.frames','.json','.biphase','.biphase.json']


def sha(path):
    with Path(path).open('rb') as f:
        return hashlib.file_digest(f,'sha256').hexdigest()


def write_json(path,data):
    Path(path).write_text(json.dumps(data,indent=2)+'\n',encoding='utf-8')


def ffmpeg(args,**kwargs):
    return subprocess.run(['ffmpeg','-hide_banner','-nostdin','-v','error',*map(str,args)],check=True,**kwargs)


def probe(path,args):
    return json.loads(subprocess.check_output(['ffprobe','-v','error',*args,'-of','json',str(path)]))


def require(condition,message):
    if not condition:
        raise ValueError(message)


def verify(video,reference):
    """Full frame/PTS, AAC packet timing/payload, sidecar binding and source-payload checks."""
    data=probe(video,['-select_streams','v:0','-show_streams','-show_frames',
        '-show_entries','stream=width,height,time_base,r_frame_rate:frame=best_effort_timestamp'])
    stream=data['streams'][0];tb=Fraction(stream['time_base'])
    require((stream['width'],stream['height'],stream['r_frame_rate'])==(760,488,'30000/1001'),'Output geometry/rate changed')
    require([Fraction(f['best_effort_timestamp'])*tb for f in data['frames']]==
            [Fraction(i*1001,30000) for i in range(TOTAL)],'Frame count or canonical PTS changed')
    index=Path(str(video)+'.frames').read_bytes()
    require(index==Path(str(reference)+'.frames').read_bytes(),'Reference frame index differs')
    expected=''.join(str(round(Fraction(i*1001*10000000,30000)))+'\n' for i in range(TOTAL)).encode('ascii')
    require(index.replace(b'\r\n',b'\n')==expected,'Noncanonical frame index')
    sidecar=Path(str(video)+'.biphase').read_bytes()
    require(len(sidecar)>=96,'Truncated sidecar')
    header=struct.unpack('<8s6I32s32s',sidecar[:96]);payload=sidecar[96:]
    require(header[0]==b'SRBPH01\0' and header[1]==TOTAL,'Wrong sidecar version/count')
    digest=sha(video)
    require(header[-2].hex()==digest,'Sidecar is bound to another MP4')
    require(header[-1]==hashlib.sha256(payload).digest(),'Sidecar payload hash differs')
    old_meta=json.loads(Path(str(reference)+'.biphase.json').read_text(encoding='utf-8'))
    require(header[-1].hex()==old_meta['payload_sha256'],'Original-disc payload differs')
    new_meta=json.loads(Path(str(video)+'.biphase.json').read_text(encoding='utf-8'))
    require(new_meta['payload_sha256']==header[-1].hex(),'Sidecar metadata differs')
    packet_args=['-select_streams','a:0','-show_packets','-show_entries','packet=pts,dts,duration,size,data_hash','-show_data_hash','sha256']
    old_audio=probe(reference,packet_args)['packets'];new_audio=probe(video,packet_args)['packets']
    require(old_audio==new_audio,'AAC packet payload or timestamp changed')
    conversion=json.loads(Path(str(video)+'.json').read_text(encoding='utf-8'))
    require(conversion['output_sha256']==digest,'Conversion manifest binding differs')
    return dict(status='validated',video=str(video),sha256=digest,decoded_frames=TOTAL,
        dimensions=[760,488],rate='30000/1001',canonical_pts_checked=True,frame_index_equal=True,
        aac_packets=len(new_audio),aac_packet_payloads_and_timestamps_equal=True,
        original_disc_payload_equal=True,new_media_binding_verified=True,
        matches_accepted_compressed_artifact=digest==ACCEPTED_SHA,
        scope='Complete structural/audio/binding checks; not a new subjective full-disc playthrough')


def exact(stream,n):
    result=bytearray()
    while len(result)<n:
        part=stream.read(n-len(result))
        if not part:
            break
        result.extend(part)
    return bytes(result)


def chunk_worker(path,context,reference,count,has_previous,first_frame):
    data,stats=k.clean_frames(context,reference,has_previous,first_frame)
    require(len(data)==count,'Cleanup frame count changed')
    path=Path(path);partial=path.with_name(path.stem+'.partial.mkv')
    ffmpeg(['-y','-threads','1','-f','rawvideo','-pixel_format','yuv420p','-video_size','760x488',
        '-framerate','30000/1001','-i','pipe:0','-an','-c:v','ffv1','-threads','1','-level','3',partial],input=data.tobytes())
    os.replace(partial,path)
    stats.update(encoded_sha256=sha(path))
    write_json(path.with_suffix('.json'),stats)
    return stats


def global_reference(source,work,source_hash):
    """Generate/freeze the first stage; resume only a hash-verified owned cache."""
    directory=work/'reference';directory.mkdir(parents=True,exist_ok=True)
    reference=directory/'StarRider_global_reference.mp4'
    identity=dict(source_sha256=source_hash,recipe='regional-cleanup-v1',
        ffmpeg=subprocess.check_output(['ffmpeg','-version'],text=True).splitlines()[0],
        code_sha256={name:sha(Path(__file__).with_name(name)) for name in ['prepare_media.py','prepare_disc_data.py']})
    marker=directory/'source.json';complete=directory/'validated.json'
    if marker.exists():
        require(json.loads(marker.read_text(encoding='utf-8'))==identity,'Global-reference cache belongs to other inputs, code or dependencies')
    else:
        require(not any(directory.iterdir()),'Unidentified global-reference cache; choose a new work directory')
        write_json(marker,identity)
    if complete.exists():
        saved=json.loads(complete.read_text(encoding='utf-8'))
        for suffix,digest in saved['bundle_sha256'].items():
            require(sha(Path(str(reference)+suffix))==digest,'Cached global reference integrity mismatch')
        print('REUSING VERIFIED GLOBAL REFERENCE',flush=True)
        return reference
    print('GENERATING GLOBAL-CLEANUP REFERENCE',flush=True)
    arguments=[sys.executable,str(Path(__file__).with_name('prepare_media.py')),str(source),str(reference),'--cleaned']
    if reference.exists():
        arguments.append('--verify-only')
    else:
        # An interrupted first-stage encode cannot resume mid temporal filter.
        # Only remove the named partial belonging to this verified workspace.
        partial=reference.with_name(reference.stem+'.partial.mp4')
        if partial.exists():partial.unlink()
    subprocess.run(arguments,check=True)
    subprocess.run([sys.executable,str(Path(__file__).with_name('prepare_disc_data.py')),str(source),str(reference)],check=True)
    report=verify(reference,reference)
    report.update(identity=identity,bundle_sha256={suffix:sha(Path(str(reference)+suffix)) for suffix in SUFFIXES})
    write_json(complete,report)
    return reference


def remove_intermediates(work,output,chunk_count):
    """Delete only known disposable files after the published bundle is verified.

    Preserve reference/provenance and unrelated files. Resolve every target
    before deleting anything, so redirected work subdirectories cannot escape.
    """
    root=work.resolve()
    paths=[work/'chunks.txt']
    for i in range(chunk_count):
        paths.extend(work/'chunks'/f'{i:04}{suffix}' for suffix in
                     ['.mkv','.json','.partial.mkv'])
    paths.extend(work/'staged'/(output.name+suffix) for suffix in SUFFIXES)
    paths.append(work/'staged'/(output.stem+'.partial.mp4'))
    directories=[work/'chunks',work/'staged']
    for path in paths+directories:
        require(path.resolve().is_relative_to(root) and path.resolve()!=root,
                'Refusing intermediate cleanup outside the work directory')
    for path in paths:
        path.unlink(missing_ok=True)
    for directory in directories:
        if directory.exists() and not any(directory.iterdir()):
            directory.rmdir()


def build(source,reference,output,work,workers,chunk_size,identity):
    require(not any(Path(str(output)+s).exists() for s in SUFFIXES),'Output bundle already exists; use --verify-only or a new destination')
    require(not work.is_relative_to(source) and not work.is_relative_to(reference),'Work directory overlaps an input')
    work.mkdir(parents=True,exist_ok=True);chunks=work/'chunks';chunks.mkdir(exist_ok=True)
    marker=work/'source.json'
    if marker.exists():
        require(json.loads(marker.read_text(encoding='utf-8'))==identity,'Work directory belongs to other inputs, settings, code or dependencies')
    else:
        require(not any(chunks.iterdir()),'Unidentified chunks cannot be resumed')
        write_json(marker,identity)
    output.parent.mkdir(parents=True,exist_ok=True)
    commands=[['ffmpeg','-v','error','-threads','2','-i',str(source),'-an','-vf','crop=760:336:0:0,'+k.TONE,
               '-fps_mode','passthrough','-pix_fmt','yuv420p','-f','rawvideo','pipe:1'],
              ['ffmpeg','-v','error','-threads','2','-i',str(reference),'-an','-fps_mode','passthrough','-pix_fmt','yuv420p','-f','rawvideo','pipe:1']]
    processes=[];records=[];pending=[];started=time.monotonic()
    try:
        for cmd in commands:
            processes.append(subprocess.Popen(cmd,stdout=subprocess.PIPE))
        src,cur=processes;previous=b'';lookahead=b''
        with cf.ProcessPoolExecutor(max_workers=workers) as pool:
            for index,first in enumerate(range(0,TOTAL,chunk_size)):
                count=min(chunk_size,TOTAL-first)
                body=lookahead+exact(src.stdout,(count-(1 if lookahead else 0))*k.F)
                require(len(body)==count*k.F,'Truncated original capture')
                after=exact(src.stdout,k.F) if first+count<TOTAL else b''
                require(first+count==TOTAL or len(after)==k.F,'Missing next-frame context')
                accepted=exact(cur.stdout,count*k.FULL)
                require(len(accepted)==count*k.FULL,'Truncated frozen reference')
                path=chunks/f'{index:04}.mkv';meta=path.with_suffix('.json')
                if path.exists() and meta.exists():
                    record=json.loads(meta.read_text(encoding='utf-8'))
                    require(record['frames']==count and record['first_frame']==first and record['encoded_sha256']==sha(path),'Resumed chunk integrity mismatch')
                    records.append(record)
                else:
                    pending.append(pool.submit(chunk_worker,str(path),previous+body+after,accepted,count,bool(previous),first))
                previous=body[-k.F:];lookahead=after
                if len(pending)>=workers+2:
                    records.append(pending.pop(0).result())
                if index%10==0:
                    print(f'QUEUED {first+count}/{TOTAL}; completed {len(records)} chunks; {time.monotonic()-started:.0f}s',flush=True)
            for future in pending:
                records.append(future.result())
        require(not src.stdout.read(1) and not cur.stdout.read(1),'Unexpected extra source frames')
        require(src.wait()==0 and cur.wait()==0,'Source decode failed')
    finally:
        for process in processes:
            if process.poll() is None:
                process.terminate();process.wait()
            process.stdout.close()
    require(sum(r['frames'] for r in records)==TOTAL,'Chunk count changed')
    protected_frames=sum(r['painted_road_protected_frames'] for r in records)
    expected_protected=sum(end-first for first,end in k.road_protection.RANGES)
    require(protected_frames==expected_protected,'Painted-road frame coverage differs')
    require(all(r['painted_road_samples_unchanged'] for r in records),'Painted-road sample verification failed')
    write_json(work/'chunk-validation.json',records)
    listing=work/'chunks.txt'
    listing.write_text('\n'.join("file 'chunks/"+f'{i:04}.mkv'+"'" for i in range(len(records))),encoding='ascii')
    staged=work/'staged';staged.mkdir(exist_ok=True);video=staged/output.name
    partial=staged/(output.stem+'.partial.mp4')
    ffmpeg(['-y','-f','concat','-safe','0','-i',listing,'-i',reference,'-map','0:v:0','-map','1:a:0',
        '-vf','settb=1/30000,setpts=N*1001','-fps_mode','passthrough','-c:v','libx264','-preset','medium',
        '-crf','16','-g','15','-keyint_min','15','-sc_threshold','0','-bf','0','-pix_fmt','yuv420p',
        '-color_range','tv','-colorspace','smpte170m','-video_track_timescale','30000','-c:a','copy','-movflags','+faststart',partial])
    os.replace(partial,video)
    Path(str(video)+'.frames').write_bytes(Path(str(reference)+'.frames').read_bytes())
    meta=dict(identity,output_sha256=sha(video),decoded_frames=TOTAL,dimensions=[760,488],rate='30000/1001',
        codec='H264 CRF16 GOP15 no B frames; frozen reference AAC packets copied')
    write_json(Path(str(video)+'.json'),meta)
    subprocess.run([sys.executable,str(Path(__file__).with_name('prepare_disc_data.py')),str(source),str(video)],check=True)
    report=verify(video,reference);report['elapsed_seconds']=time.monotonic()-started
    report.update(painted_road_protected_frames=protected_frames,
        painted_road_verified_samples=sum(r['painted_road_verified_samples'] for r in records),
        painted_road_preencode_samples_unchanged=True)
    write_json(work/'validation.json',report)
    # All validation precedes publication. Use a fresh staging destination and
    # promote its complete bundle while the game is closed (not an in-place upgrade).
    for suffix in SUFFIXES:
        require(not Path(str(output)+suffix).exists(),'Destination appeared during conversion')
    import shutil
    for suffix in SUFFIXES:
        # Exclusive creation also protects a destination created by another
        # process after the preflight check. Never overwrite an installed file.
        with Path(str(video)+suffix).open('rb') as source_file, Path(str(output)+suffix).open('xb') as target_file:
            shutil.copyfileobj(source_file,target_file,8*1024*1024)
        require(sha(Path(str(output)+suffix))==sha(Path(str(video)+suffix)),'Published copy differs')
    report['video']=str(output)
    write_json(work/'validation.json',report)
    remove_intermediates(work,output,len(records))
    print(json.dumps(report,indent=2),flush=True)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source',type=Path,help='Original Xvid capture, never modified')
    parser.add_argument('output',type=Path,help='Fresh final MP4 destination, or existing final MP4 for verification')
    parser.add_argument('--reference',type=Path,help='Optional already-reviewed frozen global-cleanup MP4 with four sidecars')
    parser.add_argument('--work-dir',type=Path,help='Reference cache, resumable chunks and validation (default OUTPUT_STEM.cleanup-work beside output)')
    parser.add_argument('--workers',type=int,default=8)
    parser.add_argument('--chunk-size',type=int,default=128)
    parser.add_argument('--verify-only',action='store_true')
    parser.add_argument('--report',type=Path,help='Optional verification JSON; --verify-only otherwise writes nothing')
    parser.add_argument('--reference-sha256',help='Explicit reference pin; an external --reference defaults to the accepted reference SHA256')
    args=parser.parse_args()
    require(1<=args.workers<=32 and 1<=args.chunk_size<=1024,'Workers must be 1..32 and chunk size 1..1024')
    source,output=(p.resolve() for p in (args.source,args.output))
    work=args.work_dir.resolve() if args.work_dir else output.with_name(output.stem+'.cleanup-work')
    require(source!=output,'Original and final output must be different files')
    require(not output.is_relative_to(work) and not source.is_relative_to(work),'Keep final output and original capture outside the work directory')
    if not args.verify_only:
        require(not any(Path(str(output)+s).exists() for s in SUFFIXES),'Output bundle already exists; use --verify-only or a new destination')
    source_hash=sha(source)
    require(source_hash==SOURCE_SHA,'Unexpected original capture SHA256; review source mapping first')
    if args.reference:
        reference=args.reference.resolve()
        require(not reference.is_relative_to(work),'External frozen reference must be outside the work directory')
    elif args.verify_only:
        reference=work/'reference/StarRider_global_reference.mp4'
        require((work/'reference/validated.json').exists(),'Verification needs the existing reference cache or --reference; it never generates inputs')
        saved=json.loads((work/'reference/validated.json').read_text(encoding='utf-8'))
        require(saved['identity']['source_sha256']==source_hash,'Reference cache belongs to a different original capture')
        for suffix,digest in saved['bundle_sha256'].items():
            require(sha(Path(str(reference)+suffix))==digest,'Cached global reference integrity mismatch')
    else:
        reference=global_reference(source,work,source_hash)
    require(len({source,reference,output})==3,'Original, reference and final output must be different files')
    reference_hash=sha(reference)
    pin=args.reference_sha256 or (REFERENCE_SHA if args.reference else None)
    if pin:
        require(reference_hash==pin.lower(),'Frozen reference SHA256 differs; do not use the final output as its own reference')
    require(reference_hash not in {ACCEPTED_SHA,PREVIOUS_SELECTIVE_SHA},'A selective output is not a global-cleanup reference')
    require(source_hash==k.road_protection.SOURCE_SHA256,'Road geometry belongs to another capture')
    identity=dict(recipe='local-yuv-checker-v2-road-protection',source_sha256=source_hash,reference_sha256=reference_hash,
        total_frames=TOTAL,chunk_size=args.chunk_size,tone=k.TONE,mask='paired Y/YUV; .25 seed; adjacent motion; .20 threshold; 3x3 dilation; sigma .5 feather',
        painted_road_protection=k.road_protection.description(),
        rearview='frozen reference unchanged before compression',numpy=k.np.__version__,opencv=k.cv2.__version__,
        ffmpeg=subprocess.check_output(['ffmpeg','-version'],text=True).splitlines()[0],
        code_sha256={name:sha(Path(__file__).with_name(name)) for name in ['prepare_pattern_video.py','video_cleanup.py','road_protection.py','prepare_media.py','prepare_disc_data.py']})
    if args.verify_only:
        report=verify(output,reference)
        if args.report:
            destination=args.report.resolve()
            require(destination not in {source,reference,output} and destination not in {Path(str(p)+s) for p in [source,reference,output] for s in SUFFIXES},'Report must not overwrite an input or bundle file')
            destination.parent.mkdir(parents=True,exist_ok=True);write_json(destination,report)
        print(json.dumps(report,indent=2))
    else:
        build(source,reference,output,work,args.workers,args.chunk_size,identity)


if __name__=='__main__':
    main()
