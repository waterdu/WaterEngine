
#pragma once
#include "plate_projection.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace waterengine::rendering::plate {
struct PlateVertex { float x{},y{},z{},u{},v{}; };
struct Mesh {
    std::vector<PlateVertex> vertex;                 // clip reference camera, x right y up z negative
    std::vector<uint32_t> interior;                  // static genuine surface triangles only
    unsigned skipped{};
    uint32_t cols{},rows{},stride{};
};
constexpr uint32_t max_grid_columns=641,max_grid_rows=361;
constexpr uint64_t max_vertices=uint64_t(max_grid_columns)*max_grid_rows;
constexpr uint64_t max_indices=6ull*(max_grid_columns-1)*(max_grid_rows-1);
inline std::optional<Mesh> bake(Shot shot,std::span<const uint16_t> depth) {
    if(!extent_matches(shot,shot.width,shot.height,depth.size()))return {};
    std::vector<uint32_t> xs,ys;
    const auto one=[](std::vector<uint32_t>& v,uint32_t count,uint32_t delta) {
        for(uint32_t i=0;i<count-1;i+=delta)v.push_back(i);
        v.push_back(count-1);
    };
    const auto stride=std::max({1u,(shot.width+max_grid_columns-3)/(max_grid_columns-1),
                                  (shot.height+max_grid_rows-3)/(max_grid_rows-1)});
    one(xs,shot.width,stride);one(ys,shot.height,stride);
    const auto cols=uint32_t(xs.size()),rows=uint32_t(ys.size());
    if(uint64_t(cols)*rows>max_vertices||uint64_t(cols-1)*(rows-1)*6ull>max_indices)return {};
    Mesh mesh;
    mesh.cols=cols;mesh.rows=rows;mesh.stride=stride;
    mesh.vertex.reserve(size_t(cols)*rows);
    mesh.interior.reserve(size_t(cols-1)*(rows-1)*6);
    std::vector<float> depth_m;depth_m.reserve(size_t(cols)*rows);
    // Sample through pixel centres; exactly match the edge convention in plate_projection.
    const auto focal=lens_px(shot);
    const float w=float(shot.width),h=float(shot.height);
    for(auto y:ys)for(auto x:xs){
        const auto z=decode_z_m(depth[size_t(y)*shot.width+x],shot);
        const auto px=float(x)+.5f,py=float(y)+.5f;
        mesh.vertex.push_back({float((px-.5*w)*z/focal),float((.5*h-py)*z/focal),float(-z),px/w,py/h});
        depth_m.push_back(float(z));
    }
    const auto tri=[&](uint32_t a,uint32_t b,uint32_t c){
        const auto x=depth_m[a],y=depth_m[b],z=depth_m[c];
        if(can_connect(x,y)&&can_connect(y,z)&&can_connect(x,z)){
            mesh.interior.push_back(a);mesh.interior.push_back(b);mesh.interior.push_back(c);
        }else ++mesh.skipped;
    };
    const auto edge=[&](uint32_t i,uint32_t j){
        const auto a=depth_m[i],b=depth_m[j];
        if(!can_connect(a,b))return 1e9f;
        return std::abs(a-b);
    };
    for(uint32_t j=0;j+1<rows;++j)for(uint32_t i=0;i+1<cols;++i){
        const uint32_t a=j*cols+i,b=a+1,c=a+cols,d=c+1;
        // Choose the coherent diagonal, so an isolated invalid corner does not erase the other half.
        if(edge(a,d)<edge(b,c)){tri(a,c,d);tri(a,d,b);}
        else{tri(a,c,b);tri(b,c,d);}
    }
    if(mesh.interior.empty())return {};
    return mesh;
}
} // namespace waterengine::rendering::plate
