// SPDX-License-Identifier: GPL-2.0-or-later
#include "morph_core.hpp"
#include <cstdlib>
#include <iostream>
void require(bool v,const char *message) {
  if(!v) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
bool close(float a,float b){return std::abs(a-b)<0.001f;}
int main(){
  using namespace morph;
  require(key("Morph:camera|A")=="camera","explicit key");
  require(key("Morph: camera | B")=="camera","trim key");
  require(key("Camera").empty(),"ordinary names are not keys");
  require(key("Morph:  |B").empty(),"empty key");
  const auto pairs=match({{"camera",""},{"old","logo"},{"gone",""}},{{"new","logo"},{"camera",""},{"incoming",""}});
  require(pairs.size()==4&&pairs[0].a==0&&pairs[0].b==1&&pairs[1].b==0&&pairs[2].b==-1&&pairs[3].a==-1&&pairs[3].b==2,"exact identity, explicit pair, outgoing, incoming");
  const auto ambiguous=match({{"1","dup"},{"2","dup"}},{{"3","dup"}});
  require(ambiguous.size()==3&&ambiguous[0].b<0&&ambiguous[1].b<0,"ambiguous key must not pair");
  const auto repeated=match({{"same",""},{"same",""}},{{"same",""},{"same",""}});
  require(repeated[0].b==0&&repeated[1].b==1,"repeated sources pair one-to-one");
  require(close(ease(0,0),0)&&close(ease(.5f,0),.5f)&&close(ease(1,0),1),"curve endpoints");
  require(ease(.1f,0)<.1f&&ease(.9f,0)>.9f,"smooth curve");
  Pose a{20,40,80,40,350,{0,0,1,1}},b{220,100,160,80,10,{.2f,.1f,.6f,.8f}};
  auto mid=interpolate(a,b,.5f);
  require(close(mid.x,120)&&close(mid.y,70)&&close(mid.w,120)&&close(mid.h,60),"center/size");
  require(close(mid.rotation,360),"shortest angle");
  require(close(mid.crop.x,.1f)&&close(mid.crop.w,.8f),"crop");
  auto orderA=order(pairs,3,3,0),orderB=order(pairs,3,3,1);
  require(orderA.front().a==0&&orderB.front().b==0,"z-order endpoints");
  std::cout<<"Morph matching, curve, position, scale, shortest rotation, crop, z-order: PASS\n";
}
