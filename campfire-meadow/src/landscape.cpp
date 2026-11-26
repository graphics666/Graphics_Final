#include "landscape.h"
#include <array>
#include <random>
#include <cstdint>

namespace {
constexpr float pi=3.14159265f;
float smooth(float a,float b,float x) {
    float t=std::clamp((x-a)/(b-a),0.f,1.f); return t*t*(3.f-2.f*t);
}
float cell(int x,int z) {
    uint32_t h=uint32_t(x)*1597334677u+uint32_t(z)*3812015801u;
    h=(h^(h>>16))*2246822519u; return float(h^(h>>13))/4294967295.f;
}
float noise(float x,float z) {
    int i=int(floorf(x)),j=int(floorf(z)); float u=smooth(0,1,x-i),v=smooth(0,1,z-j);
    return (1-v)*((1-u)*cell(i,j)+u*cell(i+1,j))+v*((1-u)*cell(i,j+1)+u*cell(i+1,j+1));
}
float fbm(float x,float z) {
    return .54f*noise(x,z)+.27f*noise(x*2.1f+5,z*2.1f)+.13f*noise(x*4.3f,z*4.3f+3)+.06f*noise(x*8.8f,z*8.8f);
}
Vec3 surfaceNormal(float x,float z) {
    const float e=.28f;
    return Normalize({groundHeight(x-e,z)-groundHeight(x+e,z),2*e,groundHeight(x,z-e)-groundHeight(x,z+e)});
}
enum Material { Earth, Grass, Needles, Trunk, Stone, Firewood, EndGrain, Coal, GrassSeed };
struct Builder {
    std::vector<Vertex> v;
    std::mt19937 rng{9461};
    float random(float a=0,float b=1){return a+(b-a)*std::generate_canonical<float,24>(rng);}
    Vertex vert(Vec3 p,Vec3 n,int mat,float tint,float u=0,float w=0) {
        return {p,n,u,w,float(mat),tint};
    }
    void tri(Vertex a,Vertex b,Vertex c){v.push_back(a);v.push_back(b);v.push_back(c);}
    void terrain() {
        std::vector<float> axis{0};
        for(float x=0;x<235;) {
            x+=x<15?.45f:x<39?.85f:x<125?1.45f:2.35f; axis.push_back(x);
        }
        auto positive=axis;
        for(size_t i=1;i<positive.size();++i) axis.push_back(-positive[i]);
        std::sort(axis.begin(),axis.end());
        size_t n=axis.size();
        std::vector<Vertex> grid;
        grid.reserve(n*n);
        for(float z:axis) for(float x:axis)
            grid.push_back(vert({x,groundHeight(x,z),z},surfaceNormal(x,z),Earth,1,x,z));
        for(size_t i=0;i+1<n;i++) for(size_t j=0;j+1<n;j++) {
            size_t a=i*n+j;
            tri(grid[a],grid[a+n],grid[a+1]);tri(grid[a+1],grid[a+n],grid[a+n+1]);
        }
    }
    void log(Vec3 a,Vec3 b,float radius,float endRadius,int mat,int sides=12) {
        Vec3 axis=Normalize(b-a);
        Vec3 side=Normalize(Cross(axis, fabsf(axis.y)>.9f?Vec3{1,0,0}:Vec3{0,1,0}));
        Vec3 up=Cross(axis,side);
        float offset=random(), length=Length(b-a);
        for(int i=0;i<sides;i++) {
            float u=float(i)/sides,w=float(i+1)/sides;
            Vec3 n=side*cosf(u*2*pi)+up*sinf(u*2*pi),m=side*cosf(w*2*pi)+up*sinf(w*2*pi);
            Vertex p=vert(a+n*radius,n,mat,offset,u,0),q=vert(a+m*radius,m,mat,offset,w,0);
            Vertex r=vert(b+n*endRadius,n,mat,offset,u,length),s=vert(b+m*endRadius,m,mat,offset,w,length);
            tri(p,r,q);tri(q,r,s);
            if(mat==Firewood) {
                auto cap=[&](Vec3 center,Vec3 normal,Vertex f,Vertex g) {
                    tri(vert(center,normal,EndGrain,offset,.5f,.5f),
                        vert(f.position,normal,EndGrain,offset,.5f+.5f*cosf(u*2*pi),.5f+.5f*sinf(u*2*pi)),
                        vert(g.position,normal,EndGrain,offset,.5f+.5f*cosf(w*2*pi),.5f+.5f*sinf(w*2*pi)));
                };
                cap(a,axis*-1,p,q);cap(b,axis,r,s);
            }
        }
    }
    void rock(Vec3 p,Vec3 dim,int mat) {
        constexpr int rings=5,sides=9;
        std::array<Vertex,(rings+1)*sides> points;
        float spin=random(0,6.28f),tint=random();
        for(int j=0;j<=rings;j++) for(int i=0;i<sides;i++) {
            float theta=2*pi*i/sides+spin+.23f*(j%2), phi=pi*j/rings;
            Vec3 n{cosf(theta)*sinf(phi),cosf(phi),sinf(theta)*sinf(phi)};
            float bump=(j==0 || j==rings)?1.f:random(.82f,1.15f);
            Vec3 off{n.x*dim.x*bump,n.y*dim.y*bump,n.z*dim.z*bump};
            points[j*sides+i]=vert(p+off,Normalize({n.x/dim.x,n.y/dim.y,n.z/dim.z}),mat,tint);
        }
        for(int j=0;j<rings;j++) for(int i=0;i<sides;i++) {
            int k=(i+1)%sides,a=j*sides;
            tri(points[a+i],points[a+sides+i],points[a+k]);tri(points[a+k],points[a+sides+i],points[a+sides+k]);
        }
    }
    void hearth() {
        for(int i=0;i<39;i++) {
            float a=random(0,2*pi),r=sqrtf(random())*.87f,s=random(.055f,.17f);
            rock({r*cosf(a),.065f,r*sinf(a)},{s*1.4f,s*.7f,s},Coal);
        }
        for(int i=0;i<7;i++) {
            float a=2*pi*i/7+.28f,r=random(.81f,1.0f);
            Vec3 base{cosf(a)*r,.15f,sinf(a)*r};
            Vec3 top{cosf(a+2.05f)*.25f,random(.68f,.99f),sinf(a+2.05f)*.25f};
            log(base,top,random(.13f,.18f),random(.085f,.13f),Firewood,15);
        }
        log({-.85f,.16f,-.46f},{.64f,.23f,-.24f},.125f,.16f,Firewood);
        for(int i=0;i<220;i++) {
            float x=random(-15,15),z=random(-15,15),r=sqrtf(x*x+z*z);
            if(r<1.45f) continue;
            float s=random(.035f,.17f); if(i%32==0)s*=2.5f;
            rock({x,groundHeight(x,z)+s*.12f,z},{s*1.4f,s*.6f,s},Stone);
        }
    }
    void meadow() {
        for(int i=0;i<21000;i++) {
            float a=random(0,2*pi),r=1.25f+powf(random(),.72f)*26;
            float x=r*cosf(a),z=r*sinf(a);
            float cover=fbm(x*.48f,z*.48f);
            if(random()>.28f+.83f*cover || (r<2.3f && random()>smooth(1.25f,2.3f,r)))continue;
            float baseH=random(.075f,.25f)*(.60f+.86f*cover), tint=random();
            for(int j=0;j<7;j++) {
                float angle=random(0,2*pi), cs=cosf(angle),sn=sinf(angle);
                float reach=random(.015f,.115f),h=baseH*random(.58f,1.55f),w=random(.006f,.015f);
                float bx=x+cs*reach,bz=z+sn*reach;
                Vec3 root{bx,groundHeight(bx,bz)-.023f,bz};
                Vec3 side{sn*w,0,-cs*w}, lean{cs*h*.65f+.028f,0,sn*h*.65f};
                Vec3 mid=root+Vec3{0,h*.62f,0}+lean*.25f, tip=root+Vec3{0,h,0}+lean;
                Vec3 normal=Normalize({-cs*.55f,.72f,-sn*.55f});
                auto blade=[&](Vec3 p,float height){return vert(p,normal,Grass,tint,0,height);};
                auto l=blade(root-side,0), rr=blade(root+side,0),m=blade(mid-side*.54f,.62f),n=blade(mid+side*.54f,.62f);
                tri(l,rr,m);tri(rr,n,m);tri(m,n,blade(tip,1));
                if(j==0 && tint>.86f) {
                    Vec3 head=tip+Vec3{.012f,.055f,.004f};
                    tri(vert(tip-side*.55f,normal,GrassSeed,tint),vert(tip+side*.55f,normal,GrassSeed,tint),vert(head,normal,GrassSeed,tint));
                }
            }
        }
    }
    void pine(float x,float z,float h) {
        Vec3 base{x,groundHeight(x,z)-.15f,z};
        const float hue=random(.12f,.93f),wid=h*random(.12f,.19f);
        log(base,base+Vec3{0,h*.98f,0},h*.016f,h*.002f,Trunk,6);
        // Sloped fans form individual drooping branches, with light gaps between whorls.
        int whorls=h>5?14:10;
        for(int j=0;j<whorls;j++) {
            float f=float(j)/whorls, level=.12f+.85f*f;
            float radius=wid*powf(1.f-f,.83f)*(.68f+.32f*smooth(0,.24f,f));
            int count=int(8-3*f);float rotation=random(0,2*pi);
            for(int k=0;k<count;k++) {
                float a=rotation+2*pi*k/count+random(-.18f,.18f);
                Vec3 dir{cosf(a),0,sinf(a)}, side{-dir.z,0,dir.x};
                float len=radius*random(.76f,1.25f), spread=len*random(.37f,.59f);
                Vec3 root=base+Vec3{0,h*(level+.068f),0},mid=root+dir*(len*.45f)-Vec3{0,h*.055f,0};
                Vec3 tip=root+dir*len-Vec3{0,h*random(.085f,.13f),0};
                Vec3 norm=Normalize(dir*.55f+Vec3{0,.8f,0});
                auto leaf=[&](Vec3 p,float u,float v){return vert(p,norm,Needles,hue,u,v);};
                auto l=leaf(root-side*spread*.72f,0,0),r=leaf(root+side*spread*.72f,1,0);
                auto m=leaf(mid-side*spread,0,.47f),n=leaf(mid+side*spread,1,.47f);
                auto tl=leaf(tip-side*spread*.72f,0,1),tr=leaf(tip+side*spread*.72f,1,1);
                tri(l,r,m);tri(r,n,m);tri(m,n,tl);tri(n,tr,tl);
            }
        }
    }
    void forest() {
        for(int i=0;i<2300;i++) {
            float x=random(-97,97),z=random(-97,97),r=hypotf(x,z);
            if(r<15 || r>110 || groundHeight(x,z)>17 || (r<33 && fabsf(x)<8.5f && z>0)) continue;
            if(noise(x*.060f,z*.060f)<.32f)continue;
            pine(x,z,random(2.0f,6.6f)*(.72f+.53f*noise(x*.13f,z*.13f)));
        }
        pine(-10.2f,12.3f,7.4f);pine(-11.6f,13.7f,5.5f);pine(11.2f,16.5f,7.8f);
    }
};
}

float groundHeight(float x,float z) {
    float r=hypotf(x,z);
    float ground=(fbm(x*.11f,z*.11f)-.48f)*.68f*smooth(1.4f,8.f,r);
    float angle=atan2f(x,z);
    float dist=r+19.f*(fbm(x*.033f,z*.033f)-.5f);
    float a=93+12*sinf(3*angle+.6f)+7*cosf(6*angle);
    float b=153+18*cosf(3*angle+.3f);
    float ridge=std::max(0.f,1.f-fabsf(dist-a)/40.f);
    float far=std::max(0.f,1.f-fabsf(dist-b)/53.f);
    float crest=fbm(x*.047f+3,z*.047f);
    float ridges=1.f-fabsf(2.f*noise(x*.060f+2,z*.068f)-1.f);
    float hills=smooth(12,45,r)*(3.8f*fbm(x*.046f,z*.046f)+1.1f*sinf(x*.071f));
    float gullies=1.f-fabsf(2.f*noise(x*.114f+z*.034f,z*.072f)-1.f);
    float mountain=ridge*(4+17*crest+5*sinf(angle*9)+8*ridges+3*gullies)+far*(14+31*crest+8*cosf(angle*12)+11*ridges+4*gullies);
    // Overlapping sharp summits break up the more eroded ridge in the foreground.
    auto summit=[&](float cx,float cz,float height,float sx,float sz) {
        float dx=(x-cx)/sx,dz=(z-cz)/sz;
        float shoulder=std::max(fabsf(dx+.36f*dz),fabsf(dz-.16f*dx));
        float crestLine=std::max(0.f,1.f-shoulder);
        return crestLine*(height+5.8f*ridges+3.4f*gullies);
    };
    mountain=std::max(mountain,summit(-49,119,41,49,34));
    mountain=std::max(mountain,summit(-29,125,34,34,33));
    mountain=std::max(mountain,summit(73,132,40,48,37));
    return ground+hills+mountain;
}

std::vector<Vertex> makeLandscape(size_t& shadowVertices) {
    Builder b;b.v.reserve(2700000);
    b.terrain();b.hearth();shadowVertices=b.v.size();
    b.meadow();b.forest();return std::move(b.v);
}
