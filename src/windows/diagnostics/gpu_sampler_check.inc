// Included inside Renderer::verify_pixels. Independent CPU cubic reference
// checks actual GPU readback, both stretch modes, odd displacement and resize.
auto picture=std::make_shared<std::vector<std::uint32_t>>(760*488);
for(unsigned y=0;y<488;++y)for(unsigned x=0;x<760;++x)
    (*picture)[y*760+x]=0xff000000u|(((x/7*31+y/11*17)&255)<<16)|(((x*3+y*5)&255)<<8)|(((x/2+y/3)%2)*255);
if(const char* file_name=std::getenv("STARRIDER_GPU_CHECK_SOURCE")) {
    std::ifstream file(std::filesystem::path(file_name),std::ios::binary);
    file.read(reinterpret_cast<char*>(picture->data()),std::streamsize(picture->size()*4));
    if(file.gcount()!=std::streamsize(picture->size()*4) || file.peek()!=std::char_traits<char>::eof())
        throw std::runtime_error("Invalid GPU reference capture source");
}
auto weight=[](float t) {
    t=std::abs(t);constexpr float a=-0.75f;
    return t<=1 ? (a+2)*t*t*t-(a+3)*t*t+1 : (t<2 ? a*t*t*t-5*a*t*t+8*a*t-4*a : 0.f);
};
const bool saved_separable=separable_disc;
const auto saved_filter=video_filter;
for(unsigned method:{0u,1u,2u,3u}) {
const bool linear=method==2,cached=method==1,none=method==3;
separable_disc=cached;video_filter=none?sr::VideoFilter::none:linear?sr::VideoFilter::bilinear:sr::VideoFilter::cubic;
for(const auto size:{std::pair{853u,641u},std::pair{1920u,1080u},std::pair{3840u,2160u}}) {
    const auto [w,h]=size;const auto area=sr::display_viewport(w,h);
    for(bool full_gpu:{false,true})for(bool expanded:{false,true}) {
        const int origin=expanded?-433:-50;
        sr::DisplayLayers layers;layers.hide_bezel=true;layers.disc_source=picture;
        layers.disc_displacement=origin;layers.disc_expanded=expanded;
        layers.disc_full_gpu=full_gpu;
        sr::video_background(*picture,{0,0,origin,expanded,true},layers.background);
        D3D11_TEXTURE2D_DESC desc{};desc.Width=w;desc.Height=h;desc.MipLevels=desc.ArraySize=1;
        desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> target,readback;ComPtr<ID3D11RenderTargetView> view;
        check(device->CreateTexture2D(&desc,nullptr,&target));
        check(device->CreateRenderTargetView(target.Get(),nullptr,&view));
        desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        check(device->CreateTexture2D(&desc,nullptr,&readback));
        draw(layers.background,w,h,view.Get(),640,480,&layers);
        const auto passes=vertical_passes;
        for(unsigned repeat=0;repeat<2;++repeat) {
            layers.disc_displacement=origin+int(repeat+1);
            draw(layers.background,w,h,view.Get(),640,480,&layers);
        }
        layers.disc_displacement=origin;draw(layers.background,w,h,view.Get(),640,480,&layers);
        if(vertical_passes!=passes)throw std::runtime_error("D3D pan rebuilt the vertical cubic cache");
        context->OMSetRenderTargets(0,nullptr,nullptr);context->CopyResource(readback.Get(),target.Get());
        D3D11_MAPPED_SUBRESOURCE data{};check(context->Map(readback.Get(),0,D3D11_MAP_READ,0,&data));
        unsigned checked=0,changed=0,left_changed=0,maximum_error=0;bool left_equal=true;
        for(unsigned y=0;y<h;++y) {
            const auto* row=reinterpret_cast<const std::uint32_t*>(static_cast<const unsigned char*>(data.pData)+y*data.RowPitch);
            for(unsigned x=0;x<w;++x) {
                const bool inside=x>=area.x && x<area.x+area.width && y>=area.y && y<area.y+area.height;
                const unsigned sx=inside?(2*(x-area.x)+1)*640/(2*area.width):0;
                const unsigned sy=inside?(2*(y-area.y)+1)*480/(2*area.height):0;
                const auto old=inside?layers.background[sy*640+sx]:0xff000000u;
                if(none || !inside || (!full_gpu && x-area.x<area.width/2)) {left_equal=left_equal && row[x]==old;continue;}
                if(x%7 || y%7)continue;
                const float lx=(float(x-area.x)+.5f)*640/area.width;
                const float ly=(float(y-area.y)+.5f)*480/area.height;
                float px=0,py=0;int minx=0,miny=0,maxx=759,maxy=335;bool sampled=false;
                if(ly>=23 && ly<333) {
                    const float q=(lx-origin)/(expanded?2.f:1.f);
                    if(q>=0 && q<760) {px=q-.5f;py=ly*520/480-25-.5f;sampled=true;}
                } else if(lx>=199 && lx<432 && ly>=334 && ly<444) {
                    px=219+(lx-199)*301/233-.5f;py=336+ly*520/480-362-.5f;
                    minx=219;miny=336;maxx=519;maxy=454;sampled=true;
                }
                if(!sampled) {left_equal=left_equal && row[x]==old;continue;}
                const int bx=int(std::floor(px)),by=int(std::floor(py));
                auto texel=[&](int tx,int ty,unsigned shift) {
                    return float(((*picture)[std::clamp(ty,miny,maxy)*760+std::clamp(tx,minx,maxx)]>>shift)&255);
                };
                for(unsigned shift:{0u,8u,16u}) {
                    float sum=0;
                    for(int dy=-1;dy<=2;++dy)for(int dx=-1;dx<=2;++dx)
                        sum+=texel(bx+dx,by+dy,shift)*weight(float(bx+dx)-px)*weight(float(by+dy)-py);
                    const auto a=texel(bx,by,shift),b=texel(bx+1,by,shift),c=texel(bx,by+1,shift),d=texel(bx+1,by+1,shift);
                    if(linear) {
                        const float fx=px-bx,fy=py-by;
                        sum=(a*(1-fx)+b*fx)*(1-fy)+(c*(1-fx)+d*fx)*fy;
                    }
                    const int expected=int(std::lround(std::clamp(sum,std::min({a,b,c,d}),std::max({a,b,c,d}))));
                    const auto error=unsigned(std::abs(int((row[x]>>shift)&255)-expected));
                    maximum_error=std::max(maximum_error,error);
                }
                ++checked;if(row[x]!=old) {++changed;if(x-area.x<area.width/2)++left_changed;}
            }
        }
        if(const char* capture=std::getenv("STARRIDER_GPU_CHECK_CAPTURE");capture && w==3840 && expanded) {
            std::ofstream file(std::filesystem::path(capture),std::ios::binary);file<<"P6\n"<<w<<' '<<h<<"\n255\n";
            for(unsigned y=0;y<h;++y) {
                const auto* row=reinterpret_cast<const std::uint32_t*>(static_cast<const unsigned char*>(data.pData)+y*data.RowPitch);
                for(unsigned x=0;x<w;++x) {const char rgb[]={char(row[x]>>16),char(row[x]>>8),char(row[x])};file.write(rgb,3);}
            }
        }
        context->Unmap(readback.Get(),0);
        if(!left_equal || maximum_error>2 || (!none && (!checked || !changed || (full_gpu && !left_changed))))
            throw std::runtime_error("Experimental GPU split verification failed: left="+std::to_string(left_equal)+" max="+std::to_string(maximum_error));
        std::printf("GPU %s %s %ux%u stretch=%d: %u reference samples, max error %u, left GPU changes %u\n",none?"none":linear?"bilinear":cached?"cached cubic":"direct cubic",full_gpu?"full":"split",w,h,expanded?2:1,checked,maximum_error,left_changed);
    }
}
}
if(std::getenv("STARRIDER_GPU_BENCH")) {
    constexpr unsigned w=3840,h=2160,count=60;
    D3D11_TEXTURE2D_DESC desc{};desc.Width=w;desc.Height=h;desc.MipLevels=desc.ArraySize=1;
    desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> output;ComPtr<ID3D11RenderTargetView> view;
    check(device->CreateTexture2D(&desc,nullptr,&output));check(device->CreateRenderTargetView(output.Get(),nullptr,&view));
    for(bool fresh:{false,true})for(unsigned method:{0u,1u,2u}) {
        separable_disc=method==1;video_filter=method==2?sr::VideoFilter::bilinear:sr::VideoFilter::cubic;
        sr::DisplayLayers layers;layers.hide_bezel=true;layers.disc_full_gpu=true;layers.disc_source=picture;
        layers.disc_displacement=-433;layers.disc_expanded=true;
        sr::video_background(*picture,{0,0,-433,true,true},layers.background);
        for(unsigned i=0;i<8;++i)draw(layers.background,w,h,view.Get(),640,480,&layers);
        D3D11_QUERY_DESC q{};q.Query=D3D11_QUERY_TIMESTAMP_DISJOINT;
        ComPtr<ID3D11Query> interval,begin,end;check(device->CreateQuery(&q,&interval));
        q.Query=D3D11_QUERY_TIMESTAMP;check(device->CreateQuery(&q,&begin));check(device->CreateQuery(&q,&end));
        std::array<std::array<ComPtr<ID3D11Query>,4>,count> stamps;
        for(auto& frame:stamps)for(auto& stamp:frame)check(device->CreateQuery(&q,&stamp));
        context->Begin(interval.Get());context->End(begin.Get());const auto began=std::chrono::steady_clock::now();
        const auto prior_passes=vertical_passes;
        for(unsigned i=0;i<count;++i) {
            probe_begin=stamps[i][0].Get();probe_end=stamps[i][1].Get();
            vertical_probe_begin=stamps[i][2].Get();vertical_probe_end=stamps[i][3].Get();
            if(fresh && i%2==0)layers.disc_source=std::make_shared<std::vector<std::uint32_t>>(*picture);
            layers.disc_displacement=-433+int(i%64);draw(layers.background,w,h,view.Get(),640,480,&layers);
        }
        probe_begin=probe_end=vertical_probe_begin=vertical_probe_end=nullptr;
        const double cpu=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count()/count;
        context->End(end.Get());context->End(interval.Get());context->Flush();
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT timing{};UINT64 first=0,last=0;
        while(context->GetData(interval.Get(),&timing,sizeof(timing),0)==S_FALSE)Sleep(1);
        check(context->GetData(begin.Get(),&first,sizeof(first),0));check(context->GetData(end.Get(),&last,sizeof(last),0));
        if(timing.Disjoint)throw std::runtime_error("Disjoint GPU benchmark timestamps");
        if(method==1 && vertical_passes-prior_passes!=(fresh?count/2:0))throw std::runtime_error("D3D cubic cache reuse count differs");
        UINT64 draw_ticks=0;
        for(unsigned i=0;i<count;++i) {
            UINT64 a=0,b=0;
            check(context->GetData(stamps[i][0].Get(),&a,sizeof(a),0));check(context->GetData(stamps[i][1].Get(),&b,sizeof(b),0));draw_ticks+=b-a;
            if(method==1 && fresh && i%2==0) {
                check(context->GetData(stamps[i][2].Get(),&a,sizeof(a),0));check(context->GetData(stamps[i][3].Get(),&b,sizeof(b),0));draw_ticks+=b-a;
            }
        }
        std::printf("BENCH method=%u source=%s gpu_draw_ms=%.4f gpu_span_ms=%.4f cpu_submit_ms=%.4f vertical_passes=%llu\n",
            method,fresh?"30Hz":"cached",double(draw_ticks)*1000/timing.Frequency/count,double(last-first)*1000/timing.Frequency/count,cpu,
            static_cast<unsigned long long>(vertical_passes-prior_passes));
    }
}
separable_disc=saved_separable;video_filter=saved_filter;
