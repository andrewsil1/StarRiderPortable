"""Reviewed geometry for painted checks in the hash-pinned 31,961-frame capture.

Ordinals are zero-based decoded frames; ranges are half-open. Margins include
the distant entry and foreground exit of the painted road. These eight straight
approaches share a stationary vanishing point. Other captures need a new review.
"""
import numpy as np
import cv2

SOURCE_SHA256='1f2d3803977579d77ba71523af1e8b4b9b2dd1722ad7194a8a1d599f6f0bb439'
RANGES=((3689,3843),(7849,8003),(12008,12168),(15671,15825),
        (19381,19535),(23091,23245),(27251,27405),(31411,31565))
POLYGON=((366,154),(386,154),(573,335),(173,335))

def mask(frame):
    """Return None outside approaches; otherwise protect whole chroma footprints."""
    if not any(first<=frame<end for first,end in RANGES):
        return None
    result=np.zeros((336,760),np.uint8)
    cv2.fillPoly(result,[np.array(POLYGON,np.int32)],1)
    chroma=result.reshape(168,2,380,2).max(axis=(1,3))
    return np.repeat(np.repeat(chroma,2,axis=0),2,axis=1).astype(bool)

def description():
    return dict(source_sha256=SOURCE_SHA256,ranges=[list(r) for r in RANGES],
                frame_convention='zero-based decoded; first inclusive, end exclusive',
                polygon=[list(p) for p in POLYGON],
                policy='suppress both seeds and final weights; whole 2x2 chroma footprints')
