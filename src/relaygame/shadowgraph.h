#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace RelayGame::Shadowgraph
{
    // Machined asymmetric indexing plate, with a genuine offset through-bore.
    // Metres. Both the renderer and the optical comparator use this geometry.
    inline constexpr std::array<glm::vec2, 8> rim{{
        {-.18F,-.12F},{.17F,-.12F},{.205F,-.04F},{.155F,.11F},
        {.020F,.177F},{-.12F,.12F},{-.205F,.035F},{-.205F,-.05F}
    }};
    inline constexpr glm::vec2 bore_center{-.055F,.025F};
    inline constexpr float bore_radius = .066F, half_thickness = .034F;
    inline constexpr glm::vec2 initial_pose{.94F,-.51F}, reference_pose{-.22F,.12F};
    inline constexpr float acceptance = .92F;
    struct Station {
        glm::vec3 lamp{};
        glm::vec3 pivot{};
        glm::vec3 receiver{};
    };
    using Polygon = std::vector<glm::vec2>;
    inline auto bore(unsigned i) -> glm::vec2
    {
        return bore_center + bore_radius * glm::normalize(rim[i] - bore_center);
    }
    inline auto pose_matrix(glm::vec2 pose) -> glm::mat4
    {
        return glm::rotate(glm::rotate(glm::mat4{1},pose.x,{0,1,0}),pose.y,{1,0,0});
    }
    inline auto cross(glm::vec2 u, glm::vec2 v) -> float {return u.x*v.y-u.y*v.x;}
    inline auto project(const Station& station, glm::vec3 world) -> glm::vec2
    {
        // Central projection from the actual point emitter onto the actual
        // matte receiver plane. This is ray geometry, not a pose threshold.
        const auto delta=world-station.lamp;
        const float t=(station.receiver.z-station.lamp.z)/delta.z;
        return glm::vec2(station.lamp+t*delta)-glm::vec2(station.receiver);
    }
    inline auto signed_area(const Polygon& p) -> float
    {
        float sum=0;
        for(unsigned i=0;i<p.size();++i)sum+=cross(p[i],p[(i+1)%p.size()]);
        return sum*.5F;
    }
    inline auto area(const Polygon& p) -> float {return std::abs(signed_area(p));}
    inline auto ccw(Polygon p) -> Polygon
    {
        if(signed_area(p)<0) std::ranges::reverse(p);
        return p;
    }
    inline auto hull(Polygon points) -> Polygon
    {
        std::ranges::sort(points,[](glm::vec2 a,glm::vec2 b){return a.x==b.x?a.y<b.y:a.x<b.x;});
        Polygon outline;
        for(const auto p: points)
        {
            while(outline.size()>=2 && cross(outline.back()-outline[outline.size()-2],p-outline.back())<=0)
                outline.pop_back();
            outline.push_back(p);
        }
        const auto lower=outline.size();
        for(auto i=points.rbegin()+1;i!=points.rend();++i)
        {
            while(outline.size()>lower && cross(outline.back()-outline[outline.size()-2],*i-outline.back())<=0)
                outline.pop_back();
            outline.push_back(*i);
        }
        if(!outline.empty())outline.pop_back();
        return outline;
    }
    inline auto intersection(Polygon subject, const Polygon& clip) -> Polygon
    {
        if(subject.size()<3 || clip.size()<3)return {};
        for(unsigned i=0;i<clip.size() && !subject.empty();++i)
        {
            const auto a=clip[i], edge=clip[(i+1)%clip.size()]-a;
            Polygon next;
            auto prev=subject.back();
            float last=cross(edge,prev-a);
            for(auto p:subject)
            {
                const float d=cross(edge,p-a);
                if((last>=0)!=(d>=0))next.push_back(prev+(p-prev)*(last/(last-d)));
                if(d>=0)next.push_back(p);
                prev=p;last=d;
            }
            subject=std::move(next);
        }
        return subject;
    }
    struct Profile {
        Polygon outer, aperture;
    };
    inline auto profile(const Station& station, glm::vec2 pose) -> Profile
    {
        const auto turn=pose_matrix(pose);
        const auto cast=[&](glm::vec2 p,float z){return project(station,station.pivot+glm::vec3(turn*glm::vec4{p,z,1}));};
        Polygon outer,front,back;
        for(unsigned i=0;i<rim.size();++i)
        {
            outer.push_back(cast(rim[i],half_thickness));
            outer.push_back(cast(rim[i],-half_thickness));
            front.push_back(cast(bore(i),half_thickness));
            back.push_back(cast(bore(i),-half_thickness));
        }
        // A ray clears a convex through-bore only if it crosses both ends.
        return {hull(std::move(outer)),intersection(ccw(std::move(front)),ccw(std::move(back)))};
    }
    inline auto fit(const Station& station,glm::vec2 pose) -> float
    {
        const auto target=profile(station,reference_pose), actual=profile(station,pose);
        const auto a=area(actual.outer)-area(actual.aperture), b=area(target.outer)-area(target.aperture);
        const float common=std::clamp(area(intersection(actual.outer,target.outer))
                -area(intersection(actual.aperture,target.outer))
                -area(intersection(target.aperture,actual.outer))
                +area(intersection(actual.aperture,target.aperture)),0.F,std::min(a,b));
        return a+b-common>1e-6F? common/(a+b-common):0.F;
    }
}
