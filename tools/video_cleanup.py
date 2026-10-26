"""Fixed production checker cleanup kernels; native YUV420, no I/O on import.

Preserves the reviewed two-channel mask layout and OpenCV operation order.
"""
import numpy as np
import cv2
import road_protection
W,H=760,336
F=W*H*3//2
FULL=760*488*3//2
TONE=('scale=in_range=tv:out_range=pc:in_color_matrix=bt601,format=gbrp,'
 r'lutrgb=r=min(255\,val*1.08):g=min(255\,val*1.08):b=min(255\,val*1.08),'
 'scale=in_range=pc:out_range=tv:out_color_matrix=bt601,format=yuv420p,eq=gamma=1.04:gamma_weight=0.7')

def shift(a,x):
 return np.pad(a,((0,0),(x,0)),mode='edge')[:,:a.shape[1]]

def plane_score(a,threshold,window,lags=(1,2)):
 a=a.astype(np.float32)
 # Mixed difference responds to row-to-row alternating x structure, while a
 # straight horizontal edge has zero response away from endpoints.
 d=cv2.filter2D(a,cv2.CV_32F,np.array([[1,-1],[-1,1]],np.float32)/4)
 def avg(v):return cv2.boxFilter(v,cv2.CV_32F,(window,1),normalize=True)
 e=avg(d*d);rms=np.sqrt(e)
 score=np.zeros_like(a)
 for lag in lags:
  prev=shift(d,lag);twice=shift(d,lag*2)
  neg=avg(d*prev)/(np.sqrt(e*avg(prev*prev))+1e-4)
  pos=avg(d*twice)/(np.sqrt(e*avg(twice*twice))+1e-4)
  coherence=np.clip((-neg-.30)/.35,0,1)*np.clip((pos-.25)/.40,0,1)
  amplitude=np.clip((rms-threshold)/(threshold*1.5),0,1)
  score=np.maximum(score,coherence*amplitude)
 return score,rms

def detect(frame):
 y=frame[:W*H].reshape(H,W)
 u=frame[W*H:W*H*5//4].reshape(H//2,W//2)
 v=frame[W*H*5//4:].reshape(H//2,W//2)
 ys,yr=plane_score(y,1.0,13)
 # Chroma is 4:2:0: search longer native-plane periods and lower amplitudes,
 # rather than applying luma's pixel-period and amplitude thresholds blindly.
 us,ur=plane_score(u,.25,17,(1,2,3,4));vs,vr=plane_score(v,.25,17,(1,2,3,4))
 chroma=cv2.resize(np.maximum(us,vs),(W,H),interpolation=cv2.INTER_NEAREST)
 # No horizontal-edge band mask, no full-line operations. The score itself
 # must show repeated alternating mixed differences in at least one plane.
 score=np.maximum(ys,chroma)
 return score,ys,chroma,dict(luma_rms_max=float(yr.max()),u_rms_max=float(ur.max()),v_rms_max=float(vr.max()))

def stabilize(weights,frames):
 # Smooth selection weights along estimated motion, never blend picture frames.
 ys=frames[:,:W*H].reshape(-1,H,W)
 yy,xx=np.mgrid[:H,:W].astype(np.float32);result=[]
 for i,mask in enumerate(weights):
  acc=mask.copy()*2;den=2
  for j in [i-1,i+1]:
   if not 0<=j<len(weights):continue
   flow=cv2.calcOpticalFlowFarneback(ys[i],ys[j],None,.5,3,15,3,5,1.2,0)
   warped=cv2.remap(weights[j],xx+flow[:,:,0],yy+flow[:,:,1],cv2.INTER_LINEAR,borderMode=cv2.BORDER_CONSTANT)
   # Current support prevents spreading correction onto unrelated moving objects.
   acc+=np.minimum(warped,cv2.dilate(mask,np.ones((3,3),np.uint8)));den+=1
  out=acc/den;out[out<.015]=0;result.append(out)
 return np.array(result,np.float32)

def mix(original,filtered,weights):
 result=original.copy();changed=[]
 for i,(a,b,weight) in enumerate(zip(original,filtered,weights)):
  for start,w,h in [(0,W,H),(W*H,W//2,H//2),(W*H*5//4,W//2,H//2)]:
   k=weight if w==W else cv2.resize(weight,(w,h),interpolation=cv2.INTER_AREA)
   aa=a[start:start+w*h].reshape(h,w);bb=b[start:start+w*h].reshape(h,w)
   c=np.rint(aa*(1-k)+bb*k).astype(np.uint8)
   assert np.array_equal(c[k==0],aa[k==0])
   result[i,start:start+w*h]=c.reshape(-1)
  changed.append(float(np.mean(result[i]!=a)))
 return result,dict(mean_selected_luma_fraction=float(np.mean(weights>0)),mean_weight=float(weights.mean()),
  changed_sample_fraction=float(np.mean(changed)),outside_zero_weight_unchanged=True)

def road(a):
 return np.concatenate([a[:,:760*336],a[:,760*488:760*488+380*168],a[:,760*488*5//4:760*488*5//4+380*168]],axis=1)

def clean_frames(context,reference,has_previous,first_frame=0):
    """Context has one neighboring road frame per available side; no frame blending."""
    cv2.setNumThreads(1)
    original=np.frombuffer(context,np.uint8).reshape(-1,F)
    accepted=np.frombuffer(reference,np.uint8).reshape(-1,FULL)
    n=len(accepted);start=1 if has_previous else 0
    if len(original) not in (n+start,n+start+1):
        raise ValueError('Invalid neighboring-frame context')
    if first_frame<start:
        raise ValueError('Invalid first decoded frame ordinal')
    protection=[road_protection.mask(first_frame-start+i) for i in range(len(original))]
    seeds=[]
    for frame,excluded in zip(original,protection):
        combined,y,uv,_=detect(frame)
        seed=np.stack([y>.25,combined>.25],axis=-1).astype(np.float32)
        if excluded is not None:seed[excluded]=0
        seeds.append(seed)
    # Do not split this into single-channel remaps: rounding differs at boundaries.
    stable=stabilize(np.array(seeds,np.float32),original)[:,:,:,1]
    weights=[]
    for score,excluded in zip(stable[start:start+n],protection[start:start+n]):
        local=cv2.dilate((score>=.20).astype(np.float32),np.ones((3,3),np.uint8))
        mask=cv2.GaussianBlur(local,(3,3),.5);mask[mask>.90]=1;mask[mask<.05]=0
        # Apply after all spatial/temporal operations so they cannot leak back
        # into painted checks. Whole footprints keep native chroma weights zero.
        if excluded is not None:mask[excluded]=0
        weights.append(mask)
    cleaned,stats=mix(original[start:start+n],road(accepted),np.array(weights,np.float32))
    protected_frames=0;protected_samples=0
    for i,excluded in enumerate(protection[start:start+n]):
        if excluded is None:continue
        protected_frames+=1
        for begin,w,h in [(0,W,H),(W*H,W//2,H//2),(W*H*5//4,W//2,H//2)]:
            region=excluded if w==W else excluded[::2,::2]
            before=original[start+i,begin:begin+w*h].reshape(h,w)
            after=cleaned[i,begin:begin+w*h].reshape(h,w)
            if not np.array_equal(before[region],after[region]):
                raise RuntimeError('Painted road samples changed')
            protected_samples+=int(region.sum())
    result=accepted.copy()
    for full_start,road_start,size in [(0,0,760*336),(760*488,760*336,380*168),(760*488*5//4,760*336*5//4,380*168)]:
        result[:,full_start:full_start+size]=cleaned[:,road_start:road_start+size]
    for begin,end in [(760*336,760*488),(760*488+380*168,760*488*5//4),(760*488*5//4+380*168,FULL)]:
        if not np.array_equal(result[:,begin:end],accepted[:,begin:end]):
            raise RuntimeError('Protected reference samples changed')
    return result,dict(stats,frames=n,first_frame=first_frame,
        painted_road_protected_frames=protected_frames,painted_road_verified_samples=protected_samples,
        painted_road_samples_unchanged=True,protected_reference_samples_unchanged=True)
