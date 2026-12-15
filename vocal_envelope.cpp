// SPDX-License-Identifier: GPL-3.0-only
#include "vocal_envelope.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <numbers>
#include <mutex>

namespace ayaori {
namespace {
// Two real channels packed in one transform. Linked gains at k and N-k
// preserve the stereo image, including a completely out-of-phase take.
using Bin=std::complex<float>;
struct Analysis {
    int n,half,stride;
    std::vector<Bin> bins,roots;
    std::vector<float> window,energy,gain,envelope;
    std::vector<int> reversed;
    explicit Analysis(int rate)
        :n(int(std::bit_ceil(unsigned(rate/30)))),half(n/2),stride(n/4),
         bins(n),roots(half),
         window(n),energy(half+1),gain(half+1),envelope(half+1),reversed(n){
        for(int i=0;i<half;++i)roots[i]=std::polar(1.f,-2*std::numbers::pi_v<float>*i/n);
        for(int i=0;i<n;++i){
            window[i]=float(std::sin(std::numbers::pi*i/n));
            reversed[i]=(reversed[i/2]>>1)+(i%2)*half;
        }
    }
    void fft(bool inverse){
        for(int i=0;i<n;++i)if(i<reversed[i])std::swap(bins[i],bins[reversed[i]]);
        for(int size=2;size<=n;size*=2){
            const int width=size/2,step=n/size;
            for(int start=0;start<n;start+=size)for(int j=0;j<width;++j){
                auto& a=bins[start+j];
                auto& b=bins[start+j+width];
                auto w=roots[j*step];
                auto x=b*(inverse?std::conj(w):w);
                b=a-x;a+=x;
            }
        }
    }
    // Estimate a continuous power envelope through the energetic partials.
    // Include both adjacent bins to reduce sensitivity to bin-centre offsets.
    int envelopeFromPeaks(float floor){
        int previous=0,count=0;
        float last=floor;
        for(int k=1;k+1<half;++k){
            const auto left=energy[k-1],centre=energy[k],right=energy[k+1];
            if(centre<=left || centre<right || centre<floor)continue;
            const auto p=left+centre+right;
            const auto from=count?last:p;
            for(int j=previous;j<=k;++j)envelope[j]=std::lerp(from,p,float(j-previous)/(k-previous));
            previous=k;last=p;++count;
        }
        for(int k=previous;k<=half;++k)envelope[k]=last;
        return count;
    }
    void shift(double scale){
        double power=0;
        float peak=0;
        for(int k=0;k<=half;++k){
            const float p=std::norm(bins[k])+std::norm(bins[k?n-k:0]);
            energy[k]=p;power+=p;peak=std::max(peak,p);
        }
        // Sparse impulses, fricatives and the noise floor have no stable
        // resonance to retune. Ease into voiced material instead.
        if(power<1e-8)return;
        const float amount=std::clamp(float((peak/power-.035)*10.),0.f,1.f);
        if(amount==0)return;
        if(envelopeFromPeaks(peak*.0001f)<3)return;
        const float floor=peak*1e-6f;
        double changed=0;
        for(int k=0;k<=half;++k){
            const double x=std::min(double(half),k*scale);
            const int i=int(x);
            const float target=std::lerp(envelope[i],envelope[std::min(half,i+1)],float(x-i));
            const float ratio=std::sqrt((target+floor)/(envelope[k]+floor));
            gain[k]=std::lerp(1.f,std::clamp(ratio,.0625f,16.f),amount);
            changed+=energy[k]*gain[k]*gain[k];
        }
        const float level=std::clamp(float(std::sqrt(power/changed)),.5f,2.f);
        for(int k=0;k<n;++k)bins[k]*=level*gain[std::min(k,n-k)];
    }
};
VocalBuffer process(const SampleSlot& slot,int shift){
    const int count=slot.frames(),ch=slot.data->channels;
    auto output=std::make_shared<std::vector<float>>(size_t(count)*ch);
    const auto* pcm=slot.data->pcm.data()+size_t(slot.first)*ch;
    Analysis a(slot.data->rate);
    const double scale=std::exp2(-shift/1200.);
    // The four squared sine windows sum to 2 everywhere, also at both
    // supported clip edges. No pre-roll leaks in from outside a trim.
    for(int f=a.stride-a.n;f<count;f+=a.stride){
        const int lo=std::max(0,-f),hi=std::min(a.n,count-f);
        std::fill_n(a.bins.begin(),lo,Bin{});
        std::fill(a.bins.begin()+hi,a.bins.end(),Bin{});
        for(int i=lo;i<hi;++i){
            auto* in=pcm+(f+i)*ch;
            a.bins[i]=Bin(in[0],ch==2?in[1]:0)*(a.window[i]/32768.f);
        }
        a.fft(false);
        a.shift(scale);
        a.fft(true);
        for(int i=lo;i<hi;++i){
            auto* out=output->data()+(f+i)*ch;
            Bin b=a.bins[i]*(a.window[i]/(2*a.n));
            out[0]+=b.real();
            if(ch==2)out[1]+=b.imag();
        }
    }
    return output;
}
}
VocalBuffer vocalEnvelope(const SampleSlot& slot,int shift){
    if(!shift || !slot.data || !slot.valid() || slot.frames()<slot.data->rate/100)return {};
    // Control threads only. Keep the work independent of tempo, loop count,
    // start tick and output rate. Never retain a project, a take or a buffer.
    struct Entry {
        std::weak_ptr<const Sample> data;
        int first=0,last=0,shift=0;
        std::weak_ptr<const std::vector<float>> buffer;
    };
    static std::array<Entry,MaxAudioClips> cache;
    static size_t cursor=0;
    static std::mutex guard;
    {
        const std::lock_guard lock(guard);
        for(const auto& item:cache)if(item.shift==shift && item.first==slot.first &&
                item.last==slot.last && item.data.lock()==slot.data)
            if(auto buffer=item.buffer.lock())return buffer;
    }
    auto buffer=process(slot,shift);
    {
        const std::lock_guard lock(guard);
        cache[cursor++%cache.size()]={slot.data,slot.first,slot.last,shift,buffer};
    }
    return buffer;
}
}
