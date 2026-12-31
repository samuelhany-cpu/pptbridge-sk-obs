// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cctype>
#include <string>
#include <vector>

namespace morph {
constexpr float pi = 3.14159265358979323846f;
inline float clamp01(float t) { return std::clamp(t, 0.0f, 1.0f); }
inline float ease(float t, int style) {
  t = clamp01(t);
  if (style == 1) return t;
  if (style == 2) return t * t * (3.0f - 2.0f * t);
  // Smootherstep: continuous velocity and acceleration at both scene boundaries.
  return t * t * t * (t * (6.0f * t - 15.0f) + 10.0f);
}
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
struct Crop { float x = 0, y = 0, w = 1, h = 1; };
struct Pose { float x = 0, y = 0, w = 1, h = 1, rotation = 0; Crop crop; float shear = 0; };
inline Pose interpolate(const Pose &a, const Pose &b, float t) {
  return {lerp(a.x,b.x,t), lerp(a.y,b.y,t), lerp(a.w,b.w,t), lerp(a.h,b.h,t),
          a.rotation + std::remainder(b.rotation-a.rotation, 360.0f)*t,
          {lerp(a.crop.x,b.crop.x,t),lerp(a.crop.y,b.crop.y,t),
           lerp(a.crop.w,b.crop.w,t),lerp(a.crop.h,b.crop.h,t)},lerp(a.shear,b.shear,t)};
}
inline std::string key(const std::string &name) {
  // PowerPoint-style !!key and legacy Morph:key, optionally with |label.
  size_t start = name.rfind("!!",0)==0 ? 2 : name.rfind("Morph:",0)==0 ? 6 : 0;
  if(!start) return {};
  auto end = name.find('|',start);
  auto result = name.substr(start,end == std::string::npos ? end : end-start);
  const auto first = result.find_first_not_of(" \t");
  if (first == std::string::npos) return {};
  return result.substr(first,result.find_last_not_of(" \t")-first+1);
}
struct Identity { std::string uuid, pair_key, name={}, type={}; };
inline bool duplicate_name(const Identity &a,const Identity &b) {
  if(a.type.empty()||a.type!=b.type||a.name.empty()||b.name.empty()) return false;
  // Only base <-> numbered duplicate, not Camera 1 <-> Camera 2.
  auto copy_of=[](const std::string &copy,const std::string &base) {
    if(copy.size()<=base.size()+1||copy.compare(0,base.size(),base)!=0||copy[base.size()]!=' ') return false;
    auto tail=copy.substr(base.size()+1);
    if(tail.size()>2&&tail.front()=='('&&tail.back()==')') tail=tail.substr(1,tail.size()-2);
    return !tail.empty()&&std::all_of(tail.begin(),tail.end(),[](unsigned char c){return std::isdigit(c)!=0;});
  };
  return copy_of(a.name,b.name)||copy_of(b.name,a.name);
}
struct Pair { int a=-1,b=-1; };
inline std::vector<Pair> match(const std::vector<Identity> &a, const std::vector<Identity> &b,bool duplicates=true) {
  std::vector<Pair> out;
  std::vector<bool> used(b.size(),false);
  // Same OBS source wins, even when repeated or explicitly named.
  for (size_t i=0;i<a.size();++i) {
    int jmatch=-1;
    if (!a[i].uuid.empty()) for (size_t j=0;j<b.size();++j) {
      if (!used[j] && a[i].uuid==b[j].uuid) { jmatch=static_cast<int>(j); break; }
    }
    if(jmatch>=0) used[jmatch]=true;
    out.push_back({static_cast<int>(i),jmatch});
  }
  // Explicit keys must be unique on both sides. Ambiguous names remain independent.
  for(auto &p:out) {
    if(p.b>=0 || a[p.a].pair_key.empty()) continue;
    const auto &k=a[p.a].pair_key;
    const auto countA=std::count_if(a.begin(),a.end(),[&](const auto &x){return x.pair_key==k;});
    const auto countB=std::count_if(b.begin(),b.end(),[&](const auto &x){return x.pair_key==k;});
    if(countA!=1 || countB!=1) continue;
    for(size_t j=0;j<b.size();++j) if(!used[j] && b[j].pair_key==k) {
      p.b=static_cast<int>(j); used[j]=true; break;
    }
  }
  // Duplicate-source matching is deliberately conservative and one-to-one.
  if(duplicates) for(auto &p:out) {
    if(p.b>=0||!a[p.a].pair_key.empty()) continue;
    int candidate=-1,count=0;
    for(size_t j=0;j<b.size();++j) if(!used[j]&&b[j].pair_key.empty()&&duplicate_name(a[p.a],b[j])) {
      candidate=static_cast<int>(j); ++count;
    }
    if(count!=1) continue;
    int competing=0;
    for(const auto &q:out) if(q.b<0&&a[q.a].pair_key.empty()&&duplicate_name(a[q.a],b[candidate])) ++competing;
    if(competing==1) {p.b=candidate;used[candidate]=true;}
  }
  for(size_t j=0;j<b.size();++j) if(!used[j]) out.push_back({-1,static_cast<int>(j)});
  return out;
}
// World-space basis of a potentially sheared, rotated source quad.
struct Quad { float xx,xy,yx,yy; };
inline Quad axes(const Pose &p) {
  float r=p.rotation*pi/180.0f,c=std::cos(r),s=std::sin(r);
  return {p.w*c,p.w*s,p.shear*c-p.h*s,p.shear*s+p.h*c};
}
inline bool covers_canvas(const Pose &p,float w,float h) {
  const auto q=axes(p); const float det=q.xx*q.yy-q.xy*q.yx;
  if(std::abs(det)<0.001f) return false;
  for(float x:{0.0f,w}) for(float y:{0.0f,h}) {
    const float dx=x-p.x,dy=y-p.y;
    const float u=(dx*q.yy-dy*q.yx)/det,v=(dy*q.xx-dx*q.xy)/det;
    // Pixel rounding at a canvas boundary is normal.
    if(std::abs(u)>.501f||std::abs(v)>.501f) return false;
  }
  return true;
}
// Missing objects get a fully off-screen virtual pose. Actual off-canvas
// source poses remain untouched and use the same geometry tween as any pair.
inline Pose offscreen(Pose p,float w,float h,int direction=0) {
  const auto q=axes(p);
  const float rx=(std::abs(q.xx)+std::abs(q.yx))*0.5f;
  const float ry=(std::abs(q.xy)+std::abs(q.yy))*0.5f;
  float targets[4]={-rx-2,w+rx+2,-ry-2,h+ry+2};
  if(p.x+rx<=0||p.x-rx>=w||p.y+ry<=0||p.y-ry>=h) return p;
  const float travel[4]={std::abs(p.x-targets[0]),std::abs(p.x-targets[1]),
    std::abs(p.y-targets[2]),std::abs(p.y-targets[3])};
  // 0 nearest, 2 left, 3 right, 4 top, 5 bottom (1 = fade only).
  int side=direction>=2&&direction<=5 ? direction-2 :
    static_cast<int>(std::min_element(travel,travel+4)-travel);
  if(side<2) p.x=targets[side]; else p.y=targets[side];
  return p;
}
inline float rank(int i,size_t n) { return n>1 ? float(i)/float(n-1) : 0.0f; }
inline std::vector<Pair> order(std::vector<Pair> pairs,size_t na,size_t nb,float t) {
  auto z=[&](Pair p) {
    const float a = p.a>=0 ? rank(p.a,na) : rank(p.b,nb);
    const float b = p.b>=0 ? rank(p.b,nb) : rank(p.a,na);
    return lerp(a,b,t);
  };
  std::stable_sort(pairs.begin(),pairs.end(),[&](Pair a,Pair b){return z(a)<z(b);});
  return pairs;
}
}
