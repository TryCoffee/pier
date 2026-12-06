#version 140
// SPDX-License-Identifier: GPL-3.0-or-later
// Pier "True Glass": the shelf as a slab of liquid glass over the (blurred) backdrop.
// The rim bends what is behind it (refraction from the rounded rectangle's distance field, idea and
// normal construction after Better Blur DX's refraction pass), with a little colour separation; the
// body is brighter and more saturated than the backdrop; a thin specular line runs along the edge,
// brightest where it faces the light (top left).
// All lengths in backdrop pixels (device scale). Output is premultiplied, anti-aliased at the edge.

uniform sampler2D texUnit;     // the blurred backdrop at half resolution (last Kawase level)
uniform sampler2D sharpUnit;   // the backdrop as copied, unblurred
uniform float frost;           // 0 = clear glass, 1 = fully blurred
uniform float offset;          // Kawase tap distance of the final upsample
uniform vec2 halfpixel;
uniform vec2 backdropSize;     // the copied backdrop, px
uniform vec4 glassRect;        // the shelf inside the backdrop: x, y, width, height
uniform float radius;          // corner radius
uniform float edge;            // width of the refracting rim (at most 45% of the shelf's half-height)
uniform float strength;        // displacement at the very rim
uniform float fringe;          // colour separation, 0..1
uniform float saturation;      // 1 = as behind
uniform vec4 tint;             // rgb + how much of it
uniform float rim;             // specular line strength

in vec2 uv;

out vec4 fragColor;

// https://iquilezles.org/articles/distfunctions2d/
float roundedBox(vec2 p, vec2 b, float r)
{
    vec2 q = abs(p) - b + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

// the last Kawase upsample step, so the half-resolution blur comes out smooth
vec3 backdrop(vec2 px)
{
    vec2 st = vec2(px.x / backdropSize.x, 1.0 - px.y / backdropSize.y);
    vec3 sum = texture(texUnit, st + vec2(-halfpixel.x * 2.0, 0.0) * offset).rgb;
    sum += texture(texUnit, st + vec2(-halfpixel.x, halfpixel.y) * offset).rgb * 2.0;
    sum += texture(texUnit, st + vec2(0.0, halfpixel.y * 2.0) * offset).rgb;
    sum += texture(texUnit, st + vec2(halfpixel.x, halfpixel.y) * offset).rgb * 2.0;
    sum += texture(texUnit, st + vec2(halfpixel.x * 2.0, 0.0) * offset).rgb;
    sum += texture(texUnit, st + vec2(halfpixel.x, -halfpixel.y) * offset).rgb * 2.0;
    sum += texture(texUnit, st + vec2(0.0, -halfpixel.y * 2.0) * offset).rgb;
    sum += texture(texUnit, st + vec2(-halfpixel.x, -halfpixel.y) * offset).rgb * 2.0;
    return sum / 12.0;
}

vec3 sharp(vec2 px)
{
    return texture(sharpUnit, vec2(px.x / backdropSize.x, 1.0 - px.y / backdropSize.y)).rgb;
}

vec3 seen(vec2 px)
{
    return mix(sharp(px), backdrop(px), frost);
}

void main(void)
{
    vec2 px = vec2(uv.x, 1.0 - uv.y) * backdropSize;
    vec2 hs = glassRect.zw * 0.5;
    vec2 p = px - (glassRect.xy + hs);
    float r = min(radius, min(hs.x, hs.y));

    float d = roundedBox(p, hs, r);             // < 0 inside the shelf
    float alpha = clamp(0.5 - d, 0.0, 1.0);
    if (alpha <= 0.0) {
        discard;
    }

    // outward normal of the shelf's outline at this point
    vec2 g = vec2(roundedBox(p + vec2(1.0, 0.0), hs, r) - roundedBox(p - vec2(1.0, 0.0), hs, r),
                  roundedBox(p + vec2(0.0, 1.0), hs, r) - roundedBox(p - vec2(0.0, 1.0), hs, r));
    vec2 n = length(g) > 1e-5 ? normalize(g) : vec2(0.0, -1.0);

    // the lens: nothing in the middle, rising to `strength` at the rim; sampling further out makes
    // the rim magnify and bend what lies just beyond the shelf's edge
    float e = min(edge, min(hs.x, hs.y) * 0.45); // a band at the rim; the middle stays clear
    float nearRim = clamp(1.0 + d / e, 0.0, 1.0);
    float bend = sin(nearRim * nearRim * 1.5707963);
    vec2 disp = n * bend * strength;
    vec3 col = vec3(seen(px + disp * (1.0 + fringe)).r,
                    seen(px + disp).g,
                    seen(px + disp * (1.0 - fringe)).b);

    // the glass body
    float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
    col = mix(vec3(lum), col, saturation);
    col = mix(col, tint.rgb, tint.a);
    col += vec3(bend * 0.06);                   // soft inner glow towards the rim

    // the specular line along the edge, brightest facing the light; a faint dark line at the bottom
    float line = 1.0 - smoothstep(0.0, 1.6, -d);
    float facing = max(dot(n, normalize(vec2(-0.45, -1.0))), 0.0);
    float away = max(dot(n, normalize(vec2(0.45, 1.0))), 0.0); // the far edge catches the light inside
    col += vec3(line * (0.25 + 0.75 * facing + 0.3 * away) * rim);
    // a soft band of light just inside the lit edge: the slab's thickness
    col += vec3((1.0 - smoothstep(1.5, 7.0, -d)) * facing * 0.10 * rim);
    col *= 1.0 - line * max(n.y, 0.0) * 0.22;

    fragColor = vec4(col * alpha, alpha);
}
