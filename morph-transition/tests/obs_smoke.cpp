// SPDX-License-Identifier: GPL-2.0-or-later
#include <obs.h>
#include <graphics/vec2.h>
#include <graphics/vec4.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <filesystem>
namespace fs=std::filesystem;
namespace {
constexpr uint32_t W=320,H=180;
struct Solid { uint32_t w,h; float r,g,b; };
const char *name(void*){return "Morph test solid";}
void *create(obs_data_t *d,obs_source_t*) {
  return new Solid{uint32_t(obs_data_get_int(d,"w")),uint32_t(obs_data_get_int(d,"h")),
    float(obs_data_get_double(d,"r")),float(obs_data_get_double(d,"g")),float(obs_data_get_double(d,"b"))};
}
void destroy(void *d){delete static_cast<Solid*>(d);}
uint32_t width(void *d){return static_cast<Solid*>(d)->w;}
uint32_t height(void *d){return static_cast<Solid*>(d)->h;}
void render(void *d,gs_effect_t*) {
  auto &s=*static_cast<Solid*>(d);
  auto *effect=obs_get_base_effect(OBS_EFFECT_SOLID);
  struct vec4 color; vec4_set(&color,s.r,s.g,s.b,1);
  gs_effect_set_vec4(gs_effect_get_param_by_name(effect,"color"),&color);
  while(gs_effect_loop(effect,"Solid")) gs_draw_sprite(nullptr,0,s.w,s.h);
}
obs_source_t *solid(const char *n,uint32_t w,uint32_t h,float r,float g,float b) {
  obs_data_t *d=obs_data_create();
  obs_data_set_int(d,"w",w); obs_data_set_int(d,"h",h);
  obs_data_set_double(d,"r",r); obs_data_set_double(d,"g",g); obs_data_set_double(d,"b",b);
  auto *s=obs_source_create("morph_qa_solid",n,d,nullptr); obs_data_release(d); return s;
}
void item(obs_scene_t *scene,obs_source_t *s,float x,float y,float scale=1) {
  auto *i=obs_scene_add(scene,s);
  struct vec2 pos,sz; vec2_set(&pos,x,y); vec2_set(&sz,scale,scale);
  obs_sceneitem_set_alignment(i,OBS_ALIGN_LEFT|OBS_ALIGN_TOP);
  obs_sceneitem_set_pos(i,&pos); obs_sceneitem_set_scale(i,&sz);
}
struct Pixel { unsigned r,g,b,a; };
std::vector<uint8_t> frame(obs_source_t *transition) {
  obs_enter_graphics();
  auto *rt=gs_texrender_create(GS_RGBA,GS_ZS_NONE);
  auto *stage=gs_stagesurface_create(W,H,GS_RGBA);
  std::vector<uint8_t> image;
  if(rt&&stage&&gs_texrender_begin_with_color_space(rt,W,H,GS_CS_SRGB)) {
    struct vec4 clear{}; vec4_zero(&clear);
    gs_clear(GS_CLEAR_COLOR,&clear,0,0);
    gs_ortho(0,float(W),0,float(H),-100,100);
    gs_matrix_push(); gs_matrix_identity();
    obs_source_video_render(transition);
    gs_matrix_pop(); gs_texrender_end(rt);
    auto *tex=gs_texrender_get_texture(rt);
    if(tex) {
      gs_stage_texture(stage,tex);
      uint8_t *bytes=nullptr; uint32_t pitch=0;
      if(gs_stagesurface_map(stage,&bytes,&pitch)) {
        image.resize(W*H*4);
        for(uint32_t y=0;y<H;++y) std::copy_n(bytes+y*pitch,W*4,image.data()+y*W*4);
        gs_stagesurface_unmap(stage);
      }
    }
  }
  if(stage) gs_stagesurface_destroy(stage);
  if(rt) gs_texrender_destroy(rt);
  obs_leave_graphics();
  return image;
}
Pixel pixel(const std::vector<uint8_t>& image,uint32_t x,uint32_t y) {
  if(image.size()!=W*H*4) return {0,0,0,0};
  auto *p=image.data()+4*(y*W+x); return {p[0],p[1],p[2],p[3]};
}
bool red(Pixel p){return p.r>180&&p.g<40&&p.b<40;}
bool black(Pixel p){return p.r<40&&p.g<40&&p.b<40&&p.a>180;}
bool purple(Pixel p){return p.r>90&&p.b>90&&p.g<40&&p.a>180;}
void report(const char *n,Pixel p){std::printf("%s RGBA %u %u %u %u\n",n,p.r,p.g,p.b,p.a);}
void wait(){std::this_thread::sleep_for(std::chrono::milliseconds(220));}
std::string utf8(const fs::path &p){return p.u8string();}
bool run(const char *dll,const char *data) {
  struct obs_video_info vi{};
  vi.graphics_module="libobs-d3d11"; vi.fps_num=30;vi.fps_den=1;
  vi.base_width=W;vi.base_height=H;vi.output_width=W;vi.output_height=H;
  vi.output_format=VIDEO_FORMAT_NV12;vi.colorspace=VIDEO_CS_709;vi.range=VIDEO_RANGE_PARTIAL;
  vi.gpu_conversion=true;vi.scale_type=OBS_SCALE_BILINEAR;
  if(obs_reset_video(&vi)!=OBS_VIDEO_SUCCESS){std::fprintf(stderr,"OBS graphics init failed\n");return false;}
  struct obs_audio_info audio{48000,SPEAKERS_STEREO};
  if(!obs_reset_audio(&audio)){std::fprintf(stderr,"OBS audio init failed\n");return false;}
  obs_module_t *module=nullptr;
  int rc=obs_open_module(&module,dll,data);
  if(rc!=MODULE_SUCCESS||!obs_init_module(module)){std::fprintf(stderr,"module load failed %d\n",rc);return false;}
  const char *kind=nullptr;bool registered=false;
  for(size_t i=0;obs_enum_transition_types(i,&kind);++i) if(std::string(kind)=="sam_morph_scene_transition") registered=true;
  if(!registered){std::fprintf(stderr,"Morph transition not registered\n");return false;}
  struct obs_source_info info{};
  info.id="morph_qa_solid";info.type=OBS_SOURCE_TYPE_INPUT;
  info.output_flags=OBS_SOURCE_VIDEO|OBS_SOURCE_CUSTOM_DRAW;
  info.get_name=name;info.create=create;info.destroy=destroy;info.get_width=width;info.get_height=height;info.video_render=render;
  obs_register_source(&info);
  auto *background=solid("Shared background",W,H,0,0,0);
  auto *square=solid("Shared red square",40,40,1,0,0);
  auto *old=solid("Morph:badge|Red",20,20,1,0,0);
  auto *next=solid("Morph:badge|Blue",20,20,0,0,1);
  auto *a=obs_scene_create("Morph QA A"),*b=obs_scene_create("Morph QA B");
  auto *transition=obs_source_create_private("sam_morph_scene_transition","Morph Scene",nullptr);
  if(!background||!square||!old||!next||!a||!b||!transition) {
    std::fprintf(stderr,"test source or transition creation failed\n");return false;
  }
  item(a,background,0,0); item(b,background,0,0);
  item(a,square,20,60); item(b,square,220,50,2);
  item(a,old,60,10); item(b,next,180,10);
  obs_transition_set_size(transition,W,H);
  obs_transition_set(transition,obs_scene_get_source(a));
  obs_set_output_source(0,transition); wait();
  auto before=frame(transition);
  bool started=obs_transition_start(transition,OBS_TRANSITION_MODE_MANUAL,1000,obs_scene_get_source(b));
  obs_transition_set_manual_torque(transition,0,0); obs_transition_set_manual_time(transition,.5f);wait();
  const float progress=obs_transition_get_time(transition);
  auto middle=frame(transition);
  obs_transition_set_manual_time(transition,1);wait();
  auto after=frame(transition);
  auto pa=pixel(before,40,80),pm=pixel(middle,150,85),pb=pixel(after,260,90);
  auto phantomA=pixel(middle,40,80),phantomB=pixel(middle,260,90),badge=pixel(middle,130,20);
  report("first scene red",pa);report("midpoint moved red",pm);report("last scene red",pb);
  report("old position at midpoint",phantomA);report("new position at midpoint",phantomB);report("paired distinct-source midpoint",badge);
  std::printf("Manual transition progress %.3f\n",progress);
  bool ok=started&&progress>.45f&&progress<.55f&&red(pa)&&red(pm)&&red(pb)&&black(phantomA)&&black(phantomB)&&purple(badge)&&red(pixel(middle,174,85))&&black(pixel(middle,184,85));
  std::printf("Native GPU Morph: registration, endpoints, interpolated movement and size, paired-source blend: %s\n",ok?"PASS":"FAIL");
  obs_set_output_source(0,nullptr);
  obs_transition_clear(transition);
  obs_source_release(transition); wait();
  obs_source_remove(obs_scene_get_source(a)); obs_source_remove(obs_scene_get_source(b));
  obs_scene_release(a);obs_scene_release(b);wait();
  for(auto *s:{background,square,old,next}) {obs_source_remove(s);obs_source_release(s);}
  wait();return ok;
}
}
int wmain(int argc,wchar_t **argv) {
  if(argc!=3){std::fprintf(stderr,"usage: morph-obs-smoke dll data-dir\n");return 2;}
  if(!obs_startup("en-US",nullptr,nullptr)) return 2;
  auto dll=utf8(fs::path(argv[1])),data=utf8(fs::path(argv[2]));
  bool ok=run(dll.c_str(),data.c_str());
  obs_shutdown();return ok?0:1;
}
