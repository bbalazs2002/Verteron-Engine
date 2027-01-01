// GLSL of the website's backdrop. Colours are the tokens of docs/design/VisualDesign.md.

export const STAR_VERTEX = `#version 300 es
layout(location = 0) in vec4 aStar; // x, y, depth phase, 1 at the tail of the streak
uniform vec3 uView;   // aspect, travelled distance, streak length
uniform float uScroll;
out vec4 vColor;
void main() {
  float near = fract(aStar.z + uView.y);
  float z = mix(1.0, 0.04, near) + aStar.w * uView.z;
  vec2 p = aStar.xy / z * 0.5;
  p.x /= uView.x;
  p.y += uScroll * (1.2 - z) * 0.25;
  float fade = smoothstep(0.0, 0.25, near) * smoothstep(1.0, 0.9, near) * (1.0 - 0.9 * aStar.w * step(0.004, uView.z));
  float hue = fract(aStar.z * 37.0);
  vec3 tint = hue < 0.12 ? vec3(0.98, 0.75, 0.14) : hue < 0.4 ? vec3(0.60, 0.55, 0.97) : vec3(0.85, 0.91, 1.0);
  vColor = vec4(tint, 1.0) * fade * mix(0.35, 1.0, near);
  gl_Position = vec4(p, 0.0, 1.0);
}`;

export const STAR_FRAGMENT = `#version 300 es
precision mediump float;
in vec4 vColor;
out vec4 color;
void main() { color = vColor; }`;

export const BODY_VERTEX = `#version 300 es
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aBary;
uniform mat3 uRotation;
uniform float uAspect;
out vec3 vWorld;
out vec3 vNormal;
out vec3 vBary;
const float FOCAL = 3.3, DISTANCE = 6.0, NEAR = 3.0, FAR = 9.0;
void main() {
  vWorld = uRotation * aPosition;
  vNormal = uRotation * aNormal;
  vBary = aBary;
  float z = vWorld.z - DISTANCE;
  gl_Position = vec4(FOCAL * vWorld.x / uAspect, FOCAL * vWorld.y, -(FAR + NEAR) / (FAR - NEAR) * z - 2.0 * FAR * NEAR / (FAR - NEAR), -z);
}`;

// A slanted plane, fixed in the world while the body turns through it, splits every body: lit hull on one
// side, wireframe on the other. Two passes: uWire 0 draws the hull (opaque), 1 the wireframe (additive).
export const BODY_FRAGMENT = `#version 300 es
precision highp float;
in vec3 vWorld;
in vec3 vNormal;
in vec3 vBary;
uniform float uCut;
uniform float uWire;
uniform float uLine;
out vec4 color;
const vec3 BEAM = vec3(0.96, 0.62, 0.04), BEAM_HOT = vec3(0.98, 0.75, 0.14), VIOLET = vec3(0.49, 0.42, 0.94), SKY = vec3(0.22, 0.74, 0.97);
const vec3 CUT = vec3(0.8, 0.55, 0.24);
void main() {
  float d = dot(vWorld, CUT) + uCut;
  vec3 b = vBary / fwidth(vBary);
  float edge = 1.0 - smoothstep(uLine - 0.5, uLine + 0.7, min(b.x, min(b.y, b.z)));
  vec3 toEye = normalize(vec3(0.0, 0.0, 6.0) - vWorld);
  float facing = dot(normalize(vNormal), toEye);
  if (uWire > 0.5) {
    if (d >= 0.0) discard;
    float seam = smoothstep(-0.12, 0.0, d);
    vec3 line = mix(mix(VIOLET, SKY, clamp(vWorld.y * 0.4 + 0.45, 0.0, 1.0)), BEAM_HOT, seam);
    float a = edge * (facing > 0.0 ? 0.95 : 0.28) * mix(0.55, 1.0, smoothstep(-1.8, 0.0, d)) + 0.035;
    color = vec4(line * a, a);
    return;
  }
  if (d < 0.0) discard;
  float seam = 1.0 - smoothstep(0.0, 0.035, d);
  if (facing < 0.0) { // the inside, seen through the cut
    color = vec4(mix(vec3(0.05, 0.04, 0.11) + VIOLET * 0.25 * edge, BEAM_HOT, seam), 1.0);
    return;
  }
  vec3 n = normalize(vNormal);
  vec3 key = normalize(vec3(0.55, 0.75, 0.6)), fill = normalize(vec3(-0.9, -0.2, 0.35));
  float shine = pow(max(dot(n, normalize(key + toEye)), 0.0), 40.0);
  vec3 hull = vec3(0.075, 0.09, 0.14) + vec3(0.30, 0.33, 0.42) * max(dot(n, key), 0.0) + VIOLET * 0.4 * max(dot(n, fill), 0.0);
  hull += BEAM * (0.28 * pow(max(dot(n, key), 0.0), 3.0) + 0.8 * shine) + VIOLET * 0.45 * pow(1.0 - facing, 3.0);
  hull = mix(hull, hull * 0.45, edge * 0.8); // panel joints
  color = vec4(mix(hull, BEAM_HOT, seam), 1.0);
}`;
