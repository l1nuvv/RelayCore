#include "scene_mesh_common.slang"
#include "scene_materials.slang"
#include "scene_water.slang"

[shader("fragment")]
float4 fragment_main(Varying input) : SV_Target
{
    #if DESCRIPTOR_INDEXING
    uint surfaceIndex = input.surfaceIndex;
#else
    uint surfaceIndex = 0;
#endif
    SurfaceData surface = material_surface(surfaceIndex);
    uint id = input.material;
    bool overlay = (draw.flags & 4) != 0;
    float fog = saturate((input.fogDistance - materials.scene.x) / max(materials.scene.y - materials.scene.x, 0.001));
    float fogAmount = saturate(fog * (overlay ? 0.18 : 1.0));
    // Immutable opaque source excludes camera-to-hit fog; the receiver integrates its own view ray.
    if ((draw.flags & 64) != 0) fogAmount = 0;
    if (id == uint(materials.scene.z) + 1 || id == uint(materials.scene.z) + 2)
    {
        float alpha = id == uint(materials.scene.z) + 1
                    ? (1 - smoothstep(0.05, 0.5, length(input.objectPosition.xy))) * 0.16 : 1;
        return float4(lerp(input.color, materials.fog.rgb, fogAmount), alpha);
    }
    if (id == uint(materials.scene.z) + 3 && (draw.flags & 2) != 0)
    {
        float4 water = water_radiance(input);
        float3 linear = lerp(max(water.rgb,0), mr_linear(materials.fog.rgb), fogAmount);
#ifdef SCREEN_EFFECTS
        if (frame.effects.z > 0)
            linear = volumetric_color(max(water.rgb,0), input.worldPosition, float3(0,1,0),
                                      fogAmount, true, surface_light_mask(input.position.xy));
#endif
        if (materials.grading.y != 0) return float4(linear,water.a);
        float2 fragCoord = float2(input.position.x,frame.viewportTimeDebug.y-input.position.y);
        float3 display = scene_postfx(linear_to_srgb(sdr_highlight_rolloff(linear)),fragCoord,
                                      frame.viewportTimeDebug,materials.postfx,materials.grading.x,false);
        return float4(surface.parameters.w != 0 ? srgb_to_linear(display) : display,water.a);
    }
    float alpha = 1;
    if ((draw.flags & 2) != 0 && id < 32 && materials.atlas[id].z == 1)
    {
        float3 view = float3(draw.cameraX, draw.cameraY, draw.cameraZ) - input.worldPosition;
        float lengthSquared = dot(view, view);
        view = lengthSquared <= 0.000001 ? float3(0, 0, 1) : view * rsqrt(lengthSquared);
        float fresnel = pow(1 - saturate(abs(dot(normalize(input.worldNormal), view))), 2.6);
        alpha = clamp(0.16 + fresnel * 0.34 + fog * 0.08, 0.14, 0.52);
    }
    if (id >= 32) return float4(input.color, 1);
    bool clothing = id >= 23 && id <= 26;
    float2 uv = clothing ? surface_uv(input.objectPosition, normalize(input.objectNormal))
                        : surface_uv(input.worldPosition, normalize(input.worldNormal));
    bool model = (draw.flags & 1) != 0;
    float3 color;
    if (model) color = diffuse.Sample(input.uv).rgb * input.color;
    else
    {
        float scale = max(materials.atlas[id].x, 0.001);
        float2 tileSize = float2(1.0 / 8, 1.0 / 4);
        float2 origin = float2(id % 8, id / 8) * tileSize;
        float2 gutter = tileSize / 16;
        float2 atlasUV = origin + gutter + frac(uv / scale) * (tileSize - 2 * gutter);
        float2 gradient = float2(0.875 / 8, 0.875 / 4) / scale;
        float3 sample = diffuse.SampleGrad(atlasUV, ddx(uv) * gradient, ddy(uv) * gradient).rgb;
        color = lerp(input.color, input.color * sample, materials.atlas[id].y);
    }
    float3 geometricNormal = normalize(input.worldNormal);
    // Interpolated mesh normals describe shading, not the rasterized triangle plane.
    float3 receiverPlaneNormal = normalize(cross(ddx(input.worldPosition), ddy(input.worldPosition)));
    float3 shadingNormal = surface_normal(input);
    float3 emissive = 0;
    float3 materialColor = color;
    if (!clothing && !model)
        materialColor = apply_material_surface(color, uv, geometricNormal, input.worldPosition, int(id), emissive);
    emissive *= overlay ? 1.18 : 1.0;
    float2 mr = surface.parameters.yz;
    if (surface.maps.x != 0) mr *= metallicRoughnessMap.Sample(input.uv).gb;
    float ao = surface.maps.y != 0 ? lerp(1.0, occlusionMap.Sample(input.uv).r, surface.maps.z) : 1.0;
#if defined(SCREEN_EFFECTS) && !defined(VOLUME_ONLY)
    if (frame.effects.x != 0 && (draw.flags & (2 | 4 | 32)) == 0)
        ao = min(ao, screen_ao(input.position.xy, shadingNormal, mul(frame.viewMatrix, float4(input.worldPosition, 1)).z * -1));
#endif
    bool metallicRoughness = (draw.flags & 16) != 0;
#ifdef SCREEN_EFFECTS
    if ((draw.flags & (2 | 4 | 32)) == 0)
    {
#ifndef VOLUME_ONLY
        if ((draw.flags & 1024) != 0)
        {
            float4 gi = diffuseGI.SampleLevel(input.position.xy / frame.viewportTimeDebug.xy,0);
            return float4(gi.rgb * gi.a,1);
        }
        if ((draw.flags & 128) != 0) return float4(ao.xxx, 1);
        if ((draw.flags & 256) != 0)
        {
            float3 view = normalize(input.worldPosition - frame.cameraPosition.xyz);
            float confidence = metallicRoughness ? screen_reflection(input.worldPosition, shadingNormal,
                reflect(view, shadingNormal), mr.x).a : 0;
            return float4(confidence.xxx, 1);
        }
#endif
        if ((draw.flags & 512) != 0) return float4(exp(-frame.effects.z * min(input.fogDistance, 24)).xxx, 1);
    }
#endif
    if (metallicRoughness && (draw.flags & 8) != 0)
    {
        // Broaden GGX only where mapped normals vary across a pixel footprint.
        float3 dx = ddx(shadingNormal), dy = ddy(shadingNormal);
        float kernel = min(.25 * (dot(dx, dx) + dot(dy, dy)), .04);
        mr.x = pow(saturate(pow(mr.x, 4) + kernel), .25);
    }
    float3 nativeEmission = surface.emission.rgb;
    if (surface.emission.w != 0) nativeEmission *= emissiveMap.Sample(input.uv).rgb;
    // Native emission is linear even on the legacy visual-sRGB lighting path.
    if (!metallicRoughness && surface.parameters.w == 0) nativeEmission = linear_to_srgb(nativeEmission);
    emissive += nativeEmission;
    uint lightMask = surface_light_mask(input.position.xy);
    float3 lighting = metallicRoughness
        ? metallic_roughness_color(materialColor, shadingNormal, geometricNormal, receiverPlaneNormal, input.worldPosition, input.fogDistance, mr.x, mr.y, ao, lightMask, input.position.xy)
        : lit_color(materialColor, shadingNormal, geometricNormal, receiverPlaneNormal, uv, input.worldPosition,
                    id, clothing, model, input.fogDistance, ao, lightMask, input.position.xy);
    float3 fogColor = metallicRoughness ? mr_linear(materials.fog.rgb) : materials.fog.rgb;
    bool hdr = materials.grading.y != 0;
    color = lerp(max(lighting + emissive, 0), fogColor, fogAmount);
#ifdef SCREEN_EFFECTS
    if (frame.effects.z > 0 && (draw.flags & 64) == 0)
        color = volumetric_color(max(lighting + emissive, 0), input.worldPosition, geometricNormal, fogAmount, metallicRoughness, lightMask);
#endif
    if (frame.viewportTimeDebug.w != 0)
    {
        float blend = max(shadows.cascade.y, 0.0001);
        float cascadeMix = smoothstep(shadows.cascade.x - blend * 0.5, shadows.cascade.x + blend * 0.5, input.fogDistance);
        float3 nearTint = metallicRoughness ? mr_linear(materials.cascadeNearTint.rgb) : materials.cascadeNearTint.rgb;
        float3 farTint = metallicRoughness ? mr_linear(materials.cascadeFarTint.rgb) : materials.cascadeFarTint.rgb;
        color = lerp(color, color * lerp(nearTint, farTint, cascadeMix), 0.38);
    }
    if (hdr) return float4(color, alpha);
    // SDR receivers need linear source radiance without a second display grade.
    if ((draw.flags & 64) != 0)
        return float4(metallicRoughness || surface.parameters.w != 0 ? color : srgb_to_linear(color), alpha);
    // Roll off SDR highlights before postfx clamps them, retaining lit surface detail.
    color = sdr_highlight_rolloff(color);
    // Postfx controls describe display brightness in every mode. The sRGB attachment
    // still expects linear output and performs the final encoding once.
    bool linearColor = metallicRoughness || surface.parameters.w != 0;
    if (linearColor) color = linear_to_srgb(color);
    // GL postfx use bottom-left pixel coordinates; Vulkan fragment positions are top-down.
    float2 fragCoord = float2(input.position.x, frame.viewportTimeDebug.y - input.position.y);
    float3 post = scene_postfx(color, fragCoord, frame.viewportTimeDebug, materials.postfx, materials.grading.x, overlay);
    return float4(linearColor && surface.parameters.w != 0 ? srgb_to_linear(post) : post, alpha);
}
