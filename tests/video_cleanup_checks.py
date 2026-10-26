"""Offline-cleaner invariants, using synthetic YUV420; no game assets required.

Run after installing tools/requirements-video-cleanup.txt:
    python tests/video_cleanup_checks.py
"""
import sys
from pathlib import Path
import unittest
import tempfile
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_pattern_video as preparation
import video_cleanup as cleanup
np=cleanup.np

class CleanupChecks(unittest.TestCase):
    def fixture(self,count=4,checker=True):
        road=np.full((count,cleanup.F),128,np.uint8)
        road[:,:cleanup.W*cleanup.H]=100
        if checker:
            yy,xx=np.mgrid[0:30,0:180]
            pattern=(100+((xx+yy)%2)*24).astype(np.uint8)
            road[:,:cleanup.W*cleanup.H].reshape(count,cleanup.H,cleanup.W)[:,50:80,120:300]=pattern
        reference=np.full((count,cleanup.FULL),80,np.uint8)
        return road,reference

    def test_no_pattern_preserves_original_road(self):
        road,reference=self.fixture(checker=False)
        result,stats=cleanup.clean_frames(road.tobytes(),reference.tobytes(),False)
        np.testing.assert_array_equal(cleanup.road(result),road)
        self.assertEqual(stats['mean_selected_luma_fraction'],0)

    def test_local_correction_and_protected_reference(self):
        road,reference=self.fixture()
        result,stats=cleanup.clean_frames(road.tobytes(),reference.tobytes(),False)
        self.assertGreater(stats['changed_sample_fraction'],0)
        self.assertLess(stats['mean_selected_luma_fraction'],.1)
        original_y=road[:,:cleanup.W*cleanup.H].reshape(-1,cleanup.H,cleanup.W)
        output_y=result[:,:cleanup.W*cleanup.H].reshape(-1,cleanup.H,cleanup.W)
        np.testing.assert_array_equal(output_y[:,150:200,400:500],original_y[:,150:200,400:500])
        for begin,end in [(760*336,760*488),(760*488+380*168,760*488*5//4),(760*488*5//4+380*168,cleanup.FULL)]:
            np.testing.assert_array_equal(result[:,begin:end],reference[:,begin:end])

    def test_chunk_context_is_independent_of_partition(self):
        road,reference=self.fixture()
        full,_=cleanup.clean_frames(road.tobytes(),reference.tobytes(),False)
        first,_=cleanup.clean_frames(road[:3].tobytes(),reference[:2].tobytes(),False)
        second,_=cleanup.clean_frames(road[1:].tobytes(),reference[2:].tobytes(),True,2)
        np.testing.assert_array_equal(full,np.concatenate([first,second]))

    def test_missing_context_is_rejected(self):
        road,reference=self.fixture()
        with self.assertRaises(ValueError):
            cleanup.clean_frames(road[:2].tobytes(),reference.tobytes(),False)

    def test_painted_road_retains_all_planes_and_chunk_boundaries(self):
        # Exercise both ends of every range, including the neighboring context.
        for begin,end in cleanup.road_protection.RANGES:
            for boundary in (begin,end):
                road,reference=self.fixture(count=4,checker=False)
                yy,xx=np.mgrid[:cleanup.H,:cleanup.W]
                road[:,:cleanup.W*cleanup.H]=(100+24*((xx+yy)%2)).reshape(-1)
                road[:,cleanup.W*cleanup.H:]=np.tile([110,150],(4,(cleanup.F-cleanup.W*cleanup.H)//2))
                first=boundary-2
                full,stats=cleanup.clean_frames(road.tobytes(),reference.tobytes(),False,first)
                a,_=cleanup.clean_frames(road[:3].tobytes(),reference[:2].tobytes(),False,first)
                b,_=cleanup.clean_frames(road[1:].tobytes(),reference[2:].tobytes(),True,first+2)
                np.testing.assert_array_equal(full,np.concatenate([a,b]))
                self.assertEqual(stats['painted_road_protected_frames'],2)
                result=cleanup.road(full)
                for i in range(4):
                    region=cleanup.road_protection.mask(first+i)
                    if region is None:continue
                    for start,w,h in [(0,760,336),(760*336,380,168),(760*336*5//4,380,168)]:
                        p=region if w==760 else region[::2,::2]
                        np.testing.assert_array_equal(result[i,start:start+w*h].reshape(h,w)[p],road[i,start:start+w*h].reshape(h,w)[p])
                self.assertGreater(stats['changed_sample_fraction'],0)

    def test_annotation_bounds_and_shared_chroma(self):
        previous=0
        for begin,end in cleanup.road_protection.RANGES:
            self.assertTrue(previous<begin<end<=preparation.TOTAL)
            self.assertIsNone(cleanup.road_protection.mask(begin-1))
            self.assertIsNone(cleanup.road_protection.mask(end))
            region=cleanup.road_protection.mask(begin)
            np.testing.assert_array_equal(region,region[::2,::2].repeat(2,0).repeat(2,1))
            previous=end

class IntermediateCleanupChecks(unittest.TestCase):
    def test_removes_disposable_files_preserving_outputs_and_evidence(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);work=root/'work';output=root/'final.mp4'
            names=['chunks/0000.mkv','chunks/0000.json','chunks/0000.partial.mkv',
                   'chunks.txt','staged/final.partial.mp4']
            names+=['staged/final.mp4'+s for s in preparation.SUFFIXES]
            retained=['reference/reference.mp4','source.json','validation.json',
                      'chunk-validation.json','chunks/unrelated.txt']
            for name in names+retained:
                path=work/name;path.parent.mkdir(parents=True,exist_ok=True)
                path.write_bytes(b'evidence')
            for suffix in preparation.SUFFIXES:
                Path(str(output)+suffix).write_bytes(b'published')
            preparation.remove_intermediates(work,output,1)
            self.assertTrue(all(not (work/name).exists() for name in names))
            self.assertTrue(all((work/name).read_bytes()==b'evidence' for name in retained))
            self.assertTrue(all(Path(str(output)+s).read_bytes()==b'published' for s in preparation.SUFFIXES))
            self.assertFalse((work/'staged').exists())

    def test_redirected_directory_aborts_before_deleting_anything(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory);work=root/'work';work.mkdir()
            listing=work/'chunks.txt';listing.write_text('retain on failure')
            original_resolve=Path.resolve
            def redirected(path,*args,**kwargs):
                if path==work/'staged':
                    return root/'outside'
                return original_resolve(path,*args,**kwargs)
            with patch.object(Path,'resolve',redirected):
                with self.assertRaises(ValueError):
                    preparation.remove_intermediates(work,root/'final.mp4',1)
            self.assertEqual(listing.read_text(),'retain on failure')

if __name__=='__main__':unittest.main()
