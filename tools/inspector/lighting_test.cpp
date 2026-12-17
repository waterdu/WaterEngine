#include "preview.hpp"
#include <algorithm>
#include <array>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <vector>

int wmain(int argc,wchar_t** argv) {
    if(argc!=3) return 2;
    try {
        inspector::Preview v;
        v.open(nullptr,argv[1]);
        if(!v.play("attack_GroundAttack04_inplace") || !v.seek(1)) return 3;
        const auto background=v.sampleFrame();
        if(background.size()!=400*400*4) return 4;
        auto getStats=[](const std::vector<unsigned char>& pixels) {
            std::vector<double> lum;
            for(size_t i=0;i<pixels.size();i+=4) {
                const auto bg=std::abs(int(pixels[i])-pixels[0])+std::abs(int(pixels[i+1])-pixels[1])+
                    std::abs(int(pixels[i+2])-pixels[2]);
                if(bg>18) lum.push_back(.2126*pixels[i]+.7152*pixels[i+1]+.0722*pixels[i+2]);
            }
            if(lum.size()<500) throw std::runtime_error("No usable model pixels.");
            std::sort(lum.begin(),lum.end());
            return std::array{double(lum.size()),lum[lum.size()/10],lum[lum.size()/2],lum[lum.size()*9/10]};
        };
        double darkest=255, brightest=0;
        for(int i=0;i<4;i++) {
            const auto pixels=i==0?background:v.sampleFrame();
            const auto st=getStats(pixels);
            std::cout << "yaw="<<(i*90+18)<<" foreground="<<st[0]<<" luma_p10="<<st[1]<<" luma_p50="<<st[2]<<" luma_p90="<<st[3]<<'\n';
            darkest=std::min(darkest,st[1]); brightest=std::max(brightest,st[2]);
            v.orbit(1.5707963f);
        }
        if(darkest<38 || brightest>210) throw std::runtime_error("Preview is too dark or too bright.");
        if(!v.play("attack_GroundAttack05_inplace") || !v.seek(500)) return 5;
        if(v.sampleFrame()==background) throw std::runtime_error("The alternate clip did not change the rendered pose.");
        if(!v.play("attack_GroundAttack04_inplace") || !v.seek(1)) return 6;
        const auto link=std::filesystem::path(argv[2]);
        if(!std::filesystem::is_regular_file(link)) return 7;
        std::cout << "INSPECTOR_LIGHTING_OK orientations=4 clip_switch=ok\n";
        return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
}