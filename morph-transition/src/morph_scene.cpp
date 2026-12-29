// SPDX-License-Identifier: GPL-2.0-or-later
// Original OBS scene transition: match scene objects, animate their geometry and
// composite their live source pixels. No PowerPoint or Move Transition dependency.
#include <obs-module.h>
#include <graphics/matrix4.h>
#include <graphics/vec4.h>
#include <util/bmem.h>
#include "morph_core.hpp"
#include <atomic>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

OBS_DECLARE_MODULE()
OBS_MODULE_AUTHOR("Samuel Hany / Morph Scene project")

namespace {
constexpr char id[] = "sam_morph_scene_transition";
constexpr uint64_t max_pixels = 64ull * 1024 * 1024;
constexpr char shader[] = R"EFFECT(
uniform float4x4 ViewProj;
uniform texture2d tex_a;
uniform texture2d tex_b;
uniform float4 crop_a;
uniform float4 crop_b;
uniform float weight_a;
uniform float weight_b;

sampler_state morph_sampler {
  Filter = Linear;
  AddressU = Clamp;
  AddressV = Clamp;
};
struct Vert {
  float2 uv : TEXCOORD0;
  float4 pos : POSITION;
};
Vert VS(Vert input) {
  Vert output;
  output.uv = input.uv;
  output.pos = mul(float4(input.pos.xyz, 1.0), ViewProj);
  return output;
}
float4 PS(Vert input) : TARGET {
  float2 a_uv = crop_a.xy + input.uv * crop_a.zw;
  float2 b_uv = crop_b.xy + input.uv * crop_b.zw;
  return tex_a.Sample(morph_sampler, a_uv) * weight_a +
         tex_b.Sample(morph_sampler, b_uv) * weight_b;
}
technique MorphDraw {
  pass {
    vertex_shader = VS(input);
    pixel_shader = PS(input);
  }
}
)EFFECT";

struct Layer {
  obs_source_t *source = nullptr; // owned by SceneSnapshot
  morph::Identity identity;
  morph::Pose pose;
  uint32_t width=0,height=0;
};
struct SceneSnapshot {
  std::vector<Layer> layers;
  bool supported = true;
  ~SceneSnapshot() { for(auto &l:layers) obs_source_release(l.source); }
};
struct SourceRelease { void operator()(obs_source_t *s) const { if(s) obs_source_release(s); } };
using SourceRef = std::unique_ptr<obs_source_t,SourceRelease>;

struct Transition {
  obs_source_t *source = nullptr;
  gs_effect_t *effect = nullptr;
  gs_eparam_t *a=nullptr,*b=nullptr,*crop_a=nullptr,*crop_b=nullptr,*wa=nullptr,*wb=nullptr;
  std::atomic<int> curve{0};
  std::atomic<bool> zoom{true};
  std::atomic<bool> explicit_pairs{true};
  std::unordered_map<obs_source_t*,gs_texrender_t*> cache;
  gs_texrender_t *order_a=nullptr,*order_b=nullptr;
  bool announced_fallback = false;
  void clear() {
    for(auto &entry:cache) gs_texrender_destroy(entry.second);
    cache.clear();
    if(order_a) gs_texrender_destroy(order_a);
    if(order_b) gs_texrender_destroy(order_b);
    order_a=order_b=nullptr;
  }
};

const char *get_name(void *) { return "Morph Scene"; }
void defaults(obs_data_t *d) {
  obs_data_set_default_int(d,"curve",0);
  obs_data_set_default_bool(d,"zoom_unmatched",true);
  obs_data_set_default_bool(d,"explicit_pairs",true);
}
obs_properties_t *properties(void *) {
  auto *p=obs_properties_create();
  auto *curve=obs_properties_add_list(p,"curve","Motion curve",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
  obs_property_list_add_int(curve,"Morph (smooth start and stop)",0);
  obs_property_list_add_int(curve,"Linear",1);
  obs_property_list_add_int(curve,"Ease in / out",2);
  obs_properties_add_bool(p,"zoom_unmatched","Subtle zoom on entering and leaving objects");
  obs_properties_add_bool(p,"explicit_pairs","Pair different sources named Morph:key|label");
  return p;
}
void update(void *data,obs_data_t *settings) {
  auto *m=static_cast<Transition*>(data);
  m->curve.store(static_cast<int>(obs_data_get_int(settings,"curve")));
  m->zoom.store(obs_data_get_bool(settings,"zoom_unmatched"));
  m->explicit_pairs.store(obs_data_get_bool(settings,"explicit_pairs"));
}
void *create(obs_data_t *settings,obs_source_t *source) {
  auto m=std::make_unique<Transition>();
  m->source=source;
  obs_enter_graphics();
  char *error=nullptr;
  m->effect=gs_effect_create(shader,"morph-scene.effect",&error);
  if(!m->effect) blog(LOG_ERROR,"[Morph Scene] Shader compilation failed: %s",error?error:"unknown error");
  if(error) bfree(error);
  obs_leave_graphics();
  if(!m->effect) return nullptr;
  m->a=gs_effect_get_param_by_name(m->effect,"tex_a");
  m->b=gs_effect_get_param_by_name(m->effect,"tex_b");
  m->crop_a=gs_effect_get_param_by_name(m->effect,"crop_a");
  m->crop_b=gs_effect_get_param_by_name(m->effect,"crop_b");
  m->wa=gs_effect_get_param_by_name(m->effect,"weight_a");
  m->wb=gs_effect_get_param_by_name(m->effect,"weight_b");
  if(!m->a||!m->b||!m->crop_a||!m->crop_b||!m->wa||!m->wb) {
    obs_enter_graphics(); gs_effect_destroy(m->effect); obs_leave_graphics();
    return nullptr;
  }
  update(m.get(),settings);
  return m.release();
}
void destroy(void *data) {
  auto *m=static_cast<Transition*>(data);
  obs_enter_graphics();
  m->clear();
  if(m->effect) gs_effect_destroy(m->effect);
  obs_leave_graphics();
  delete m;
}

// OBS exposes the already calculated draw transform. Convert its transformed
// cropped rectangle into a center, signed size, angle, and normalized UV crop.
bool collect(obs_scene_t *,obs_sceneitem_t *item,void *context) {
  auto &snapshot=*static_cast<SceneSnapshot*>(context);
  if(!obs_sceneitem_visible(item)) return true;
  obs_source_t *source=obs_sceneitem_get_source(item);
  if(!source || !(obs_source_get_output_flags(source)&OBS_SOURCE_VIDEO)) return true;
  if(obs_sceneitem_get_blending_mode(item)!=OBS_BLEND_NORMAL ||
     obs_sceneitem_get_blending_method(item)!=OBS_BLEND_METHOD_DEFAULT ||
     obs_sceneitem_get_bounds_crop(item)) {
    snapshot.supported=false; return false;
  }
  const uint32_t width=obs_source_get_width(source),height=obs_source_get_height(source);
  if(!width||!height) { snapshot.supported=false; return false; }
  if(width>8192||height>8192) { snapshot.supported=false; return false; }
  if(snapshot.layers.size()>=96) { snapshot.supported=false; return false; }
  const enum gs_color_space s=GS_CS_SRGB;
  if(obs_source_get_color_space(source,1,&s)!=GS_CS_SRGB) {
    snapshot.supported=false; return false;
  }
  obs_sceneitem_force_update_transform(item);
  struct obs_sceneitem_crop crop{};
  obs_sceneitem_get_crop(item,&crop);
  const float cw=float(width)-float(crop.left)-float(crop.right);
  const float ch=float(height)-float(crop.top)-float(crop.bottom);
  if(cw<=0 || ch<=0 || crop.left<0 || crop.right<0 || crop.top<0 || crop.bottom<0) {
    snapshot.supported=false; return false;
  }
  struct matrix4 mat;
  obs_sceneitem_get_draw_transform(item,&mat);
  const float rot=obs_sceneitem_get_rot(item), radians=rot*morph::pi/180.0f;
  const float c=std::cos(radians),sine=std::sin(radians);
  morph::Pose pose;
  pose.x=mat.t.x+0.5f*(mat.x.x*cw+mat.y.x*ch);
  pose.y=mat.t.y+0.5f*(mat.x.y*cw+mat.y.y*ch);
  pose.w=(mat.x.x*c+mat.x.y*sine)*cw;
  pose.h=(-mat.y.x*sine+mat.y.y*c)*ch;
  pose.rotation=rot;
  pose.crop={float(crop.left)/width,float(crop.top)/height,cw/width,ch/height};
  if(!std::isfinite(pose.x)||!std::isfinite(pose.y)||!std::isfinite(pose.w)||
     !std::isfinite(pose.h)||!std::isfinite(rot)||std::abs(pose.w)>65536||std::abs(pose.h)>65536) {
    snapshot.supported=false; return false;
  }
  if(std::abs(pose.w)<0.01f||std::abs(pose.h)<0.01f) return true;
  const char *uuid=obs_source_get_uuid(source),*name=obs_source_get_name(source);
  snapshot.layers.push_back({obs_source_get_ref(source),{uuid?uuid:"",morph::key(name?name:"")},pose,width,height});
  if(!snapshot.layers.back().source) { snapshot.layers.pop_back(); snapshot.supported=false; return false; }
  return true;
}
void snapshot(obs_source_t *source,uint32_t cx,uint32_t cy,SceneSnapshot &out) {
  auto *scene=source?obs_scene_from_source(source):nullptr;
  if(!scene || obs_source_get_width(source)!=cx || obs_source_get_height(source)!=cy ||
     obs_source_filter_count(source)>0) { out.supported=false; return; }
  obs_scene_enum_items(scene,collect,&out);
}

// Capture each distinct, live source only once per frame. Texture allocations
// are reused during the transition and released after it completes.
bool capture(Transition &m,const Layer &l,std::unordered_set<obs_source_t*> &rendered,uint64_t &pixels) {
  if(!rendered.insert(l.source).second) return true;
  pixels+=uint64_t(l.width)*uint64_t(l.height);
  if(pixels>max_pixels) return false;
  auto &rt=m.cache[l.source];
  if(!rt) rt=gs_texrender_create(GS_RGBA,GS_ZS_NONE);
  if(!rt) return false;
  gs_texrender_reset(rt);
  if(!gs_texrender_begin_with_color_space(rt,l.width,l.height,GS_CS_SRGB)) return false;
  struct vec4 clear{}; vec4_zero(&clear);
  gs_clear(GS_CLEAR_COLOR,&clear,0,0);
  gs_ortho(0,float(l.width),0,float(l.height),-100,100);
  gs_matrix_push(); gs_matrix_identity();
  gs_blend_state_push(); gs_reset_blend_state();
  const bool prev=gs_set_linear_srgb(true);
  obs_source_video_render(l.source);
  gs_set_linear_srgb(prev);
  gs_blend_state_pop(); gs_matrix_pop();
  gs_texrender_end(rt);
  return gs_texrender_get_texture(rt)!=nullptr;
}
gs_texture_t *texture(Transition &m, const Layer *l) {
  if(!l) return nullptr;
  auto it=m.cache.find(l->source);
  return it==m.cache.end()?nullptr:gs_texrender_get_texture(it->second);
}

void draw(Transition &m,gs_texture_t *a,gs_texture_t *b,const morph::Crop &ca,
          const morph::Crop &cb,float wa,float wb,uint32_t width,uint32_t height) {
  if(!a&&!b) return;
  if(!a) { a=b; wa=0; }
  if(!b) { b=a; wb=0; }
  struct vec4 va,vb;
  vec4_set(&va,ca.x,ca.y,ca.w,ca.h); vec4_set(&vb,cb.x,cb.y,cb.w,cb.h);
  const bool srgb=gs_get_color_space()==GS_CS_SRGB;
  const bool original=gs_framebuffer_srgb_enabled();
  gs_enable_framebuffer_srgb(srgb);
  if(srgb) {
    gs_effect_set_texture_srgb(m.a,a); gs_effect_set_texture_srgb(m.b,b);
  } else {
    gs_effect_set_texture(m.a,a); gs_effect_set_texture(m.b,b);
  }
  gs_effect_set_vec4(m.crop_a,&va); gs_effect_set_vec4(m.crop_b,&vb);
  gs_effect_set_float(m.wa,wa); gs_effect_set_float(m.wb,wb);
  while(gs_effect_loop(m.effect,"MorphDraw")) gs_draw_sprite(nullptr,0,width,height);
  gs_enable_framebuffer_srgb(original);
}
void render_pair(Transition &m,const SceneSnapshot &sa,const SceneSnapshot &sb,morph::Pair p,float t) {
  const Layer *a=p.a>=0?&sa.layers[p.a]:nullptr,*b=p.b>=0?&sb.layers[p.b]:nullptr;
  const bool same=a&&b&&a->source==b->source;
  morph::Pose pose=a&&b?morph::interpolate(a->pose,b->pose,t):a?a->pose:b->pose;
  float wa=a?1.0f-t:0.0f,wb=b?t:0.0f;
  if(same) { wa=1; wb=0; }
  if(m.zoom.load()&&(!a||!b)) {
    const float scale=a?morph::lerp(1,0.90f,t):morph::lerp(0.90f,1,t);
    pose.w*=scale; pose.h*=scale;
  }
  if(std::abs(pose.w)<0.01f||std::abs(pose.h)<0.01f) return;
  morph::Crop ca=a?a->pose.crop:pose.crop,cb=b?b->pose.crop:pose.crop;
  if(same) ca=cb=pose.crop;
  // OBS's gs_matrix_* convenience functions prepend transforms. Construct the
  // local-to-scene matrix explicitly so translation isn't multiplied by scale.
  const float radians=pose.rotation*morph::pi/180.0f;
  const float c=std::cos(radians),s=std::sin(radians);
  struct matrix4 transform;
  vec4_set(&transform.x,pose.w*c,pose.w*s,0,0);
  vec4_set(&transform.y,-pose.h*s,pose.h*c,0,0);
  vec4_set(&transform.z,0,0,1,0);
  vec4_set(&transform.t,pose.x-0.5f*(transform.x.x+transform.y.x),
                       pose.y-0.5f*(transform.x.y+transform.y.y),0,1);
  gs_matrix_push();
  gs_matrix_mul(&transform);
  draw(m,texture(m,a),texture(m,b),ca,cb,wa,wb,1,1);
  gs_matrix_pop();
}
void render_order(Transition &m,const SceneSnapshot &a,const SceneSnapshot &b,
                  const std::vector<morph::Pair> &pairs,float t) {
  gs_blend_state_push();
  gs_blend_function(GS_BLEND_ONE,GS_BLEND_INVSRCALPHA);
  const bool old=gs_set_linear_srgb(true);
  for(auto p:pairs) render_pair(m,a,b,p,t);
  gs_set_linear_srgb(old); gs_blend_state_pop();
}
bool compose(Transition &m,gs_texrender_t *&rt,const SceneSnapshot &a,const SceneSnapshot &b,
             const std::vector<morph::Pair> &pairs,float t,uint32_t cx,uint32_t cy) {
  if(!rt) rt=gs_texrender_create(GS_RGBA,GS_ZS_NONE);
  if(!rt) return false;
  gs_texrender_reset(rt);
  if(!gs_texrender_begin_with_color_space(rt,cx,cy,GS_CS_SRGB)) return false;
  struct vec4 clear{}; vec4_zero(&clear);
  gs_clear(GS_CLEAR_COLOR,&clear,0,0); gs_ortho(0,float(cx),0,float(cy),-100,100);
  gs_matrix_push(); gs_matrix_identity();
  render_order(m,a,b,pairs,t);
  gs_matrix_pop(); gs_texrender_end(rt);
  return gs_texrender_get_texture(rt)!=nullptr;
}
void fade_callback(void *data,gs_texture_t *a,gs_texture_t *b,float raw,uint32_t w,uint32_t h) {
  auto &m=*static_cast<Transition*>(data);
  float t=morph::ease(raw,m.curve.load());
  draw(m,a,b,{},{},1-t,t,w,h);
}
void fallback(Transition &m,const char *reason) {
  m.clear();
  if(!m.announced_fallback) {
    blog(LOG_INFO,"[Morph Scene] Using whole-scene dissolve: %s",reason);
    m.announced_fallback=true;
  }
  const bool old=gs_set_linear_srgb(true);
  obs_transition_video_render2(m.source,fade_callback,nullptr);
  gs_set_linear_srgb(old);
}
void video_render(void *data,gs_effect_t *) {
  auto &m=*static_cast<Transition*>(data);
  const float raw=obs_transition_get_time(m.source);
  if(raw<=0 || raw>=1) {
    m.clear(); m.announced_fallback=false;
    // Let libobs finish its transition state and signal completion at the end.
    obs_transition_video_render_direct(m.source,raw>=1?OBS_TRANSITION_SOURCE_B:OBS_TRANSITION_SOURCE_A);
    return;
  }
  uint32_t cx=0,cy=0;
  obs_transition_get_size(m.source,&cx,&cy);
  // get_size may be zero when no explicit size override is set.
  if(!cx||!cy) { cx=obs_source_get_width(m.source); cy=obs_source_get_height(m.source); }
  if(!cx||!cy||cx>8192||cy>8192||gs_get_color_space()!=GS_CS_SRGB) { fallback(m,"non-SDR or unsupported canvas"); return; }
  SourceRef source_a(obs_transition_get_source(m.source,OBS_TRANSITION_SOURCE_A));
  SourceRef source_b(obs_transition_get_source(m.source,OBS_TRANSITION_SOURCE_B));
  SceneSnapshot a,b;
  snapshot(source_a.get(),cx,cy,a); snapshot(source_b.get(),cx,cy,b);
  if(!a.supported||!b.supported) { fallback(m,"unsupported scene composition"); return; }
  std::vector<morph::Identity> ai,bi;
  for(auto &l:a.layers) ai.push_back(l.identity);
  for(auto &l:b.layers) bi.push_back(l.identity);
  if(!m.explicit_pairs.load()) { for(auto &i:ai) i.pair_key.clear(); for(auto &i:bi) i.pair_key.clear(); }
  const auto pairs=morph::match(ai,bi);
  if(std::none_of(pairs.begin(),pairs.end(),[](auto p){ return p.a>=0&&p.b>=0; })) {
    fallback(m,"no matching scene objects"); return;
  }
  std::unordered_set<obs_source_t*> rendered;
  uint64_t pixels=0;
  for(auto &l:a.layers) if(!capture(m,l,rendered,pixels)) { fallback(m,"source texture budget or capture failure"); return; }
  for(auto &l:b.layers) if(!capture(m,l,rendered,pixels)) { fallback(m,"source texture budget or capture failure"); return; }
  for(auto it=m.cache.begin();it!=m.cache.end();) {
    if(!rendered.count(it->first)) { gs_texrender_destroy(it->second); it=m.cache.erase(it); }
    else ++it;
  }
  const float t=morph::ease(raw,m.curve.load());
  auto first=morph::order(pairs,a.layers.size(),b.layers.size(),0);
  auto last=morph::order(pairs,a.layers.size(),b.layers.size(),1);
  const bool same_order=std::equal(first.begin(),first.end(),last.begin(),last.end(),
    [](auto x,auto y){return x.a==y.a&&x.b==y.b;});
  if(same_order) {
    render_order(m,a,b,first,t);
    return;
  }
  // In a changed stacking order, crossfade two compositing orders instead of
  // abruptly swapping an overlapping object's z-order at the midpoint.
  if(pixels+2ull*cx*cy>max_pixels ||
     !compose(m,m.order_a,a,b,first,t,cx,cy) ||
     !compose(m,m.order_b,a,b,last,t,cx,cy)) { fallback(m,"layer-order texture budget or composition failure"); return; }
  gs_blend_state_push(); gs_blend_function(GS_BLEND_ONE,GS_BLEND_INVSRCALPHA);
  const bool old=gs_set_linear_srgb(true);
  draw(m,gs_texrender_get_texture(m.order_a),gs_texrender_get_texture(m.order_b),{},{},1-t,t,cx,cy);
  gs_set_linear_srgb(old); gs_blend_state_pop();
}
float mix_a(void *data,float t) { return 1-morph::ease(t,static_cast<Transition*>(data)->curve.load()); }
float mix_b(void *data,float t) { return morph::ease(t,static_cast<Transition*>(data)->curve.load()); }
bool audio_render(void *data,uint64_t *ts,struct obs_source_audio_mix *audio,uint32_t mixers,size_t channels,size_t rate) {
  auto *m=static_cast<Transition*>(data);
  return obs_transition_audio_render(m->source,ts,audio,mixers,channels,rate,mix_a,mix_b);
}
enum gs_color_space color_space(void *data,size_t,const enum gs_color_space *) {
  return obs_transition_video_get_color_space(static_cast<Transition*>(data)->source);
}
}

bool obs_module_load(void) {
  struct obs_source_info info{};
  info.id=id;
  info.type=OBS_SOURCE_TYPE_TRANSITION;
  info.get_name=get_name;
  info.create=create;
  info.destroy=destroy;
  info.update=update;
  info.get_properties=properties;
  info.get_defaults=defaults;
  info.video_render=video_render;
  info.audio_render=audio_render;
  info.video_get_color_space=color_space;
  obs_register_source(&info);
  blog(LOG_INFO,"[Morph Scene] Native scene transition loaded (0.1.0)");
  return true;
}

MODULE_EXPORT const char *obs_module_description(void) {
  return "Object-based morph transition between OBS scenes.";
}
