// Dielectric, mildly turbid engineering water, not the general glass material.
static const float WATER_IOR = 1.333;
static const float WATER_F0 = ((WATER_IOR-1)/(WATER_IOR+1))*((WATER_IOR-1)/(WATER_IOR+1));

float2 water_wave_slope(float2 p, float2 direction, float wavelength, float amplitude, float time, float footprint)
{
    float k = 6.28318530718 / wavelength;
    float omega = sqrt(9.81*k);
    float envelope = 1-smoothstep(wavelength*.20, wavelength*.62, footprint);
    return direction * (amplitude*k*envelope*cos(k*dot(direction,p)-omega*time));
}

float3 water_normal(float2 p, float time)
{
    float footprint = max(length(ddx(p)), length(ddy(p)));
    float2 slope = water_wave_slope(p, float2(.94,.341174), 1.60, .013, time, footprint)
                 + water_wave_slope(p, float2(-.52,.854166), .73, .0045, time, footprint)
                 + water_wave_slope(p, float2(.28,-.96), .32, .0016, time, footprint)
                 + water_wave_slope(p, float2(-.8,-.6), .14, .00042, time, footprint);
    return normalize(float3(-slope.x,1,-slope.y));
}

float3 water_room_reflection(float3 position, float3 direction, float roughness)
{
    if (reflectionData.mins.w != 0 && all(position >= reflectionData.mins.xyz)
        && all(position <= reflectionData.maxs.xyz))
    {
        float3 safe = select(abs(direction) < .00001, select(direction < 0, -.00001, .00001), direction);
        float3 plane = select(safe > 0, reflectionData.maxs.xyz, reflectionData.mins.xyz);
        float3 distance = (plane-position)/safe;
        float hit = min(distance.x,min(distance.y,distance.z));
        return reflectionMap.SampleLevel(position + direction*hit - reflectionData.position.xyz,
                                         roughness*reflectionData.maxs.w).rgb;
    }
    float ambient = lerp(materials.ambient.x, materials.ambient.y, saturate(direction.y*.5+.5));
    return float3(ambient) + probe_indirect(position,direction,roughness);
}

#if defined(SCREEN_EFFECTS) && !defined(VOLUME_ONLY)
float3 water_filtered_source(float2 uv, float surfaceDepth)
{
    // Depth-rejected bilinear reconstruction avoids foreground rail leaks at the water boundary.
    int2 size = int2(frame.viewportTimeDebug.xy);
    float2 pixel = uv*float2(size)-.5;
    int2 first = int2(floor(pixel));
    float2 f = frac(pixel);
    float center = effectNormalDepth.SampleLevel(uv,0).w;
    float3 sum = 0;
    float weightSum = 0;
    for (int y=0;y<2;++y)
        for (int x=0;x<2;++x)
        {
            int2 at = clamp(first+int2(x,y),int2(0),size-1);
            float depth = effectNormalDepth.Load(int3(at,0)).w;
            float weight = (x ? f.x : 1-f.x)*(y ? f.y : 1-f.y);
            if (depth <= surfaceDepth+.015 || abs(depth-center) > max(.20,center*.04)) continue;
            sum += reflectionSource.Load(int3(at,0)).rgb*weight;
            weightSum += weight;
        }
    return weightSum > .001 ? sum/weightSum : reflectionSource.SampleLevel(uv,0).rgb;
}
#endif

float4 water_radiance(Varying input)
{
    float3 position = input.worldPosition;
    float3 view = safe_normalize_vec3(float3(draw.cameraX,draw.cameraY,draw.cameraZ)-position,float3(0,1,0));
    bool above = view.y >= 0;
    float3 normal = water_normal(position.xz,frame.viewportTimeDebug.z);
    if (!above) normal = -normal;
    float nv = saturate(dot(normal,view));
    float3 reflected = reflect(-view,normal);
    float3 refracted = refract(-view,normal,above ? 1/WATER_IOR : WATER_IOR);
    float fresnel = WATER_F0 + (1-WATER_F0)*pow(1-nv,5);
    if (dot(refracted,refracted) < .01) fresnel = 1;
    float width = length(float3(draw.modelRow0.x,draw.modelRow1.x,draw.modelRow2.x));
    float lengthZ = length(float3(draw.modelRow0.y,draw.modelRow1.y,draw.modelRow2.y));
    float edge = min((.5-abs(input.objectPosition.x))*width,(.5-abs(input.objectPosition.y))*lengthZ);
    float variance = sqrt(dot(ddx(normal),ddx(normal))+dot(ddy(normal),ddy(normal)));
    float roughness = clamp(.165 + .075*(1-smoothstep(.01,.12,edge)) + variance*.25,.165,.30);
    float3 reflectedLight = water_room_reflection(position,reflected,roughness);
    // GGX dielectric direct glint, using actual lights/shadows/flashlight.
    float3 direct = 0;
    float3 incident = float3(materials.ambient.y) + probe_indirect(position,float3(0,1,0));
    float alphaR = max(roughness*roughness,.0025);
    float a2 = alphaR*alphaR;
    float3 planeNormal = above ? float3(0,1,0) : float3(0,-1,0);
    uint lightMask = surface_light_mask(input.position.xy);
    for (uint mask=lightMask; mask != 0; mask &= mask-1)
    {
        uint i = firstbitlow(mask);
        float3 delta = lights.positionRadius[i].xyz-position;
        float d = length(delta);
        float radius = max(lights.positionRadius[i].w,.001);
        float attenuation = saturate(1-d/radius);
        if (attenuation <= 0 || d <= .0001) continue;
        float3 l = delta/d;
        if (dot(normal,l) <= 0) continue;
        attenuation = attenuation*attenuation*(3-2*attenuation);
        float visibility = local_visibility(i,delta,d,radius,planeNormal,planeNormal,l,attenuation);
        float3 radiance = mr_linear(lights.color[i].rgb)*attenuation*materials.local.z*visibility;
        direct += metallic_roughness_brdf(0,normal,view,l,0,nv,a2,float3(WATER_F0))*radiance;
        incident += radiance*saturate(l.y)*.24;
    }
    if (materials.direction.w != 0)
    {
        float3 l = normalize(-materials.direction.xyz);
        float3 radiance = mr_linear(materials.directionalColor.rgb)*materials.direction.w
                         * directional_visibility(planeNormal,position,input.fogDistance);
        direct += metallic_roughness_brdf(0,normal,view,l,0,nv,a2,float3(WATER_F0))*radiance;
        incident += radiance*saturate(l.y)*.24;
    }
    if (shadows.flags.z != 0)
    {
        float3 ray;
        float3 spot = spot_radiance(position,planeNormal,ray,true);
        direct += metallic_roughness_brdf(0,normal,view,-ray,0,nv,a2,float3(WATER_F0))*spot;
        incident += spot*saturate(-ray.y)*.18;
    }

    float verticalDepth = length(float3(draw.modelRow0.z,draw.modelRow1.z,draw.modelRow2.z));
    float path = min(verticalDepth/max(abs(refracted.y),.16),16);
    float3 background = 0;
    bool sampled = false;
#if defined(SCREEN_EFFECTS) && !defined(VOLUME_ONLY)
    // Only use the immutable opaque source on a frame where it actually exists.
    if (above && (draw.flags & (4 | 32 | 64)) == 0 && (frame.cameraPosition.w != 0 || frame.effects.y != 0 || frame.lighting.x != 0))
    {
        float2 uv = input.position.xy/frame.viewportTimeDebug.xy;
        float sceneDepth = effectNormalDepth.SampleLevel(uv,0).w;
        float surfaceDepth = -mul(frame.viewMatrix,float4(position,1)).z;
        if (sceneDepth > surfaceDepth + .015)
        {
            float3 behind = effect_world(uv,sceneDepth);
            path = min(path,length(behind-position));
            float3 target = position + refracted*path;
            float4 clip = mul(frame.viewProjection,float4(target,1));
            if (clip.w > .05)
            {
                float2 offset = effect_uv(clip)-uv;
                float scale = min(1,.055/max(length(offset),.0001));
                float2 warped = uv+offset*scale;
                if (all(warped > .002) && all(warped < .998))
                {
                    float warpedDepth = effectNormalDepth.SampleLevel(warped,0).w;
                    if (warpedDepth > surfaceDepth + .025)
                    {
                        float3 candidate = effect_world(warped,warpedDepth);
                        if (candidate.y < position.y-.012 && abs(warpedDepth-sceneDepth) < max(.45,sceneDepth*.12))
                            uv = warped;
                    }
                }
            }
            background = water_filtered_source(uv,surfaceDepth);
            sampled = true;
        }
    }
    if (above && (frame.cameraPosition.w != 0 || frame.effects.y != 0) && (draw.flags & (4 | 32 | 64)) == 0)
    {
        float4 screen = legacy_screen_reflection(position,normal,reflected,roughness);
        reflectedLight = lerp(reflectedLight,screen.rgb,screen.a*.78);
    }
#endif
    // Beer-Lambert extinction in inverse metres and muted olive-grey silt scattering.
    float3 transmission = exp(-float3(.68,.42,.58)*path);
    float3 scatterColor = float3(.055,.064,.043)*max(incident,.12);
    float3 scatter = scatterColor*(1-transmission);
    float3 reflectedTerm = max(reflectedLight,0)*fresnel + direct;
    if (sampled)
        return float4(reflectedTerm + (1-fresnel)*(background*transmission+scatter),1);
    float transmittance = dot(transmission,float3(.2126,.7152,.0722));
    float opacity = saturate(1-(1-fresnel)*transmittance);
    float3 premultiplied = reflectedTerm + (1-fresnel)*scatter;
    return float4(premultiplied/max(opacity,.0001),opacity);
}
