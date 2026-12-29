// SPDX-License-Identifier: GPL-2.0-or-later
#version 450
layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec4 in_diffuse;
layout(location = 3) in vec4 in_specular;
layout(location = 4) in vec2 in_uv0;
layout(location = 5) in vec2 in_uv1;
layout(location = 6) in vec2 in_uv2;
layout(location = 7) in vec2 in_uv3;

struct TnlLight {
    vec4 pos;       // view-space pos, w = type (1=point, 2=spot, 3=dir)
    vec4 dir;       // view-space normalized dir, w = range
    vec4 diffuse;
    vec4 ambient;
    vec4 specular;
    vec4 atten;     // att0, att1, att2, falloff
    vec4 cone;      // cos_outer, cos_inner, 0, 0
};

layout(std140, binding = 2) uniform TnlUniforms {
    mat4 worldview;
    mat4 normal_mat;
    mat4 projection;
    mat4 tex_mat[4];
    vec4 mat_diffuse;
    vec4 mat_ambient;
    vec4 mat_specular;
    vec4 mat_emissive; // w = power
    vec4 global_ambient;
    vec4 fog;          // start, end, density, mode (0=off,1=exp,2=exp2,3=linear)
    vec4 viewport;     // x=vw, y=vh, z=0, w=0
    uvec4 flags;       // x=bitfield, y=light_count, z=sources/fog/texcount, w=0
    uvec4 tex_gen;     // per stage 0..3: (gen_mode) | ((idx&7)<<8) | (xform<<16)
    TnlLight lights[8];
} tnl;

layout(location = 0) noperspective out vec4 diffuse;
layout(location = 1) noperspective out vec4 specular;
layout(location = 2) out vec4 texcoord[8];
layout(location = 10) out float depth;
layout(location = 11) out float eye_w;
out gl_PerVertex { vec4 gl_Position; float gl_PointSize; float gl_ClipDistance[6]; };

vec4 color_source(uint src, vec4 mat_c, bool has_diff, bool has_spec, vec4 diff_c, vec4 spec_c) {
    if (src == 1u && has_diff) return diff_c;
    if (src == 2u && has_spec) return spec_c;
    return mat_c;
}

void main() {
    uint f = tnl.flags.x;
    bool lighting       = (f & 1u) != 0u;
    bool color_vertex   = (f & 2u) != 0u;
    bool local_viewer   = (f & 4u) != 0u;
    bool norm_normals   = (f & 8u) != 0u;
    bool spec_enable    = (f & 16u) != 0u;
    bool range_fog      = (f & 32u) != 0u;
    bool has_normal     = (f & 64u) != 0u;
    bool has_diffuse    = (f & 128u) != 0u;
    bool has_specular   = (f & 256u) != 0u;
    bool w_depth        = (f & 512u) != 0u;

    uint zf = tnl.flags.z;
    uint fog_enable = (zf >> 16) & 1u;
    uint tex_count  = (zf >> 20) & 15u;

    vec4 vdiff = has_diffuse ? in_diffuse.bgra : vec4(1.0);
    vec4 vspec = has_specular ? in_specular.bgra : vec4(0.0, 0.0, 0.0, 1.0);

    vec4 eye = tnl.worldview * vec4(in_pos, 1.0);
    vec3 n = vec3(0.0);
    if (has_normal) {
        n = (tnl.normal_mat * vec4(in_normal, 0.0)).xyz;
        if (norm_normals) {
            float l = length(n);
            if (l > 0.0) n /= l;
        }
    }

    vec4 out_col = vdiff;
    vec4 out_spec = vspec;

    if (lighting) {
        uint src_d = zf & 15u;
        uint src_a = (zf >> 4) & 15u;
        uint src_s = (zf >> 8) & 15u;
        uint src_e = (zf >> 12) & 15u;
        vec4 md = color_vertex ? color_source(src_d, tnl.mat_diffuse, has_diffuse, has_specular, vdiff, vspec) : tnl.mat_diffuse;
        vec4 ma = color_vertex ? color_source(src_a, tnl.mat_ambient, has_diffuse, has_specular, vdiff, vspec) : tnl.mat_ambient;
        vec4 ms = color_vertex ? color_source(src_s, tnl.mat_specular, has_diffuse, has_specular, vdiff, vspec) : tnl.mat_specular;
        vec4 me = color_vertex ? color_source(src_e, vec4(tnl.mat_emissive.rgb, 0.0), has_diffuse, has_specular, vdiff, vspec) : vec4(tnl.mat_emissive.rgb, 0.0);
        float power = tnl.mat_emissive.w;

        vec4 amb = tnl.global_ambient;
        vec4 dif = vec4(0.0);
        vec4 spc = vec4(0.0);
        vec3 viewer = local_viewer ? normalize(-eye.xyz) : vec3(0.0, 0.0, -1.0);
        uint lcount = min(tnl.flags.y, 8u);
        for (uint i = 0u; i < lcount; ++i) {
            TnlLight L = tnl.lights[i];
            float ltype = L.pos.w;
            vec3 ldir = L.dir.xyz;
            vec3 to = -ldir;
            float strength = 1.0;
            if (ltype < 2.5) {
                vec3 delta = L.pos.xyz - eye.xyz;
                float dist = length(delta);
                if (L.dir.w > 0.0 && dist > L.dir.w) continue;
                to = dist > 0.0 ? delta / dist : vec3(0.0, 0.0, -1.0);
                float att = L.atten.x + L.atten.y * dist + L.atten.z * dist * dist;
                strength = att > 0.0 ? 1.0 / att : 1.0;
                if (ltype > 1.5) {
                    float rho = dot(-to, ldir);
                    if (rho <= L.cone.x) continue;
                    if (rho < L.cone.y)
                        strength *= pow((rho - L.cone.x) / max(L.cone.y - L.cone.x, 1e-6), L.atten.w);
                }
            }
            float ndl = max(dot(n, to), 0.0);
            amb += L.ambient * strength;
            dif += L.diffuse * (ndl * strength);
            if (spec_enable && ndl > 0.0) {
                vec3 h = normalize(to + viewer);
                spc += L.specular * (pow(max(dot(n, h), 0.0), power) * strength);
            }
        }
        out_col = clamp(me + amb * ma + dif * md, 0.0, 1.0);
        out_col.a = clamp(md.a, 0.0, 1.0);
        out_spec = clamp(spc * ms, 0.0, 1.0);
        out_spec.a = 1.0;
    }

    uint fog_mode = uint(tnl.fog.w);
    if (fog_enable != 0u && fog_mode != 0u) {
        float d = range_fog ? length(eye.xyz) : abs(eye.z);
        float ff = fog_mode == 3u ? (tnl.fog.y - d) / max(tnl.fog.y - tnl.fog.x, 1e-6)
                 : fog_mode == 1u ? exp(-tnl.fog.z * d)
                                  : exp(-tnl.fog.z * tnl.fog.z * d * d);
        out_spec.a = clamp(ff, 0.0, 1.0);
    }

    vec4 clip = tnl.projection * eye;
    depth = w_depth ? eye.z : (clip.w != 0.0 ? clip.z / clip.w : 0.0);
    eye_w = clip.w;
    clip.x += clip.w / max(tnl.viewport.x, 1.0);
    clip.y = -clip.y + clip.w / max(tnl.viewport.y, 1.0);
    gl_Position = clip;
    gl_PointSize = 1.0;
    diffuse = out_col;
    specular = out_spec;

    vec2 uvs[4] = vec2[4](in_uv0, in_uv1, in_uv2, in_uv3);
    for (int i = 0; i < 8; ++i) {
        if (uint(i) < tex_count && i < 4) {
            uint tg = tnl.tex_gen[i];
            uint gen = tg & 255u;
            uint idx = (tg >> 8) & 7u;
            uint xform = (tg >> 16) & 1u;
            vec4 tc = vec4(0.0, 0.0, 1.0, 0.0);
            if (gen == 1u) tc = vec4(n, 1.0);
            else if (gen == 2u) tc = vec4(eye.xyz, 1.0);
            else if (gen == 3u) {
                vec3 ev = normalize(eye.xyz);
                tc = vec4(ev - 2.0 * dot(ev, n) * n, 1.0);
            } else if (idx < 4u) {
                tc = vec4(uvs[idx], 1.0, 0.0);
            }
            if (xform != 0u) tc = tnl.tex_mat[i] * tc;
            texcoord[i] = tc;
        } else {
            texcoord[i] = vec4(0.0, 0.0, 1.0, 0.0);
        }
    }
    for (int i = 0; i < 6; ++i) gl_ClipDistance[i] = 1.0;
}
