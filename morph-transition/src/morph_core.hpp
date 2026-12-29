// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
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
struct Pose { float x = 0, y = 0, w = 1, h = 1, rotation = 0; Crop crop; };
inline Pose interpolate(const Pose &a, const Pose &b, float t) {
  return {lerp(a.x,b.x,t), lerp(a.y,b.y,t), lerp(a.w,b.w,t), lerp(a.h,b.h,t),
          a.rotation + std::remainder(b.rotation-a.rotation, 360.0f)*t,
          {lerp(a.crop.x,b.crop.x,t),lerp(a.crop.y,b.crop.y,t),
           lerp(a.crop.w,b.crop.w,t),lerp(a.crop.h,b.crop.h,t)}};
}
inline std::string key(const std::string &name) {
  // Names such as Morph:camera|Wide and Morph:camera|Tight pair explicitly.
  constexpr const char *prefix = "Morph:";
  if (name.rfind(prefix,0) != 0) return {};
  auto end = name.find('|',6);
  auto result = name.substr(6,end == std::string::npos ? end : end-6);
  const auto first = result.find_first_not_of(" \t");
  if (first == std::string::npos) return {};
  return result.substr(first,result.find_last_not_of(" \t")-first+1);
}
struct Identity { std::string uuid, pair_key; };
struct Pair { int a=-1,b=-1; };
inline std::vector<Pair> match(const std::vector<Identity> &a, const std::vector<Identity> &b) {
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
  // Explicit keys must be unique on both sides. Ambiguous names fade safely.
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
  for(size_t j=0;j<b.size();++j) if(!used[j]) out.push_back({-1,static_cast<int>(j)});
  return out;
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
