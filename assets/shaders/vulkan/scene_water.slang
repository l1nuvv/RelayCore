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

float3 water_normal(float2 p, float time, float agitation)
{
    float footprint = max(length(ddx(p)), length(ddy(p)));
    float chop = 1 + 3*agitation;
    float2 slope = water_wave_slope(p, float2(.94,.341174), 1.60, .013, time, footprint)
                 + water_wave_slope(p, float2(-.52,.854166), .73, .0045*chop, time, footprint)
                 + water_wave_slope(p, float2(.28,-.96), .32, .0016*chop, time, footprint)
                 + water_wave_slope(p, float2(-.8,-.6), .14, .00042*chop, time, footprint);
    return normalize(float3(-slope.x,1,-slope.y));
}

float inlet_froth(float2 inletUV, float time)
{
    float downstream = inletUV.x;
    float spread = .32 + .28*max(downstream,0);
    float envelope = smoothstep(-.10,.25,downstream)*(1-smoothstep(1.4,3.8,downstream))
                     *(1-smoothstep(spread*.24,spread,abs(inletUV.y)));
    float footprint = max(length(ddx(inletUV)),length(ddy(inletUV)));
    float resolved = 1-smoothstep(.06,.20,footprint);
    float brokenCrests = sin(14*downstream-8*time+2*sin(7*inletUV.y-4*downstream))
                       * sin(11*inletUV.y+4*downstream-3*time);
    return envelope * lerp(.18,smoothstep(.18,.81,brokenCrests),resolved);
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
bool water_filtered_source(float2 uv, float surfaceDepth, out float3 color)
{
    color = 0;
    if (any(uv <= 0) || any(uv >= 1)) return false;
    // Depth-rejected bilinear reconstruction avoids foreground rail leaks at the water boundary.
    int2 size = int2(frame.viewportTimeDebug.xy);
    float2 pixel = uv*float2(size)-.5;
    int2 first = int2(floor(pixel));
    float2 f = frac(pixel);
    float center = effectNormalDepth.SampleLevel(uv,0).w;
    if (!(center > surfaceDepth+.015)) return false;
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
    if (weightSum <= .001) return false;
    color = sum/weightSum;
    return true;
}

// Refine against the depth at the refracted point, not just the original camera ray.
// A discontinuity, foreground geometry or an off-screen hit can invalidate this local
// screen-space approximation; in that case the caller retains its unwarped sample.
bool water_refracted_source(float3 position, float3 view, float3 refracted,
                            float surfaceDepth, float sceneDepth, float maxPath,
                            out float3 color, out float path, out float confidence)
{
    color = 0;
    path = 0;
    confidence = 0;
    float depthRate = -mul(frame.viewMatrix,float4(refracted,0)).z;
    if (depthRate <= .001 || refracted.y >= -.001) return false;
    float t = min((sceneDepth-surfaceDepth)/depthRate,maxPath);
    for (int step=0;step<4;++step)
    {
        if (!(t > .015 && t <= maxPath)) return false;
        float3 target = position+refracted*t;
        float4 clip = mul(frame.viewProjection,float4(target,1));
        if (clip.w <= .05) return false;
        float2 uv = effect_uv(clip);
        if (any(uv <= .002) || any(uv >= .998)) return false;
        float depth = effectNormalDepth.SampleLevel(uv,0).w;
        if (!(depth > surfaceDepth+.025)) return false;
        float next = (depth-surfaceDepth)/depthRate;
        if (!(next > .015 && next <= maxPath)) return false;
        if (abs(next-t) <= max(.035,t*.015))
        {
            float3 hit = effect_world(uv,depth);
            if (hit.y >= position.y-.012) return false;
            if (!water_filtered_source(uv,surfaceDepth,color)) return false;
            // Fade distant screen-space guesses in camera-ray angle, not normalized UV.
            // The same angular confidence applies at different FOVs and aspect ratios.
            float3 cameraRay = safe_normalize_vec3(target-frame.cameraPosition.xyz,-view);
            float chord = length(cameraRay+view);
            confidence = 1-smoothstep(.0872,.1743,chord); // approximately 5 to 10 degrees
            path = next;
            return confidence > .001;
        }
        t = next;
    }
    return false;
}
#endif

float4 water_radiance(Varying input)
{
    float3 position = input.worldPosition;
    float3 view = safe_normalize_vec3(float3(draw.cameraX,draw.cameraY,draw.cameraZ)-position,float3(0,1,0));
    bool above = view.y >= 0;
    float agitation = float((draw.flags >> 12) & 15) / 15;
    float3 normal = water_normal(position.xz,frame.viewportTimeDebug.z,agitation);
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
    float maxPath = min(verticalDepth/max(abs(refracted.y),.16),16);
    float path = maxPath;
    float3 background = 0;
    float3 refractedBackground = 0;
    float refractedPath = 0, refractionConfidence = 0;
    bool sampled = false;
#if defined(SCREEN_EFFECTS) && !defined(VOLUME_ONLY)
    // Only use the immutable opaque source on a frame where it actually exists.
    if (above && (draw.flags & (4 | 32 | 64)) == 0 && (frame.cameraPosition.w != 0 || frame.effects.y != 0 || frame.lighting.x != 0))
    {
        float2 uv = input.position.xy/frame.viewportTimeDebug.xy;
        float sceneDepth = effectNormalDepth.SampleLevel(uv,0).w;
        float surfaceDepth = -mul(frame.viewMatrix,float4(position,1)).z;
        if (sceneDepth > surfaceDepth+.015 && water_filtered_source(uv,surfaceDepth,background))
        {
            float3 behind = effect_world(uv,sceneDepth);
            path = min(maxPath,length(behind-position));
            sampled = true;
            if (!water_refracted_source(position,view,refracted,surfaceDepth,sceneDepth,maxPath,
                                        refractedBackground,refractedPath,refractionConfidence))
                refractionConfidence = 0;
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
    float froth = above && input.color.r > .5 && agitation > 0
                ? .65*agitation*inlet_froth(input.uv,frame.viewportTimeDebug.z) : 0;
    float3 frothRadiance = float3(.53,.57,.51)*max(incident,.12);
    if (sampled)
    {
        float3 transmitted = background*transmission+scatter;
        if (refractionConfidence > .001)
        {
            // Apply extinction to each optical path before combining the source radiances.
            float3 refractedTransmission = exp(-float3(.68,.42,.58)*refractedPath);
            float3 refractedRadiance = refractedBackground*refractedTransmission+
                                       scatterColor*(1-refractedTransmission);
            transmitted = lerp(transmitted,refractedRadiance,refractionConfidence);
        }
        return float4(lerp(reflectedTerm+(1-fresnel)*transmitted,frothRadiance,froth),1);
    }
    float transmittance = dot(transmission,float3(.2126,.7152,.0722));
    float opacity = saturate(1-(1-fresnel)*transmittance);
    float3 premultiplied = reflectedTerm + (1-fresnel)*scatter;
    float alpha = lerp(opacity,1,froth);
    return float4(lerp(premultiplied,frothRadiance,froth)/max(alpha,.0001),alpha);
}
