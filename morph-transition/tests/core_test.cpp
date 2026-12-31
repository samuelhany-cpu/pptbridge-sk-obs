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
  require(key("!!plane|wide")=="plane","PowerPoint-style key");
  auto duplicate=match({{"a","","Plane","image_source"}},
                       {{"b","","Plane 2","image_source"}});
  require(duplicate.size()==1&&duplicate[0].b==0,"unique duplicate source matching");
  auto cameras=match({{"a","","Camera 1","camera"}},{{"b","","Camera 2","camera"}});
  require(cameras.size()==2&&cameras[0].b<0,"unrelated numbered cameras not matched");
  const auto two_copies=match({{"a","","Plane","image_source"}},
                             {{"b","","Plane 2","image_source"},{"c","","Plane 3","image_source"}});
  require(two_copies.size()==3&&two_copies[0].b<0,"ambiguous source copies not matched");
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
  Pose canvas{160,90,320,180,0,{}};
  require(covers_canvas(canvas,320,180),"full-canvas background");
  require(!covers_canvas(a,320,180),"ordinary object not background");
  Pose visible{100,80,40,20,0,{}};
  auto left=offscreen(visible,320,180,2);
  require(close(left.x,-22)&&close(left.y,80),"virtual offscreen start");
  require(close(interpolate(left,visible,.5f).x,39),"opaque entrance path");
  Pose right=offscreen(visible,320,180,3);
  require(close(right.x,342),"right exit path");
  Pose angled{160,90,40,20,90,{}};
  require(close(offscreen(angled,320,180,4).y,-22),"rotated extent outside canvas");
  require(close(offscreen(left,320,180,3).x,left.x),"explicit offscreen pose unchanged");
  Pose skewed{100,80,40,20,0,{},15};
  require(close(axes(skewed).yx,15),"affine shear");
  std::cout<<"Morph matching, curve, position, scale, shortest rotation, crop, z-order: PASS\n";
}
