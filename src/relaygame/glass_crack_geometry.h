#pragma once

#include "relaycore/render/mesh.h"
#include "relaygame/player_feedback.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace RelayGame
{
    namespace GlassCracks
    {
        using RelayCore::physics::Aabb;
        using RelayCore::render::ColorVertex;
        using RelayCore::render::CpuColorMeshData;

        inline auto normal_axis(glm::vec3 normal) -> int
        {
            const auto abs = glm::abs(normal);
            return abs.x > .5F ? 0 : abs.y > .5F ? 1 : 2;
        }

        // Clip the actual triangles, not the radius or origin of the damage.
        // The two in-plane axes are the same for either struck face.
        inline void clipped_triangle(
            CpuColorMeshData& mesh, std::array<ColorVertex,3> triangle, const Aabb& bounds, int axis
        )
        {
            std::vector<ColorVertex> polygon(triangle.begin(),triangle.end());
            for (int i=0;i<3;++i)
                if (i!=axis)
                    for (int side : {-1,1})
                    {
                        const float edge=side<0 ? bounds.mins[i] : bounds.maxs[i];
                        std::vector<ColorVertex> next;
                        for (std::size_t k=0;k<polygon.size();++k)
                        {
                            const auto& a=polygon[k];
                            const auto& b=polygon[(k+1)%polygon.size()];
                            const float da=(a.position[i]-edge)*side, db=(b.position[i]-edge)*side;
                            if (da<=0)
                                next.push_back(a);
                            if ((da<0 && db>0) || (da>0 && db<0))
                            {
                                const float t=da/(da-db);
                                auto v=a;
                                v.position=glm::mix(a.position,b.position,t);
                                v.position[i]=edge;
                                v.color=glm::mix(a.color,b.color,t);
                                next.push_back(v);
                            }
                        }
                        polygon=std::move(next);
                    }
            for (std::size_t k=1;k+1<polygon.size();++k)
            {
                const auto a=polygon[0], b=polygon[k], c=polygon[k+1];
                if (glm::length(glm::cross(b.position-a.position,c.position-a.position))<1e-10F)
                    continue;
                const auto first=static_cast<std::uint32_t>(mesh.vertices.size());
                mesh.vertices.insert(mesh.vertices.end(),{a,b,c});
                mesh.indices.insert(mesh.indices.end(),{first,first+1,first+2});
            }
        }

        struct Branch {
            glm::vec3 start{}, end{};
            float width=0;
        };

        // A bounded geometric crack-growth approximation: both genuine contacts
        // seed branching fractures in the sheet, then the stress paths join.
        // No predefined world-space roots, no solver of material stress tensors.
        inline auto progressive_branches(const BulletImpactMark& first,const BulletImpactMark& second)
            -> std::vector<Branch>
        {
            std::vector<Branch> out;
            if (!first.glass_bounds || !second.glass_bounds || first.hit.object!=second.hit.object)
                return out;
            const auto& bounds=*first.glass_bounds;
            const int axis=normal_axis(first.hit.normal), u=(axis+1)%3, v=(axis+2)%3;
            const glm::vec2 lo{bounds.mins[u],bounds.mins[v]}, hi{bounds.maxs[u],bounds.maxs[v]};
            const auto to_plane=[&](glm::vec3 p){return glm::vec2{p[u],p[v]};};
            const auto to_world=[&](glm::vec2 p){
                auto result=first.hit.position;result[u]=p.x;result[v]=p.y;return result;
            };
            const auto bounded=[&](glm::vec2 p){return glm::clamp(p,lo,hi);};
            const auto segment=[&](glm::vec2 a,glm::vec2 b,float width){
                a=bounded(a);b=bounded(b);
                if (glm::length(b-a)>.003F)
                    out.push_back({to_world(a),to_world(b),width});
            };
            const auto root=[&](glm::vec2 p,float phase){
                const float offset=.30F*std::sin(p.x*19.7F+p.y*27.3F+phase);
                for (int j=0;j<4;++j)
                {
                    const float angle=.38F+j*1.5707963F+offset+.20F*std::sin(j*3.1F+phase);
                    const glm::vec2 d{std::cos(angle),std::sin(angle)}, n{-d.y,d.x};
                    float length=1e6F;
                    for (int k=0;k<2;++k)
                        if (std::abs(d[k])>.0001F)
                            length=std::min(length,((d[k]>0?hi[k]:lo[k])-p[k])/d[k]);
                    if (length<.012F)
                        continue;
                    const float kink=std::min(length*.10F,.027F);
                    const auto a=bounded(p+d*(length*.31F)+n*(kink*std::sin(j*4.3F+phase)));
                    const auto b=bounded(p+d*(length*.67F)-n*(kink*.65F*std::cos(j*3.2F+phase)));
                    const auto end=bounded(p+d*length);
                    segment(p,a,.0021F);segment(a,b,.0016F);segment(b,end,.0011F);
                    // A shorter branch grows from a real existing fracture segment.
                    const float side=j%2==0?1.F:-1.F;
                    const auto fork=bounded(a+d*(length*.25F)+n*(side*std::min(length*.20F,.065F)));
                    segment(a,fork,.0011F);
                }
            };
            const auto a=to_plane(first.hit.position), b=to_plane(second.hit.position);
            root(a,1.3F);root(b,3.8F);
            const auto delta=b-a;
            if (const float length=glm::length(delta);length>.003F)
            {
                const glm::vec2 n{-delta.y/length,delta.x/length};
                const auto p=bounded(a+delta*.36F+n*std::min(.025F,length*.11F));
                const auto q=bounded(a+delta*.72F-n*std::min(.018F,length*.08F));
                segment(a,p,.0023F);segment(p,q,.0018F);segment(q,b,.0021F);
            }
            return out;
        }
    }
}
