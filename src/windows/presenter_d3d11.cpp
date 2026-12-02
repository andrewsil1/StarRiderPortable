#include "presenter_d3d11.hpp"
#include "display_geometry.hpp"
#include "presentation_mailbox.hpp"
#include "video_background.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <exception>
#include <array>
#include <fstream>
#include <cstring>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_3.h>
#include <stdexcept>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
namespace {
void check(HRESULT hr) {
    if (FAILED(hr))
        throw std::runtime_error("Direct3D presentation error " + std::to_string(unsigned(hr)));
}
ComPtr<ID3DBlob> shader(const char *source, const char *entry, const char *profile) {
    ComPtr<ID3DBlob> code, errors;
    HRESULT hr = D3DCompile(source, strlen(source), nullptr, nullptr, nullptr, entry, profile,
                            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr))
        throw std::runtime_error(errors ? static_cast<const char *>(errors->GetBufferPointer())
                                        : "Shader compile failed");
    return code;
}
constexpr char shaders[] = R"(
struct Vertex { float4 position : SV_POSITION; float2 uv : TEXCOORD0; };
Vertex vs(uint id : SV_VertexID) {
    Vertex v;
    v.uv = float2((id << 1) & 2, id & 2);
    v.position = float4(v.uv.x * 2 - 1, 1 - v.uv.y * 2, 0, 1);
    return v;
}
Texture2D image : register(t0);
SamplerState pixels : register(s0);
float4 ps(Vertex v) : SV_TARGET { return image.Sample(pixels, v.uv); }
Texture2D overlay : register(t1);
Texture2D bezel : register(t2);
Texture2D disc : register(t3);
Texture2D vertical_disc : register(t4);
Texture2D rf_other : register(t5);
SamplerState coverage : register(s1);
cbuffer Display : register(b0) { float4 geometry; float4 options; float4 video; float4 rf_pan; float4 rf_field; float4 rf_gain; }
float cubic_weight(float t) {
    t=abs(t);const float a=-0.75;
    return t<=1 ? (a+2)*t*t*t-(a+3)*t*t+1 : (t<2 ? a*t*t*t-5*a*t*t+8*a*t-4*a : 0);
}
float4 disc_texel(int2 p,int4 bounds) {return disc.Load(int3(clamp(p,bounds.xy,bounds.zw),0));}
float4 smooth_disc(float2 p,int4 bounds) {
    int2 base=int2(floor(p));float2 f=frac(p);float4 sum=0;
    [unroll]for(int y=-1;y<=2;++y) {
        [unroll]for(int x=-1;x<=2;++x)
            sum+=disc_texel(base+int2(x,y),bounds)*cubic_weight(x-f.x)*cubic_weight(y-f.y);
    }
    float4 a=disc_texel(base,bounds),b=disc_texel(base+int2(1,0),bounds);
    float4 c=disc_texel(base+int2(0,1),bounds),d=disc_texel(base+int2(1,1),bounds);
    return clamp(sum,min(min(a,b),min(c,d)),max(max(a,b),max(c,d)));
}
float4 cubic_coefficients(float t) {
    float t2=t*t,t3=t2*t;
    return float4(-0.75*t+1.5*t2-0.75*t3,1-2.25*t2+1.25*t3,
                  0.75*t+1.5*t2-1.25*t3,-0.75*t2+0.75*t3);
}
float4 vertical_cubic(Vertex v) : SV_TARGET {
    float logical_y=v.position.y*480.0/geometry.y;
    bool road=logical_y<333;
    float p=logical_y*520.0/480.0+(road?-25.0:-26.0)-0.5;
    int base=int(floor(p)),x=int(v.position.x);
    int4 bounds=int4(0,road?0:336,759,road?335:454);
    float4 w=cubic_coefficients(frac(p));
    return disc_texel(int2(x,base-1),bounds)*w.x+disc_texel(int2(x,base),bounds)*w.y
          +disc_texel(int2(x,base+1),bounds)*w.z+disc_texel(int2(x,base+2),bounds)*w.w;
}
float4 smooth_cached_disc(float2 p,int4 bounds,int row) {
    int2 base=int2(floor(p));float4 w=cubic_coefficients(frac(p.x));
    float4 sum=vertical_disc.Load(int3(clamp(base.x-1,bounds.x,bounds.z),row,0))*w.x
              +vertical_disc.Load(int3(clamp(base.x,bounds.x,bounds.z),row,0))*w.y
              +vertical_disc.Load(int3(clamp(base.x+1,bounds.x,bounds.z),row,0))*w.z
              +vertical_disc.Load(int3(clamp(base.x+2,bounds.x,bounds.z),row,0))*w.w;
    float4 a=disc_texel(base,bounds),b=disc_texel(base+int2(1,0),bounds);
    float4 c=disc_texel(base+int2(0,1),bounds),d=disc_texel(base+int2(1,1),bounds);
    return clamp(sum,min(min(a,b),min(c,d)),max(max(a,b),max(c,d)));
}
float4 filtered_disc(float2 p,int4 bounds,int row,int method) {
    if(method==2)return disc.SampleLevel(coverage,(clamp(p,float2(bounds.xy),float2(bounds.zw))+0.5)/float2(760,488),0);
    return method==1?smooth_cached_disc(p,bounds,row):smooth_disc(p,bounds);
}
float4 layer_main(Vertex v,int method) {
    float2 position=v.position.xy-geometry.zw;
    uint2 source=(2*uint2(position)+1)*uint2(640,480)/(2*uint2(geometry.xy));
    float4 background=image.Load(int3(source,0));
    // Only disc-video sampling changes, across the viewport or on the right
    // in split mode. VGG coverage and bezel composition remain shared. Sample the immutable
    // original texture at final viewport centers, before 640x480 quantization.
    if(options.y>0.5 && (options.z>0.5 || position.x>=geometry.x*0.5)) {
        float2 logical=position*float2(640,480)/geometry.xy;
        if(logical.y>=23 && logical.y<333) {
            float sx=(logical.x-video.x)/video.y;
            if(sx>=0 && sx<760)
                background=filtered_disc(float2(sx,logical.y*520.0/480.0-25)-0.5,int4(0,0,759,335),int(position.y),method);
        } else if(logical.x>=199 && logical.x<432 && logical.y>=334 && logical.y<444) {
            float sx=219+(logical.x-199)*301.0/233.0;
            float sy=336+logical.y*520.0/480.0-362;
            background=filtered_disc(float2(sx,sy)-0.5,int4(219,336,519,454),int(position.y),method);
        }
    }
    // Exact area coverage for magnification: only the footprint crossing a
    // native-cell boundary blends. Ordinary bilinear filtering would soften
    // the whole cell. Transparent texels are premultiplied zero.
    float2 p=position*float2(320,260)/geometry.xy;
    float2 f=frac(p),d=float2(320,260)/geometry.xy;
    float2 uv=(floor(p)+min(f/d,0.5)+max((f-1)/d+0.5,0))/float2(320,260);
    float4 ink=overlay.Sample(coverage,uv);
    float4 color=float4(ink.rgb+background.rgb*(1-ink.a),1);
    // Bezel is already resampled to this viewport, once per size change.
    float4 frame=bezel.Load(int3(uint2(position),0));
    return options.x>0.5 ? color : float4(frame.rgb+color.rgb*(1-frame.a),1);
}
float4 layered(Vertex v) : SV_TARGET {return layer_main(v,1);}
float4 layered_direct(Vertex v) : SV_TARGET {return layer_main(v,0);}
float4 layered_bilinear(Vertex v) : SV_TARGET {return layer_main(v,2);}

// The source is already field-aware. Sample the native RF aperture, then
// place the foreground's two-row VGG cells over exactly that same crop.
float4 rf_display(Vertex v) : SV_TARGET {
    float2 position=v.position.xy-geometry.zw;
    float4 frame=options.x>0.5 ? 0 : bezel.Load(int3(int2(position),0));
    if(options.w>0.5 && options.x<0.5) {
        // Shape one continuous opening. Its shoulders narrow at the top
        // and turn down into the original vertical edges with no flat ledge.
        float2 logical=position*float2(640.0,480.0)/geometry.xy;
        const float side=128.0/9.0;       // HD bitmap's opening begins at x=32/1440
        const float shoulder=320.0-side;
        const float top_half_width=145.0; // leaves the whole first-line antenna visible
        const float join_height=320.0/9.0; // HD bitmap sides run straight below y=80/1080
        if(logical.y<join_height && abs(logical.x-320.0)<shoulder+1.0) {
            float t=logical.y/join_height;
            float half_width=lerp(top_half_width,shoulder,t*(2.0-t));
            float distance=abs(logical.x-320.0);
            float feather=0.5*640.0/geometry.x;
            float opacity=smoothstep(half_width-feather,half_width+feather,distance);
            // Preserve the original edge sampling exactly at the tangent.
            opacity=lerp(opacity,frame.a,smoothstep(join_height-2.0,join_height,logical.y));
            if(opacity<frame.a)frame*=opacity/frame.a;
            else if(opacity>frame.a) {
                // Carry the existing charcoal texture through the extra
                // corner material without moving or covering the game raster.
                float2 uv=float2(position.x/geometry.x,min(logical.y,18.0)/480.0);
                frame+=float4(bezel.Load(int3(int2(uv*geometry.xy),0)).rgb,1.0)*(opacity-frame.a);
            }
        }
    }

    if(frame.a>=1) return frame;
    // The VGG foreground starts at logical cell (6,16) in this crop.
    // Integrate coverage across adjacent cells when enlarging; at reduced
    // size the nearest-cell fallback keeps the background visible.
    float2 ratio=float2(312,240)/geometry.xy;
    float2 p=position*ratio+float2(6,16);
    float2 f=frac(p);
    float4 ink;
    if(all(ratio<=1)) {
        float2 uv=(floor(p)+min(f/ratio,0.5)+max((f-1)/ratio+0.5,0))/float2(320,260);
        ink=overlay.SampleLevel(coverage,uv,0);
    } else {
        // At a tiny window, use the nearest cell rather than lose RF video.
        ink=overlay.Load(int3(int2(p),0));
    }
    // Map the viewport to the reference scanout before selecting A or B.
    // The captured road uses two horizontal mappings: the bypass samples
    // at 9/8 source pixels per scanout pixel, and the expanded road at
    // half that rate. The origins and line offsets are registration values
    // for this capture, including the distinct fixed rear-view alignment.
    static const float road_bypass_scale = 1.125;
    static const float road_expanded_scale = 0.5625;
    static const float pan_to_source_pixels = 1.125;
    static const float expanded_source_origin = 514.75;
    static const float bypass_origin_correction = 49.75;
    int2 n=int2((2*uint2(position)+1)*uint2(624,480)/(2*uint2(geometry.xy)))+int2(60,32);
    uint parity=n.y&1;
    float3 background=0;
    if(rf_field[parity]>0.5) {
        static const int road_end_line = 362, captured_width = 720;
        static const int expanded_line_offset = 10, bypass_line_offset = 12;
        bool expand=n.y<road_end_line && rf_pan[parity+2]>0.5;
        float x=expand ? n.x*road_expanded_scale+expanded_source_origin-rf_pan[parity]*pan_to_source_pixels
                       : n.x*road_bypass_scale-bypass_origin_correction;
        if(x>=0 && x<captured_width) {
            int3 address=int3(int(floor(x)),n.y+(expand?expanded_line_offset:bypass_line_offset),0);
            background=(parity==0?disc.Load(address):rf_other.Load(address)).rgb;
            float gain=rf_gain[parity];
            if(gain<1) {
                float3 linear_rgb=lerp(background/12.92,pow((background+0.055)/1.055,2.4),
                                   step(0.04045,background))*gain;
                background=lerp(linear_rgb*12.92,1.055*pow(linear_rgb,1.0/2.4)-0.055,step(0.0031308,linear_rgb));
            }
        }
    }
    return float4(frame.rgb+(ink.rgb+background*(1-ink.a))*(1-frame.a),1);
}
)";
struct WindowHandle {
    HANDLE value = nullptr;
    WindowHandle() = default;
    WindowHandle(const WindowHandle&) = delete;
    WindowHandle& operator=(const WindowHandle&) = delete;
    ~WindowHandle() { if (value) CloseHandle(value); }
    operator HANDLE() const { return value; }
    WindowHandle& operator=(HANDLE handle) {
        if (value) CloseHandle(value);
        value = handle;
        return *this;
    }
};
} // namespace
struct Renderer {
#if SR_DIAGNOSTICS
    using Stats = Presenter::Stats;
#endif
    explicit Renderer(HWND window,sr::VideoFilter filter);
    bool present(const std::vector<std::uint32_t>& pixels,const sr::DisplayLayers* layers=nullptr,std::uint64_t field=0);
#if SR_DIAGNOSTICS
    Stats stats() const;
#endif
#if SR_DIAGNOSTICS
    void verify_pixels();
#endif
    HWND window;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain2> swap;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11Texture2D> upload;
    ComPtr<ID3D11ShaderResourceView> source;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11PixelShader> layered_ps,direct_ps,vertical_ps,bilinear_ps,rf_ps;
    ComPtr<ID3D11Texture2D> overlay_upload,bezel_upload;
    ComPtr<ID3D11ShaderResourceView> overlay_source,bezel_source;
    ComPtr<ID3D11SamplerState> coverage_sampler;
    ComPtr<ID3D11Buffer> display_constants;
    ComPtr<ID3D11Texture2D> disc_upload;
    ComPtr<ID3D11ShaderResourceView> disc_view;
    std::shared_ptr<const std::vector<std::uint32_t>> uploaded_disc;
    ComPtr<ID3D11Texture2D> vertical_texture;
    ComPtr<ID3D11ShaderResourceView> vertical_source;
    ComPtr<ID3D11RenderTargetView> vertical_target;
    std::shared_ptr<const std::vector<std::uint32_t>> vertical_picture;
    unsigned vertical_height=0;
    struct RfTexture {
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> view;
        std::shared_ptr<const std::vector<std::uint32_t>> picture;
        ID3D11ShaderResourceView* stage(Renderer& owner,
            const std::shared_ptr<const std::vector<std::uint32_t>>& pixels) {
            if(!pixels)return nullptr;
            constexpr unsigned width=720,height=524;
            if(pixels->size()!=width*height)throw std::runtime_error("Invalid RF source dimensions");
            if(!texture) {
                D3D11_TEXTURE2D_DESC desc{};
                owner.upload->GetDesc(&desc);desc.Width=width;desc.Height=height;
                check(owner.device->CreateTexture2D(&desc,nullptr,&texture));
                check(owner.device->CreateShaderResourceView(texture.Get(),nullptr,&view));
            }
            if(picture!=pixels) {
                D3D11_MAPPED_SUBRESOURCE map{};
                check(owner.context->Map(texture.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&map));
                for(unsigned y=0;y<height;++y)
                    std::memcpy(static_cast<unsigned char*>(map.pData)+y*map.RowPitch,
                                pixels->data()+y*width,width*4);
                owner.context->Unmap(texture.Get(),0);
                picture=pixels;
            }
            return view.Get();
        }
    };
    std::array<RfTexture,2> rf_textures;
    const bool curved_bezel=std::getenv("SR_EXPERIMENT_RF_BEZEL_ARC")!=nullptr;
    bool separable_disc=true;
    sr::VideoFilter video_filter=sr::VideoFilter::cubic;
    std::uint64_t vertical_passes=0;
    SR_DIAGNOSTIC(ID3D11Query *probe_begin=nullptr,*probe_end=nullptr,*vertical_probe_begin=nullptr,*vertical_probe_end=nullptr;)
    sr::BezelCache bezel_cache;
    std::uint64_t uploaded_bezel_revision=0;
    std::vector<std::uint32_t> overlay_pixels;
    WindowHandle latency;
    unsigned width = 0, height = 0;
    bool occluded = false;
    unsigned upload_width=640,upload_height=480;
    sr::DisplayCompositor compositor;
    std::vector<std::uint32_t> composed;
    SR_DIAGNOSTIC(std::wstring adapter_name;)
    void draw(const std::vector<std::uint32_t> &pixels, unsigned w, unsigned h, ID3D11RenderTargetView *rt,
              unsigned image_width=640,unsigned image_height=480,const sr::DisplayLayers* layers=nullptr) {
        const bool rf=layers && layers->rf_pair.has_value();
        if(!rf && (image_width!=upload_width || image_height!=upload_height)) {
            // Only the graphics owner recreates resources. A queued field is
            // immutable, so resize never reads producer-owned game state.
            ID3D11ShaderResourceView* unbound=nullptr;
            context->PSSetShaderResources(0,1,&unbound);
            D3D11_TEXTURE2D_DESC desc{};upload->GetDesc(&desc);
            desc.Width=image_width;desc.Height=image_height;
            ComPtr<ID3D11Texture2D> replacement;
            ComPtr<ID3D11ShaderResourceView> replacement_source;
            check(device->CreateTexture2D(&desc,nullptr,&replacement));
            check(device->CreateShaderResourceView(replacement.Get(),nullptr,&replacement_source));
            upload=std::move(replacement);source=std::move(replacement_source);
            upload_width=image_width;upload_height=image_height;
        }
        if(!rf) {
        D3D11_MAPPED_SUBRESOURCE data{};
        check(context->Map(upload.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &data));
        for (unsigned y = 0; y < image_height; ++y)
            memcpy(static_cast<unsigned char *>(data.pData) + y * data.RowPitch, pixels.data() + y * image_width,
                   image_width * 4);
        context->Unmap(upload.Get(), 0);
        }
        const auto area=sr::display_viewport(w,h);
        constexpr float black[4]={0,0,0,1};
        context->ClearRenderTargetView(rt,black);
        D3D11_VIEWPORT viewport{float(area.x),float(area.y),float(area.width),float(area.height),0,1};
        context->RSSetViewports(1, &viewport);
        context->OMSetRenderTargets(1, &rt, nullptr);
        context->IASetInputLayout(nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vs.Get(), nullptr, 0);
        context->PSSetShader(ps.Get(), nullptr, 0);
        auto image = source.Get();
        auto filter = sampler.Get();
        context->PSSetShaderResources(0, 1, &image);
        context->PSSetSamplers(0, 1, &filter);
        if(layers) {
            const bool sample_disc=!rf && video_filter!=sr::VideoFilter::none && layers->disc_source;
            if(sample_disc) {
                if(layers->disc_source->size()!=760*488)throw std::runtime_error("Invalid experimental source picture");
                if(!disc_upload) {
                    D3D11_TEXTURE2D_DESC desc{};upload->GetDesc(&desc);desc.Width=760;desc.Height=488;
                    check(device->CreateTexture2D(&desc,nullptr,&disc_upload));
                    check(device->CreateShaderResourceView(disc_upload.Get(),nullptr,&disc_view));
                }
                if(uploaded_disc!=layers->disc_source) {
                    D3D11_MAPPED_SUBRESOURCE data{};
                    check(context->Map(disc_upload.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&data));
                    for(unsigned y=0;y<488;++y)memcpy(static_cast<unsigned char*>(data.pData)+y*data.RowPitch,
                        layers->disc_source->data()+y*760,760*4);
                    context->Unmap(disc_upload.Get(),0);uploaded_disc=layers->disc_source;
                }
            }
            if(sample_disc && video_filter==sr::VideoFilter::cubic && separable_disc && layers->disc_source && (vertical_picture!=layers->disc_source || vertical_height!=area.height)) {
                // The graphics owner alone creates and fills the cache. Keep
                // signed cubic values in FP32 and defer the original 2D range
                // clamp until horizontal interpolation. A pan reuses this pass.
                ID3D11ShaderResourceView* empty=nullptr;context->PSSetShaderResources(4,1,&empty);
                if(vertical_height!=area.height) {
                    D3D11_TEXTURE2D_DESC desc{};desc.Width=760;desc.Height=area.height;desc.MipLevels=desc.ArraySize=1;
                    desc.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;desc.SampleDesc.Count=1;
                    desc.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
                    ComPtr<ID3D11Texture2D> replacement;ComPtr<ID3D11ShaderResourceView> view;
                    ComPtr<ID3D11RenderTargetView> output;
                    check(device->CreateTexture2D(&desc,nullptr,&replacement));
                    check(device->CreateShaderResourceView(replacement.Get(),nullptr,&view));
                    check(device->CreateRenderTargetView(replacement.Get(),nullptr,&output));
                    vertical_texture=std::move(replacement);vertical_source=std::move(view);vertical_target=std::move(output);
                }
                const float constants[24]={760.f,float(area.height),0,0};
                context->UpdateSubresource(display_constants.Get(),0,nullptr,constants,0,0);
                auto cb=display_constants.Get();context->PSSetConstantBuffers(0,1,&cb);
                auto input=disc_view.Get();context->PSSetShaderResources(3,1,&input);
                auto output=vertical_target.Get();context->OMSetRenderTargets(1,&output,nullptr);
                D3D11_VIEWPORT native_viewport{0,0,760.f,float(area.height),0,1};context->RSSetViewports(1,&native_viewport);
                context->PSSetShader(vertical_ps.Get(),nullptr,0);
                SR_DIAGNOSTIC(if(vertical_probe_begin)context->End(vertical_probe_begin);)
                context->Draw(3,0);
                SR_DIAGNOSTIC(if(vertical_probe_end)context->End(vertical_probe_end);)
                context->OMSetRenderTargets(1,&rt,nullptr);context->RSSetViewports(1,&viewport);
                vertical_height=area.height;vertical_picture=layers->disc_source;++vertical_passes;
            }
            layers->overlay.texture_pixels(overlay_pixels);
            D3D11_MAPPED_SUBRESOURCE native{};
            check(context->Map(overlay_upload.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&native));
            for(unsigned y=0;y<260;++y)memcpy(static_cast<unsigned char*>(native.pData)+y*native.RowPitch,overlay_pixels.data()+y*320,320*4);
            context->Unmap(overlay_upload.Get(),0);
            const bool have_bezel=!layers->hide_bezel && bezel_cache.prepare(layers->bezel,
                layers->bezel_width,layers->bezel_height,area.width,area.height);
            if(have_bezel && uploaded_bezel_revision!=bezel_cache.revision()) {
                // Resource ownership stays on this graphics thread. Unbind the
                // old SRV before replacing it; queued fields retain only source artwork.
                D3D11_TEXTURE2D_DESC desc{};bezel_upload->GetDesc(&desc);
                if(desc.Width!=area.width || desc.Height!=area.height) {
                    ID3D11ShaderResourceView* empty=nullptr;context->PSSetShaderResources(2,1,&empty);
                    desc.Width=area.width;desc.Height=area.height;
                    ComPtr<ID3D11Texture2D> replacement;
                    ComPtr<ID3D11ShaderResourceView> replacement_view;
                    check(device->CreateTexture2D(&desc,nullptr,&replacement));
                    check(device->CreateShaderResourceView(replacement.Get(),nullptr,&replacement_view));
                    bezel_upload=std::move(replacement);bezel_source=std::move(replacement_view);
                }
                context->UpdateSubresource(bezel_upload.Get(),0,nullptr,bezel_cache.pixels().data(),area.width*4,0);
                uploaded_bezel_revision=bezel_cache.revision();
            }
            float constants[24]={float(area.width),float(area.height),float(area.x),float(area.y),
                                      layers->hide_bezel || !have_bezel?1.f:0.f,sample_disc?1.f:0.f,layers->disc_full_gpu?1.f:0.f,curved_bezel && rf?1.f:0.f,
                                      float(layers->disc_displacement),layers->disc_expanded?2.f:1.f,0,0};
            if(rf) {
                for(unsigned i=0;i<2;++i) {
                    const auto& f=layers->rf_pair->field[i];
                    constants[12+i]=float(f.pan);
                    constants[14+i]=f.expand?1.f:0.f;
                    constants[16+i]=f.video_enabled?1.f:0.f;
                    constants[20+i]=layers->rf_light_gain[i];
                }
            }
            context->UpdateSubresource(display_constants.Get(),0,nullptr,constants,0,0);
            auto buffer=display_constants.Get();context->PSSetConstantBuffers(0,1,&buffer);
            ID3D11ShaderResourceView* sources[]={overlay_source.Get(),bezel_source.Get()};
            context->PSSetShaderResources(1,2,sources);
            auto disc_resource=sample_disc?disc_view.Get():nullptr;
            context->PSSetShaderResources(3,1,&disc_resource);
            auto vertical_resource=layers->disc_source && video_filter==sr::VideoFilter::cubic && separable_disc?vertical_source.Get():nullptr;
            context->PSSetShaderResources(4,1,&vertical_resource);
            auto linear=coverage_sampler.Get();context->PSSetSamplers(1,1,&linear);
            if(rf) {
                const auto& a=layers->rf_rolling?layers->rf_rolling_sources[0]:layers->disc_source;
                const auto& b=layers->rf_rolling?layers->rf_rolling_sources[1]:layers->disc_source;
                auto* first=rf_textures[0].stage(*this,a);
                auto* second=(a==b)?first:rf_textures[1].stage(*this,b);
                context->PSSetShaderResources(3,1,&first);
                context->PSSetShaderResources(5,1,&second);
                context->PSSetShader(rf_ps.Get(),nullptr,0);
            } else context->PSSetShader(video_filter==sr::VideoFilter::bilinear || video_filter==sr::VideoFilter::none?bilinear_ps.Get():separable_disc?layered_ps.Get():direct_ps.Get(),nullptr,0);
        }
        SR_DIAGNOSTIC(if(probe_begin)context->End(probe_begin);)
        context->Draw(3, 0);
        SR_DIAGNOSTIC(if(probe_end)context->End(probe_end);)
    }
    void resize(unsigned w, unsigned h) {
        if (w == width && h == height)
            return;
        context->OMSetRenderTargets(0, nullptr, nullptr);
        target.Reset();
        check(swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN,
                                  DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT));
        ComPtr<ID3D11Texture2D> buffer;
        check(swap->GetBuffer(0, IID_PPV_ARGS(&buffer)));
        check(device->CreateRenderTargetView(buffer.Get(), nullptr, &target));
        width = w;
        height = h;
    }
};
Renderer::Renderer(HWND window,sr::VideoFilter filter) : window(window),video_filter(sr::resolve_video_filter(filter)) {
    auto p = this;
    if(const char* value=std::getenv("STARRIDER_D3D_CUBIC")) {
        const std::string mode=value;
        if(mode=="direct")separable_disc=false;
        else if(mode!="separable")throw std::runtime_error("STARRIDER_D3D_CUBIC must be direct or separable");
    }
    check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                            nullptr, 0, D3D11_SDK_VERSION, &p->device, nullptr, &p->context));
    ComPtr<IDXGIDevice> dxgi_device;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    check(p->device.As(&dxgi_device));
    check(dxgi_device->GetAdapter(&adapter));
    SR_DIAGNOSTIC(DXGI_ADAPTER_DESC adapter_desc{};
    check(adapter->GetDesc(&adapter_desc));
    p->adapter_name = adapter_desc.Description;)
    check(adapter->GetParent(IID_PPV_ARGS(&factory)));
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    ComPtr<IDXGISwapChain1> swap;
    check(factory->CreateSwapChainForHwnd(p->device.Get(), window, &desc, nullptr, nullptr, &swap));
    check(factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER));
    check(swap.As(&p->swap));
    check(p->swap->SetMaximumFrameLatency(1));
    p->latency = p->swap->GetFrameLatencyWaitableObject();
    if (!p->latency)
        throw std::runtime_error("No DXGI frame-latency wait handle");
    auto vertex = shader(shaders, "vs", "vs_4_0"), pixel = shader(shaders, "ps", "ps_4_0");
    check(
        p->device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, &p->vs));
    check(p->device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr, &p->ps));
    D3D11_TEXTURE2D_DESC texture{};
    texture.Width = 640;
    texture.Height = 480;
    texture.MipLevels = texture.ArraySize = 1;
    texture.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    texture.SampleDesc.Count = 1;
    texture.Usage = D3D11_USAGE_DYNAMIC;
    texture.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    texture.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    check(p->device->CreateTexture2D(&texture, nullptr, &p->upload));
    check(p->device->CreateShaderResourceView(p->upload.Get(), nullptr, &p->source));
    D3D11_SAMPLER_DESC sample{};
    sample.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    sample.AddressU = sample.AddressV = sample.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sample.MaxLOD = D3D11_FLOAT32_MAX;
    check(p->device->CreateSamplerState(&sample, &p->sampler));
    sample.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    check(device->CreateSamplerState(&sample,&coverage_sampler));
    auto rf=shader(shaders,"rf_display","ps_4_0");
    check(device->CreatePixelShader(rf->GetBufferPointer(),rf->GetBufferSize(),nullptr,&rf_ps));
    auto layered=shader(shaders,"layered","ps_4_0");
    check(device->CreatePixelShader(layered->GetBufferPointer(),layered->GetBufferSize(),nullptr,&layered_ps));
    auto direct=shader(shaders,"layered_direct","ps_4_0"),vertical=shader(shaders,"vertical_cubic","ps_4_0");
    check(device->CreatePixelShader(direct->GetBufferPointer(),direct->GetBufferSize(),nullptr,&direct_ps));
    check(device->CreatePixelShader(vertical->GetBufferPointer(),vertical->GetBufferSize(),nullptr,&vertical_ps));
    auto bilinear=shader(shaders,"layered_bilinear","ps_4_0");
    check(device->CreatePixelShader(bilinear->GetBufferPointer(),bilinear->GetBufferSize(),nullptr,&bilinear_ps));
    texture.Width=320;texture.Height=260;
    check(device->CreateTexture2D(&texture,nullptr,&overlay_upload));
    check(device->CreateShaderResourceView(overlay_upload.Get(),nullptr,&overlay_source));
    texture.Width=640;texture.Height=480;texture.Usage=D3D11_USAGE_DEFAULT;texture.CPUAccessFlags=0;
    check(device->CreateTexture2D(&texture,nullptr,&bezel_upload));
    check(device->CreateShaderResourceView(bezel_upload.Get(),nullptr,&bezel_source));
    D3D11_BUFFER_DESC constants{};constants.ByteWidth=96;constants.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    check(device->CreateBuffer(&constants,nullptr,&display_constants));
}
bool Renderer::present(const std::vector<std::uint32_t> &pixels,const sr::DisplayLayers* layers,std::uint64_t field) {
#ifdef SR_RF_VALIDATION
    const bool capture=layers && layers->rf_pair && std::getenv("SR_RF_VALIDATION_CAPTURE") &&
        (field==8337 || field==10480 || field==10481 || field==10517 || field==10518);
#else
    constexpr bool capture=false;
    (void)field;
#endif
    auto p = this;
    if (!layers && pixels.size() != 640 * 480)
        throw std::runtime_error("Invalid presentation image size");
    RECT client{};
    if (!GetClientRect(p->window, &client))
        throw std::runtime_error("Presentation HWND was destroyed before its worker");
    unsigned width = client.right, height = client.bottom;
    if (!width || !height)
        return false;
    if (p->occluded && !capture) {
        auto hr = p->swap->Present(0, DXGI_PRESENT_TEST);
        if (hr == DXGI_STATUS_OCCLUDED)
            return false;
        check(hr);
        p->occluded = false;
    }
    p->resize(width, height);
    if(layers) {
        const auto area=sr::display_viewport(width,height);
        if(!area.width || !area.height)return false;
        if(layers->rf_pair || (area.width>=320 && area.height>=260))
            p->draw(layers->background,width,height,p->target.Get(),640,480,layers);
        else {
            compositor.compose(*layers,area.width,area.height,composed);
            p->draw(composed,width,height,p->target.Get(),area.width,area.height);
        }
    } else p->draw(pixels, width, height, p->target.Get());
#ifdef SR_RF_VALIDATION
    if(capture) {
        ComPtr<ID3D11Texture2D> back, stage;
        check(p->swap->GetBuffer(0,IID_PPV_ARGS(&back)));
        D3D11_TEXTURE2D_DESC desc{};back->GetDesc(&desc);
        desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        desc.MiscFlags=0;
        check(p->device->CreateTexture2D(&desc,nullptr,&stage));
        p->context->CopyResource(stage.Get(),back.Get());
        D3D11_MAPPED_SUBRESOURCE data{};
        check(p->context->Map(stage.Get(),0,D3D11_MAP_READ,0,&data));
        std::ofstream out("native-"+std::to_string(field)+".argb",std::ios::binary);
        for(unsigned y=0;y<height;++y)
            out.write(static_cast<const char*>(data.pData)+y*data.RowPitch,width*4);
        p->context->Unmap(stage.Get(),0);
        if(!out)throw std::runtime_error("Cannot save native GPU readback");
    }
#endif
    auto hr = p->swap->Present(1, 0);
    p->occluded = hr == DXGI_STATUS_OCCLUDED;
    check(hr);
    return !p->occluded;
}

#if SR_DIAGNOSTICS
Presenter::Stats Renderer::stats() const {
    auto p = this;
    DXGI_FRAME_STATISTICS s{};
    if (FAILED(p->swap->GetFrameStatistics(&s)))
        return {};
    return {true, s.PresentCount, s.PresentRefreshCount, s.SyncQPCTime.QuadPart};
}
#endif

#if SR_DIAGNOSTICS
void Renderer::verify_pixels() {
    std::vector<std::uint32_t> pixels(sr::output_pixels);
    for(unsigned y=0;y<sr::output_height;++y)for(unsigned x=0;x<sr::output_width;++x)
        pixels[y*sr::output_width+x]=0xff000000u|((x&255)<<16)|((y&255)<<8)|((x^y)&255);
    auto hd_bezel=std::make_shared<std::vector<std::uint32_t>>(1440*1080,0xffff00ffu);
    for(unsigned y=0;y<1080;++y)for(unsigned x=0;x<1440;++x)
        if(x<19 || y<13 || x>=1417 || y>=1035 || (y>740 && x%71==0))
            (*hd_bezel)[y*1440+x]=0xff000000u|((x*83+y*137)&0x00fffffeu);
    // Native output must upload 1:1. Additional target shapes verify that
    // ordinary letterboxing never applies a second aspect correction.
    for(const auto dimensions:{std::pair{640u,480u},std::pair{800u,480u},std::pair{640u,520u},
                               std::pair{853u,641u},std::pair{1024u,768u},std::pair{1280u,768u},std::pair{1024u,900u},std::pair{1440u,1080u},std::pair{1920u,1080u}}) {
        const auto [w,h]=dimensions;
        const auto area=sr::display_viewport(w,h);
        auto expected_pixels=pixels;
        std::unique_ptr<sr::DisplayLayers> layers;
        unsigned image_width=640,image_height=480;
        if(w>=1024 || w==853) {
            std::array<std::uint8_t,40960> bytes{};
            std::array<std::uint32_t,16> palette{};palette[1]=0xffff0000u;
            sr::detail::OverlayScanout scan;
            for(unsigned y=0;y<256;++y) {
                for(unsigned x=0;x<160;++x)bytes[x*256+y]=w==1024?(y==60?0x11:0):std::uint8_t(x*37+y*53);
                if(w!=1024)for(unsigned i=0;i<16;++i)palette[i]=0xff000000u|((y*83253+i*57891)&0xffffffu);
                scan.advance(y,bytes.data(),palette.data(),w!=1024 && y%5==0);
            }
            layers=std::make_unique<sr::DisplayLayers>(sr::DisplayLayers{pixels,scan.snapshot(),hd_bezel,w==853,1440,1080});
            image_width=area.width;image_height=area.height;
            compositor.compose(*layers,image_width,image_height,expected_pixels);
        }
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=w;desc.Height=h;desc.MipLevels=desc.ArraySize=1;
        desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;
        desc.BindFlags=D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> target,readback;
        ComPtr<ID3D11RenderTargetView> view;
        check(device->CreateTexture2D(&desc,nullptr,&target));
        check(device->CreateRenderTargetView(target.Get(),nullptr,&view));
        desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        check(device->CreateTexture2D(&desc,nullptr,&readback));
        if(layers) {
            draw(layers->background,w,h,view.Get(),640,480,layers.get());
            const auto revision=bezel_cache.revision();
            const auto uploaded=uploaded_bezel_revision;
            for(unsigned repeat=0;repeat<3;++repeat)draw(layers->background,w,h,view.Get(),640,480,layers.get());
            if(bezel_cache.revision()!=revision || uploaded_bezel_revision!=uploaded)
                throw std::runtime_error("Unchanged D3D viewport rebuilt or uploaded bezel");
        }
        else draw(expected_pixels,w,h,view.Get(),image_width,image_height);
        context->OMSetRenderTargets(0,nullptr,nullptr);
        context->CopyResource(readback.Get(),target.Get());
        D3D11_MAPPED_SUBRESOURCE data{};
        check(context->Map(readback.Get(),0,D3D11_MAP_READ,0,&data));
        bool same=true;
        unsigned maximum_error=0;
        for(unsigned y=0;y<h;++y) {
            const auto* row=reinterpret_cast<const std::uint32_t*>(
                static_cast<const unsigned char*>(data.pData)+y*data.RowPitch);
            for(unsigned x=0;x<w;++x) {
                const auto expected=x<area.x || x>=area.x+area.width || y<area.y || y>=area.y+area.height
                    ?0xff000000u:expected_pixels[(y-area.y)*image_width+x-area.x];
                if(layers) {
                    for(unsigned shift:{0u,8u,16u}) {
                        const auto error=unsigned(std::abs(int((row[x]>>shift)&255)-int((expected>>shift)&255)));
                        maximum_error=std::max(maximum_error,error);same=same && error<=2;
                    }
                } else same=same && row[x]==expected;
            }
        }
        context->Unmap(readback.Get(),0);
        if(!same)throw std::runtime_error("GPU output/readback differs at "+std::to_string(w)+"x"+std::to_string(h)+" max channel error "+std::to_string(maximum_error));
    }
#include "diagnostics/gpu_sampler_check.inc"
}
#endif

namespace {

#if SR_DIAGNOSTICS
std::int64_t qpc_now() {
    LARGE_INTEGER value;
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}
#endif

// DXGI may synchronously send messages to its HWND's owner. Pump sent messages
// during construction, verification, and joining, otherwise the UI and renderer
// can deadlock. Posted input/paint messages remain for the normal message loop.
bool wait_with_sent_messages(HANDLE event, DWORD timeout = INFINITE) {
    const auto start = GetTickCount64();
    for (;;) {
        const auto elapsed = GetTickCount64() - start;
        const DWORD remaining = timeout == INFINITE ? INFINITE :
            (elapsed >= timeout ? 0 : timeout - DWORD(elapsed));
        const auto result = MsgWaitForMultipleObjects(1, &event, FALSE, remaining, QS_SENDMESSAGE);
        if (result == WAIT_OBJECT_0) return true;
        if (result == WAIT_TIMEOUT) return false;
        if (result != WAIT_OBJECT_0 + 1)
            throw std::runtime_error("Presentation worker wait failed");
        MSG message;
        PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
    }
}
}

struct Presenter::Impl {
    std::mutex mutex;
    std::condition_variable changed;
    PresentationMailbox mailbox;
    std::thread worker;
    HANDLE stop = nullptr, ready = nullptr, done = nullptr, drained = nullptr;
    bool stopping = false;
    SR_DIAGNOSTIC(HANDLE verified = nullptr; bool verify_requested = false;)
    std::exception_ptr error;
    SR_DIAGNOSTIC(Stats snapshot;)
    SR_DIAGNOSTIC(std::wstring adapter;)

#if SR_DIAGNOSTICS
    std::array<PresentationRecord, 65536> records{};
    std::size_t record_count = 0;

#endif
    std::uint64_t sequence = 0;
    const std::thread::id owner = std::this_thread::get_id();

#if SR_DIAGNOSTICS
    const PresentationMailbox::Clock::time_point clock_origin = PresentationMailbox::Clock::now();
    const std::int64_t qpc_origin = qpc_now();
    std::int64_t qpc_frequency = 0;

#endif
    Impl() {

#if SR_DIAGNOSTICS
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        qpc_frequency = frequency.QuadPart;

#endif
        stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        SR_DIAGNOSTIC(verified = CreateEventW(nullptr, TRUE, FALSE, nullptr);)
        drained = CreateEventW(nullptr, TRUE, TRUE, nullptr);
        if (!stop || !ready || !done || !drained SR_DIAGNOSTIC(|| !verified)) {
            close_handles();
            throw std::runtime_error("Cannot create presentation worker events");
        }
    }
    void close_handles() {
        for (auto event : {stop, ready, done, drained SR_DIAGNOSTIC(, verified)}) if (event) CloseHandle(event);
    }
    ~Impl() {
        if (worker.joinable()) {
            {
                std::lock_guard lock(mutex);
                stopping = true;
            }
            SetEvent(stop);
            changed.notify_all();
            // Destruction is required on the HWND/UI owner thread.
            // Keep resources alive until all in-flight D3D work has returned.
            try { wait_with_sent_messages(done); } catch (...) {}
            worker.join();
        }
        close_handles();
    }
    void require_owner() const {
        if (std::this_thread::get_id() != owner)
            throw std::runtime_error("Presentation calls require the HWND owner thread");
    }
#if SR_DIAGNOSTICS
    std::int64_t deadline_qpc(PresentationMailbox::Clock::time_point due) const {
        return qpc_origin + std::int64_t(std::chrono::duration<double>(due - clock_origin).count()
                                        * double(qpc_frequency));
    }
#endif
    void run(HWND window,sr::VideoFilter filter) noexcept {
        try {
            // Every D3D/DXGI object, its latency handle, and their destruction
            // belong to this thread. Only immutable pixel snapshots cross it.
            Renderer renderer(window,filter);
            PresentationMailbox::Frame active;
            SR_DIAGNOSTIC({
                std::lock_guard lock(mutex);
                adapter = renderer.adapter_name;
            })
            SetEvent(ready);
            SR_DIAGNOSTIC(Stats previous;)
            bool available = false;
            for (;;) {
                {
                    std::unique_lock lock(mutex);
                    changed.wait(lock, [&] { return stopping SR_DIAGNOSTIC(|| verify_requested) || mailbox.size(); });
                    if (stopping) break;

#if SR_DIAGNOSTICS
                    if (verify_requested) {
                        verify_requested = false;
                        lock.unlock();
                        renderer.verify_pixels();
                        SetEvent(verified);
                        continue;
                    }

#endif
                    const auto due = mailbox.next_due();
                    if (PresentationMailbox::Clock::now() < due) {
                        changed.wait_until(lock, due);
                        continue;
                    }
                }
                // Never hold the queue mutex over compositor availability. Stop
                // interrupts a locked/occluded desktop's wait; 100 ms polls keep
                // verification and occlusion recovery responsive without spins.
                if (!available) {
                    HANDLE events[]{stop, renderer.latency};
                    const auto wait = WaitForMultipleObjects(2, events, FALSE, 100);
                    if (wait == WAIT_OBJECT_0) break;
                    if (wait == WAIT_TIMEOUT) {
                        auto test = renderer.swap->Present(0, DXGI_PRESENT_TEST);
                        if (test != DXGI_STATUS_OCCLUDED) check(test);
                        continue;
                    }
                    if (wait != WAIT_OBJECT_0 + 1)
                        throw std::runtime_error("DXGI frame-latency wait failed");
                    // Keep this grant until an image was actually submitted.
                    // Expiring a queued image must not consume the only signal.
                    available = true;
                }
                const auto now = PresentationMailbox::Clock::now();
                {
                    std::lock_guard lock(mutex);
                    if (stopping) break;
                    // Select after waiting, so fields made obsolete while DWM
                    // blocked are replaced rather than presented in a burst.
                    if (!mailbox.take_due(now, active)) {
                        if (!mailbox.size()) SetEvent(drained);
                        continue;
                    }
                }

#if SR_DIAGNOSTICS
                PresentationRecord record;
                record.field = active.field;
                record.due_qpc = deadline_qpc(active.due);
                record.begin_qpc = qpc_now();

#endif
                const bool visible = renderer.present(active.pixels,active.layers.get(),active.field);
                available = !visible;

#if SR_DIAGNOSTICS
                record.return_qpc = qpc_now();
                auto display = renderer.stats();

#endif
                std::lock_guard lock(mutex);
                if (!mailbox.size()) SetEvent(drained);

#if SR_DIAGNOSTICS
                snapshot.valid = display.valid;
                snapshot.present_count = display.present_count;
                snapshot.refresh_count = display.refresh_count;
                snapshot.sync_qpc = display.sync_qpc;
                snapshot.maximum_age_ms = std::max(snapshot.maximum_age_ms,
                    std::chrono::duration<double, std::milli>(now - active.due).count());
                if (!visible) {
                    ++snapshot.hidden;
                    continue;
                }
                ++snapshot.presented;
                // A refresh delta excess estimates native refresh repeats. It
                // is unavailable on unsupported statistics/disjoint epochs and
                // is not a claim about physical scanout or photon timing.
                // Successful statistics can initially contain zero counters,
                // before DWM supplies its desktop refresh epoch. Do not count
                // that first epoch jump as repeated refreshes.
                if (display.valid && previous.valid && previous.present_count > 0 &&
                    previous.refresh_count > 0 && display.present_count >= previous.present_count &&
                    display.refresh_count >= previous.refresh_count) {
                    const auto frames = display.present_count - previous.present_count;
                    const auto refreshes = display.refresh_count - previous.refresh_count;
                    if (refreshes > frames) snapshot.refresh_repeats_estimate += refreshes - frames;
                }
                previous = display;
                record.present_count = display.present_count;
                record.refresh_count = display.refresh_count;
                record.dxgi_valid = display.valid;
                if (record_count < records.size()) records[record_count++] = record;
                else ++snapshot.log_overflow;

#endif
            }
        } catch (...) {
            std::lock_guard lock(mutex);
            error = std::current_exception();
        }
        SetEvent(ready);
        SR_DIAGNOSTIC(SetEvent(verified);)
        SetEvent(drained);
        SetEvent(done);
    }
};

Presenter::Presenter(HWND window,sr::VideoFilter filter) : p(std::make_unique<Impl>()) {
    if (GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId())
        throw std::runtime_error("Presenter must be constructed on its HWND owner thread");
    p->worker = std::thread([state = p.get(), window,filter] { state->run(window,filter); });
    wait_with_sent_messages(p->ready);
    check_error();
}
Presenter::~Presenter() = default;
void Presenter::check_error() const {
    std::lock_guard lock(p->mutex);
    if (p->error) std::rethrow_exception(p->error);
}
void Presenter::present(const std::vector<std::uint32_t>& pixels) {
    p->require_owner();
    present_at(pixels, PresentationMailbox::Clock::now(), ++p->sequence);
}
void Presenter::present_at(const std::vector<std::uint32_t>& pixels,
                          std::chrono::steady_clock::time_point due, std::uint64_t field) {
    p->require_owner();
    std::lock_guard lock(p->mutex);
    if (p->error) std::rethrow_exception(p->error);
    if (p->stopping) throw std::runtime_error("Presentation worker stopped");
    p->mailbox.push(pixels, due, field);
    ResetEvent(p->drained);
    p->changed.notify_one();
}
void Presenter::present_layers_at(const sr::DisplayLayers& layers,sr::host::Deadline due,std::uint64_t field) {
    p->require_owner();
    // Copy before returning: the core/preparation workers may immediately
    // advance and recycle their field buffers while DXGI is still waiting.
    auto captured=std::make_shared<const sr::DisplayLayers>(layers);
    std::lock_guard lock(p->mutex);
    if(p->error)std::rethrow_exception(p->error);
    if(p->stopping)throw std::runtime_error("Presentation worker stopped");
    p->mailbox.push({},due,field,std::move(captured));
    ResetEvent(p->drained);p->changed.notify_one();
}

#if SR_DIAGNOSTICS
Presenter::Stats Presenter::stats() const {
    std::lock_guard lock(p->mutex);
    if (p->error) std::rethrow_exception(p->error);
    auto value = p->snapshot;
    value.enqueued = p->mailbox.submitted;
    value.replaced = p->mailbox.replaced;
    value.expired = p->mailbox.expired;
    value.queue_depth = unsigned(p->mailbox.size());
    value.queue_high_water = p->mailbox.high_water;
    value.maximum_queue_age_ms = std::chrono::duration<double, std::milli>(
        p->mailbox.maximum_observed_age).count();
    return value;
}
#endif

#if SR_DIAGNOSTICS
std::wstring Presenter::device_name() const {
    std::lock_guard lock(p->mutex);
    if (p->error) std::rethrow_exception(p->error);
    return p->adapter;
}
#endif

#if SR_DIAGNOSTICS
std::vector<Presenter::PresentationRecord> Presenter::presentation_records() const {
    std::lock_guard lock(p->mutex);
    if (p->error) std::rethrow_exception(p->error);
    return {p->records.begin(), p->records.begin() + p->record_count};
}
#endif

bool Presenter::drain(std::chrono::milliseconds timeout) {
    p->require_owner();
    if (timeout.count() < 0 || timeout.count() >= INFINITE)
        throw std::runtime_error("Invalid presentation drain timeout");
    const bool complete = wait_with_sent_messages(p->drained, DWORD(timeout.count()));
    check_error();
    return complete;
}

#if SR_DIAGNOSTICS
void Presenter::write_telemetry(const std::filesystem::path& path) const {
    const auto records = presentation_records();
    std::ofstream output(path);
    output << "field,due_qpc,begin_qpc,return_qpc,present_count,refresh_count,dxgi_valid\n";
    for (const auto& value : records)
        output << value.field << ',' << value.due_qpc << ',' << value.begin_qpc << ','
               << value.return_qpc << ',' << value.present_count << ',' << value.refresh_count
               << ',' << value.dxgi_valid << '\n';
    if (!output) throw std::runtime_error("Presentation telemetry write failed");
}
#endif

#if SR_DIAGNOSTICS
void Presenter::verify_pixels() {
    p->require_owner();
    {
        std::lock_guard lock(p->mutex);
        if (p->error) std::rethrow_exception(p->error);
        ResetEvent(p->verified);
        p->verify_requested = true;
    }
    p->changed.notify_one();
    wait_with_sent_messages(p->verified);
    check_error();
}
#endif

