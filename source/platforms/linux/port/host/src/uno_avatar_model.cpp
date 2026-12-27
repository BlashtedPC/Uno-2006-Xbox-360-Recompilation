#include "uno_avatar_model.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace uno::avatar {
namespace {
using J=nlohmann::json;
using V=std::array<float,4>;
using M=std::array<float,16>;
using B=std::span<const uint8_t>;
void need(bool ok,const char* msg) { if(!ok) throw std::runtime_error(msg); }
uint32_t le(B b,size_t p,unsigned n=4) {
  need(p<=b.size()&&n<=b.size()-p,"Truncated GLB data");
  uint32_t v=0; for(unsigned i=0;i<n;++i)v|=uint32_t(b[p+i])<<(8*i);return v;
}
size_t u(const J& j,size_t limit) {
  need(j.is_number_unsigned() || j.is_number_integer(),"Expected GLB integer");
  if(!j.is_number_unsigned())need(j.get<int64_t>()>=0,"Negative GLB integer");
  auto x=j.get<uint64_t>(); need(x<=limit,"GLB integer exceeds limit");return size_t(x);
}
size_t prop(const J& j,const char* k,size_t limit,size_t fallback=0) {
  return j.contains(k)?u(j.at(k),limit):fallback;
}
const J& array(const J& j,const char* k,size_t cap) {
  static const J empty=J::array();
  if(!j.contains(k))return empty;
  const auto& a=j.at(k);need(a.is_array()&&a.size()<=cap,"Unsupported GLB array");return a;
}
size_t idx(const J& j,size_t n) { need(n>0,"Missing indexed GLB data");return u(j,n-1); }
float f(const J& j) {need(j.is_number(),"Expected GLB numeric scalar");float x=j.get<float>();need(std::isfinite(x)&&std::abs(x)<=10000,"Invalid GLB float");return x;}
float fl(B b,size_t p) {float x=std::bit_cast<float>(le(b,p));need(std::isfinite(x)&&std::abs(x)<=10000,"Invalid accessor float");return x;}
V vv(const J& j,unsigned n) {
  need(j.is_array()&&j.size()==n,"Invalid GLB vector");V v{};
  for(unsigned i=0;i<n;++i)v[i]=f(j[i]);return v;
}
M ident(){return {1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};}
V norm(V q) {
  float s=0;for(float x:q)s+=x*x;
  if(s<1e-10f)return {0,0,0,1};
  s=1/std::sqrt(s);for(auto& x:q)x*=s;return q;
}
M mul(const M& a,const M& b) {
  M m{};for(int c=0;c<4;++c)for(int r=0;r<4;++r)for(int k=0;k<4;++k)m[c*4+r]+=a[k*4+r]*b[c*4+k];return m;
}
V point(const M& m,V p) {
  V o{0,0,0,1};
  for(int r=0;r<3;++r)o[r]=m[r]*p[0]+m[4+r]*p[1]+m[8+r]*p[2]+m[12+r];return o;
}
M trs(V t,V q,V s) {
  q=norm(q);auto [x,y,z,w]=q;
  return {(1-2*(y*y+z*z))*s[0],2*(x*y+z*w)*s[0],2*(x*z-y*w)*s[0],0,
          2*(x*y-z*w)*s[1],(1-2*(x*x+z*z))*s[1],2*(y*z+x*w)*s[1],0,
          2*(x*z+y*w)*s[2],2*(y*z-x*w)*s[2],(1-2*(x*x+y*y))*s[2],0,t[0],t[1],t[2],1};
}
struct Access {
 B b;size_t count{}, stride{};unsigned n{},type{},width{};bool normalized{};
 float value(size_t i,unsigned k) const {
   size_t p=i*stride+k*width;
   if(type==5126)return fl(b,p);
   float r=float(le(b,p,width));
   return normalized?r/(width==1?255.f:65535.f):r;
 }
 V vec(size_t i) const {V v{};for(unsigned k=0;k<n&&k<4;++k)v[k]=value(i,k);return v;}
 uint32_t integer(size_t i,unsigned k=0) const {return le(b,i*stride+k*width,width);}
};
struct Vertex {V p{},uv{},c{1,1,1,1},w{};std::array<unsigned,4> joint{};};
struct Prim {std::vector<Vertex> v;std::vector<uint32_t> ix;int mat=-1;};
struct Mat {V color{1,1,1,1};int image=-1;float cutoff=0.5f;int alpha=0;};
struct Node {V t{},r{0,0,0,1},s{1,1,1,0};M matrix=ident();bool explicit_matrix=false;int parent=-1,mesh=-1,skin=-1;};
struct Skin {std::vector<size_t> joint;std::vector<M> inv;};
struct Track {size_t node;int channel;bool step;std::vector<float> t;std::vector<V> values;};
struct Clip {std::string name;float duration=0;std::vector<Track> tracks;};
V mix(V a,V b,float t,bool rotation) {
  if(rotation) {
    a=norm(a);b=norm(b);
    float d=0;for(int i=0;i<4;++i)d+=a[i]*b[i];
    if(d<0){for(auto& x:b)x=-x;d=-d;}
    if(d<0.9995f) {
      float theta=std::acos(std::clamp(d,0.f,1.f)),den=std::sin(theta);
      float left=std::sin((1-t)*theta)/den,right=std::sin(t*theta)/den;
      for(int i=0;i<4;++i)a[i]=left*a[i]+right*b[i];return norm(a);
    }
  }
  for(int i=0;i<4;++i)a[i]+=(b[i]-a[i])*t;
  return rotation?norm(a):a;
}
V pose(const Track& t,float seconds) {
  auto it=std::lower_bound(t.t.begin(),t.t.end(),seconds);
  if(it==t.t.begin())return t.values.front();if(it==t.t.end())return t.values.back();
  size_t i=size_t(it-t.t.begin());
  if(*it==seconds)return t.values[i];
  return t.step?t.values[i-1]:mix(t.values[i-1],t.values[i],(seconds-t.t[i-1])/(t.t[i]-t.t[i-1]),t.channel==1);
}
struct Surface {size_t node;const Prim* prim;std::vector<V> world;};
unsigned pngdim(B b,size_t p) {return (le(b,p,1)<<24)|(le(b,p+1,1)<<16)|(le(b,p+2,1)<<8)|le(b,p+3,1);}
constexpr unsigned MaxVerts=130000,MaxIndices=180000;
}

struct Model::Data {
 std::vector<Image> images;std::vector<Mat> materials;std::vector<std::vector<Prim>> meshes;
 std::vector<Node> nodes;std::vector<size_t> ordered;std::vector<Skin> skins;std::vector<Clip> clips;
 std::vector<size_t> visible; V lo{},hi{};
 std::vector<Surface> Surfaces(int clip,float seconds) const {
   auto pose_nodes=nodes;
   if(clip>=0 && size_t(clip)<clips.size()) for(const auto& track:clips[size_t(clip)].tracks) {
      auto& x=pose_nodes[track.node];auto v=pose(track,seconds);
      if(track.channel==0)x.t=v;else if(track.channel==1)x.r=v;else x.s=v;
   }
   std::vector<M> world(nodes.size());
   for(size_t n:ordered) {
     const auto& x=pose_nodes[n];auto m=x.explicit_matrix?x.matrix:trs(x.t,x.r,x.s);
     world[n]=x.parent<0?m:mul(world[size_t(x.parent)],m);
   }
   std::vector<std::vector<M>> joint(skins.size());
   for(size_t i=0;i<skins.size();++i)for(size_t j=0;j<skins[i].joint.size();++j)
      joint[i].push_back(mul(world[skins[i].joint[j]],skins[i].inv[j]));
   std::vector<Surface> out;
   for(size_t n:visible) {
     const auto& no=nodes[n];if(no.mesh<0)continue;
     for(const auto& p:meshes[size_t(no.mesh)]) {
       Surface s{n,&p,{}};s.world.reserve(p.v.size());
       for(const auto& v:p.v) {
         V w{};float total=0;
         if(no.skin>=0)for(unsigned k=0;k<4;++k)if(v.w[k]>0) {
           auto x=point(joint[size_t(no.skin)][v.joint[k]],v.p);
           for(unsigned z=0;z<3;++z)w[z]+=x[z]*v.w[k];total+=v.w[k];
         }
         if(total>0){for(unsigned z=0;z<3;++z)w[z]/=total;}else w=point(world[n],v.p);
         s.world.push_back(w);
       }
       out.push_back(std::move(s));
     }
   }
   return out;
 }
};

std::shared_ptr<const Model> Model::Load(B bytes,const DecodePng& decoder,std::string* error) {
 try {
  need(bytes.size()>=28&&bytes.size()<=32*1024*1024,"GLB size unsupported");
  need(le(bytes,0)==0x46546c67&&le(bytes,4)==2&&le(bytes,8)==bytes.size(),"Not a glTF 2.0 binary");
  size_t js=le(bytes,12);need(le(bytes,16)==0x4e4f534a&&js<=4*1024*1024&&js%4==0&&js<=bytes.size()-28,"Invalid GLB JSON chunk");
  size_t pos=20+js;size_t bn=le(bytes,pos);
  need(le(bytes,pos+4)==0x004e4942&&bn%4==0&&bn==bytes.size()-pos-8,"Invalid GLB BIN chunk");
  auto bin=bytes.subspan(pos+8,bn);
  auto json=J::parse(bytes.begin()+20,bytes.begin()+ptrdiff_t(pos),[](int depth,J::parse_event_t,J&) {
    need(depth<=48,"GLB JSON nested too deeply");return true;
  });
  need(json.at("asset").at("version")=="2.0"&&array(json,"extensionsRequired",24).empty(),"Unsupported glTF version/extensions");
  auto& buffers=array(json,"buffers",1);
  need(buffers.size()==1&&!buffers[0].contains("uri"),"Only one embedded GLB buffer supported");
  size_t used=u(buffers[0].at("byteLength"),bin.size());need(bin.size()-used<=3,"Invalid declared GLB buffer size");bin=bin.first(used);
  const auto& views=array(json,"bufferViews",12000);
  auto view=[&](const J& index) {
    const auto& j=views[idx(index,views.size())];need(u(j.at("buffer"),0)==0,"External GLB buffer");
    size_t p=prop(j,"byteOffset",bin.size()),n=u(j.at("byteLength"),bin.size());
    need(n<=bin.size()-p,"GLB buffer view outside BIN");return bin.subspan(p,n);
  };
  auto& access=array(json,"accessors",12000);
  auto acc=[&](const J& index,unsigned n,unsigned type,size_t cap) {
    const auto& a=access[idx(index,access.size())];
    need(!a.contains("sparse"),"Sparse GLB accessor not supported");
    const auto tag=a.at("type").get<std::string_view>();
    need(tag==(n==1?"SCALAR":n==2?"VEC2":n==3?"VEC3":n==4?"VEC4":"MAT4"),"Unexpected GLB accessor shape");
    auto t=u(a.at("componentType"),65535);
    need(type?t==type:(t==5121||t==5123||t==5125),"Unexpected GLB component type");
    unsigned w=t==5121?1:t==5123?2:4;
    const auto& vi=a.at("bufferView");auto v=view(vi);size_t p=prop(a,"byteOffset",v.size());
    size_t stride=prop(views[idx(vi,views.size())],"byteStride",252,n*w),c=u(a.at("count"),cap);
    need(c>0&&stride>=n*w&&stride%w==0&&p%w==0&&n*w<=v.size()-p&&(c-1)<=(v.size()-p-n*w)/stride,"GLB accessor outside view");
    bool normalized=a.value("normalized",false);need(!normalized||t!=5126,"Invalid normalized FLOAT");
    return Access{v.subspan(p),c,stride,n,unsigned(t),w,normalized};
  };
  auto d=std::make_shared<Data>();
  size_t image_pixels=0;
  for(auto& im:array(json,"images",40)) {
    need(!im.contains("uri")&&im.at("mimeType")=="image/png"&&decoder,"Only embedded PNG texture supported");
    auto png=view(im.at("bufferView"));
    const uint8_t magic[]={137,80,78,71,13,10,26,10};
    need(png.size()>=33&&png.size()<=8*1024*1024&&std::equal(std::begin(magic),std::end(magic),png.begin())&&
         le(png,8)==0x0d000000&&le(png,12)==0x52444849,"Invalid embedded PNG header");
    auto w=pngdim(png,16),h=pngdim(png,20);need(w&&h&&w<=2048&&h<=2048,"Unsupported PNG dimensions");
    image_pixels+=size_t(w)*h;need(image_pixels<=8*1024*1024,"GLB texture budget exceeded");
    auto image=decoder(png);
    need(w==image.width&&h==image.height&&image.rgba.size()==size_t(w)*h*4,"Embedded PNG decoding failed");
    d->images.push_back(std::move(image));
  }
  std::vector<size_t> tex;
  for(auto& t:array(json,"textures",48))tex.push_back(idx(t.at("source"),d->images.size()));
  for(auto& m:array(json,"materials",96)) {
    Mat mat;
    if(m.contains("pbrMetallicRoughness")){
      const auto& p=m.at("pbrMetallicRoughness");
      if(p.contains("baseColorFactor"))mat.color=vv(p.at("baseColorFactor"),4);
      if(p.contains("baseColorTexture")) {
         const auto& x=p.at("baseColorTexture");need(prop(x,"texCoord",0)==0,"Only TEXCOORD_0 supported");
         mat.image=int(tex[idx(x.at("index"),tex.size())]);
      }
    }
    auto mode=m.value("alphaMode",std::string("OPAQUE"));
    need(mode=="OPAQUE"||mode=="MASK"||mode=="BLEND","Unknown material alpha mode");
    mat.alpha=mode=="MASK"?1:mode=="BLEND"?2:0;
    if(m.contains("alphaCutoff"))mat.cutoff=std::clamp(f(m.at("alphaCutoff")),0.f,1.f);
    d->materials.push_back(mat);
  }
  size_t totalv=0,totali=0;
  for(auto& m:array(json,"meshes",96)) {
    std::vector<Prim> mesh;
    for(auto& p:array(m,"primitives",24)) {
      need(prop(p,"mode",4,4)==4&&!p.contains("targets"),"Only triangle primitives supported");
      const auto& a=p.at("attributes"); auto xyz=acc(a.at("POSITION"),3,5126,MaxVerts);
      totalv+=xyz.count;need(totalv<=MaxVerts,"GLB vertex budget exceeded");
      Prim prim;prim.v.resize(xyz.count);
      for(size_t i=0;i<xyz.count;++i)prim.v[i].p=xyz.vec(i);
      auto attr=[&](const char* key,unsigned n,unsigned type,auto assign) {
        if(!a.contains(key))return;
        auto z=acc(a.at(key),n,type,xyz.count);need(z.count==xyz.count,"GLB attribute count mismatch");
        for(size_t i=0;i<xyz.count;++i)assign(prim.v[i],z,i);
      };
      attr("NORMAL",3,5126,[](Vertex&,const Access& z,size_t i){(void)z.vec(i);});
      attr("TEXCOORD_0",2,5126,[](Vertex& v,const Access& z,size_t i){v.uv=z.vec(i);});
      attr("COLOR_0",4,5126,[](Vertex& v,const Access& z,size_t i){v.c=z.vec(i);});
      need(a.contains("JOINTS_0")==a.contains("WEIGHTS_0"),"Incomplete skin weights");
      attr("JOINTS_0",4,0,[](Vertex& v,const Access& z,size_t i){
        need(z.type!=5125&&!z.normalized,"Unsupported joint indices");
        for(unsigned k=0;k<4;++k)v.joint[k]=z.integer(i,k);
      });
      attr("WEIGHTS_0",4,5126,[](Vertex& v,const Access& z,size_t i){
        v.w=z.vec(i);for(float w:v.w)need(w>=0&&w<=1.001f,"Invalid skin weight");
      });
      auto xi=acc(p.at("indices"),1,0,MaxIndices);
      totali+=xi.count;need(totali<=MaxIndices&&xi.count%3==0&&!xi.normalized,"GLB index budget/shape invalid");
      prim.ix.reserve(xi.count);
      for(size_t i=0;i<xi.count;++i){auto k=xi.integer(i);need(k<prim.v.size(),"GLB triangle index out of range");prim.ix.push_back(k);}
      if(p.contains("material"))prim.mat=int(idx(p.at("material"),d->materials.size()));
      mesh.push_back(std::move(prim));
    }
    d->meshes.push_back(std::move(mesh));
  }
  const auto& nodes=array(json,"nodes",512);
  d->nodes.resize(nodes.size());
  for(size_t i=0;i<nodes.size();++i) {
    const auto& j=nodes[i];auto& n=d->nodes[i];
    if(j.contains("mesh"))n.mesh=int(idx(j.at("mesh"),d->meshes.size()));
    if(j.contains("skin"))n.skin=int(idx(j.at("skin"),array(json,"skins",16).size()));
    if(j.contains("translation"))n.t=vv(j.at("translation"),3);
    if(j.contains("rotation"))n.r=norm(vv(j.at("rotation"),4));
    if(j.contains("scale"))n.s=vv(j.at("scale"),3);
    if(j.contains("matrix")){
      const auto& m=j.at("matrix");need(m.is_array()&&m.size()==16,"Invalid node matrix");
      for(size_t k=0;k<16;++k)n.matrix[k]=f(m[k]);n.explicit_matrix=true;
    }
    for(auto& ch:array(j,"children",512)){
      auto k=idx(ch,nodes.size());need(d->nodes[k].parent<0&&k!=i,"Invalid GLB node parents");d->nodes[k].parent=int(i);
    }
  }
  std::vector<unsigned> color(nodes.size());
  auto visit=[&](auto&& self,size_t i,unsigned depth)->void {
    need(depth<=128&&color[i]!=1,"Cyclic or deep GLB node graph");
    if(color[i]==2)return;color[i]=1;int p=d->nodes[i].parent;
    if(p>=0)self(self,size_t(p),depth+1);color[i]=2;d->ordered.push_back(i);
  };
  for(size_t i=0;i<nodes.size();++i)visit(visit,i,0);
  const auto& scenes=array(json,"scenes",16);need(!scenes.empty(),"GLB scene missing");
  std::vector<bool> visible(nodes.size());
  for(auto& n:array(scenes[prop(json,"scene",scenes.size()-1)],"nodes",512)) {
    size_t k=idx(n,nodes.size());need(d->nodes[k].parent<0,"Scene node is not a root");visible[k]=true;
  }
  size_t visible_v=0,visible_i=0;
  for(size_t i:d->ordered){
    auto& n=d->nodes[i];if(n.parent>=0&&visible[size_t(n.parent)])visible[i]=true;
    if(!visible[i])continue;
    d->visible.push_back(i);
    if(n.mesh>=0)for(auto& p:d->meshes[size_t(n.mesh)]) {
      visible_v+=p.v.size();visible_i+=p.ix.size();
      need(visible_v<=MaxVerts&&visible_i<=MaxIndices,"GLB instance budget exceeded");
    }
  }
  for(auto& sn:array(json,"skins",16)){
    Skin sk;for(auto& j:array(sn,"joints",256))sk.joint.push_back(idx(j,nodes.size()));
    need(!sk.joint.empty(),"Empty GLB skin");
    sk.inv.resize(sk.joint.size(),ident());
    if(sn.contains("inverseBindMatrices")){
      auto inverse=acc(sn.at("inverseBindMatrices"),16,5126,sk.joint.size());
      need(inverse.count==sk.joint.size(),"Invalid inverse bind count");
      for(size_t j=0;j<inverse.count;++j)for(unsigned k=0;k<16;++k)sk.inv[j][k]=inverse.value(j,k);
    }
    d->skins.push_back(std::move(sk));
  }
  for(const auto& n:d->nodes)if(n.skin>=0&&n.mesh>=0)
    for(const auto& p:d->meshes[size_t(n.mesh)])for(const auto& v:p.v)for(unsigned k=0;k<4;++k)
      need(v.w[k]<=0||v.joint[k]<d->skins[size_t(n.skin)].joint.size(),"Skin joint index out of range");
  size_t samples=0;
  for(auto& an:array(json,"animations",32)){
    Clip c;c.name=an.value("name",std::string("Avatar reaction"));need(c.name.size()<=160,"GLB clip name too long");
    const auto& sa=array(an,"samplers",1536);
    std::vector<bool> seen(nodes.size()*3);
    for(auto& ch:array(an,"channels",1536)){
      const auto& tg=ch.at("target");size_t ni=idx(tg.at("node"),nodes.size());
      auto path=tg.at("path").get<std::string_view>();int channel=path=="translation"?0:path=="rotation"?1:path=="scale"?2:-1;
      need(channel>=0&&!d->nodes[ni].explicit_matrix,"Unsupported animation target");
      auto& sam=sa[idx(ch.at("sampler"),sa.size())];
      auto mode=sam.value("interpolation",std::string("LINEAR"));
      need(mode=="LINEAR"||mode=="STEP","Unsupported animation interpolation");
      need(!seen[ni*3+size_t(channel)],"Duplicate animation channel");seen[ni*3+size_t(channel)]=true;
      auto times=acc(sam.at("input"),1,5126,6000), vals=acc(sam.at("output"),channel==1?4:3,5126,times.count);
      samples+=times.count;need(vals.count==times.count&&samples<=600000,"Animation sample budget exceeded");
      Track track{ni,channel,mode=="STEP",{},{}};
      for(size_t i=0;i<times.count;++i){
        float t=times.value(i,0);need(t>=0&&t<=600&&(track.t.empty()||track.t.back()<t),"Invalid clip timestamps");
        track.t.push_back(t);track.values.push_back(vals.vec(i));c.duration=std::max(c.duration,t);
      }
      c.tracks.push_back(std::move(track));
    }
    if(!c.tracks.empty())d->clips.push_back(std::move(c));
  }
  need(visible_i>0,"No visible avatar mesh");
  d->lo.fill(std::numeric_limits<float>::infinity());d->hi.fill(-std::numeric_limits<float>::infinity());
  for(auto& s:d->Surfaces(-1,0))for(auto& p:s.world)for(unsigned k=0;k<3;++k){
    need(std::isfinite(p[k])&&std::abs(p[k])<=100000,"Invalid transformed avatar bound");
    d->lo[k]=std::min(d->lo[k],p[k]);d->hi[k]=std::max(d->hi[k],p[k]);
  }
  need(d->hi[0]-d->lo[0]>0.0001f&&d->hi[1]-d->lo[1]>0.0001f,"Degenerate avatar bounds");
  if(error)error->clear();
  return std::shared_ptr<const Model>(new Model(std::move(d)));
 } catch(const std::exception& e) {if(error)*error=e.what();return {};}
}

size_t Model::ClipCount() const{return data_->clips.size();}
std::string_view Model::ClipName(size_t i) const{return i<ClipCount()?std::string_view(data_->clips[i].name):std::string_view{};}
float Model::ClipDuration(size_t i) const{return i<ClipCount()?data_->clips[i].duration:0.f;}

Image Model::Render(unsigned size,int clip,float t) const {
 if(size<32||size>256||!std::isfinite(t))return {};
 const auto& d=*data_;
 const auto surfaces=d.Surfaces(clip,std::max(0.f,t));
 Image im{size,size,std::vector<uint8_t>(size_t(size)*size*4)};
 std::vector<float> depth(size_t(size)*size,-std::numeric_limits<float>::infinity());
 float w=d.hi[0]-d.lo[0],h=d.hi[1]-d.lo[1];
 const float view=std::max(w*0.92f,h*0.70f);
 const float scale=float(size)*0.86f/view;
 const float cx=(d.lo[0]+d.hi[0])*.5f,cy=d.lo[1]+h*.72f;
 const auto screen=[&](V p){p[0]=(p[0]-cx)*scale+size*.5f;p[1]=(cy-p[1])*scale+size*.5f;return p;};
 const auto edge=[](const V& a,const V& b,float x,float y){return (b[0]-a[0])*(y-a[1])-(b[1]-a[1])*(x-a[0]);};
 constexpr Mat untextured{};
 size_t pixel_budget=0;
 for(int transparent=0;transparent<2;++transparent)for(const auto& s:surfaces) {
   const auto& p=*s.prim;const auto& m=p.mat>=0?d.materials[size_t(p.mat)]:untextured;
   if((m.alpha==2)!=bool(transparent))continue;
   for(size_t i=0;i<p.ix.size();i+=3) {
     auto ia=p.ix[i],ib=p.ix[i+1],ic=p.ix[i+2];
     V a=screen(s.world[ia]),b=screen(s.world[ib]),c=screen(s.world[ic]);
     const float area=edge(a,b,c[0],c[1]);if(!std::isfinite(area)||std::abs(area)<.001f)continue;
     auto bound=[&](float v){return int(std::clamp(v,0.f,float(size)));};
     int x0=bound(std::floor(std::min({a[0],b[0],c[0]}))),x1=bound(std::ceil(std::max({a[0],b[0],c[0]})));
     int y0=bound(std::floor(std::min({a[1],b[1],c[1]}))),y1=bound(std::ceil(std::max({a[1],b[1],c[1]})));
     pixel_budget+=size_t(x1-x0)*size_t(y1-y0);if(pixel_budget>8'000'000)return {};
     V pa=s.world[ia],pb=s.world[ib],pc=s.world[ic];
     auto l=norm({(pb[1]-pa[1])*(pc[2]-pa[2])-(pb[2]-pa[2])*(pc[1]-pa[1]),
                  (pb[2]-pa[2])*(pc[0]-pa[0])-(pb[0]-pa[0])*(pc[2]-pa[2]),
                  (pb[0]-pa[0])*(pc[1]-pa[1])-(pb[1]-pa[1])*(pc[0]-pa[0]),0});
     float light=.73f+.27f*std::clamp(std::abs(l[0]*.27f+l[1]*.38f+l[2]*.88f),0.f,1.f);
     const Vertex &va=p.v[ia],&vb=p.v[ib],&vc=p.v[ic];
     for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x) {
       float fa=edge(b,c,x+.5f,y+.5f)/area,fb=edge(c,a,x+.5f,y+.5f)/area,fc=1-fa-fb;
       if(fa<0||fb<0||fc<0)continue;
       float z=a[2]*fa+b[2]*fb+c[2]*fc;size_t ix=size_t(y)*size+x;
       if(!std::isfinite(z)||z<=depth[ix])continue;
       V val=m.color;for(unsigned k=0;k<4;++k)val[k]*=va.c[k]*fa+vb.c[k]*fb+vc.c[k]*fc;
       if(m.image>=0){
         const auto& pic=d.images[size_t(m.image)];
         float u=va.uv[0]*fa+vb.uv[0]*fb+vc.uv[0]*fc,v=va.uv[1]*fa+vb.uv[1]*fb+vc.uv[1]*fc;
         u-=std::floor(u);v-=std::floor(v);
         unsigned tx=std::min(pic.width-1,unsigned(u*pic.width)),ty=std::min(pic.height-1,unsigned(v*pic.height));
         for(unsigned k=0;k<4;++k)val[k]*=pic.rgba[(size_t(ty)*pic.width+tx)*4+k]/255.f;
       }
       if(m.alpha==1&&val[3]<m.cutoff)continue;
       float alpha=m.alpha==2?std::clamp(val[3],0.f,1.f):1.f;
       if(alpha<=0.001f)continue;
       auto* dst=im.rgba.data()+ix*4;
       // Source-over with alpha exactly one is an opaque replacement.
       // Avoid reading the previous pixel or dividing by a combined alpha
       // of one. Keep the same rounding, color clamp and depth semantics.
       if(alpha==1.f) {
         for(unsigned k=0;k<3;++k)
           dst[k]=uint8_t(std::clamp(std::clamp(val[k]*light,0.f,1.f)*255.f,0.f,255.f)+.5f);
         dst[3]=255;
       } else {
         float previous=dst[3]/255.f,combined=alpha+previous*(1-alpha);
         for(unsigned k=0;k<3;++k){
           float v=(std::clamp(val[k]*light,0.f,1.f)*alpha+dst[k]/255.f*previous*(1-alpha))/combined;
           dst[k]=uint8_t(std::clamp(v*255.f,0.f,255.f)+.5f);
         }
         dst[3]=uint8_t(std::clamp(combined*255.f,0.f,255.f)+.5f);
       }
       depth[ix]=z;
     }
   }
 }
 return im;
}
}
