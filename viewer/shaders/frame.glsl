// What every pass knows of a frame. `FrameData` in Engine.cppm is the same, vector for vector (std140, only vectors of four).
struct View {
    vec4 rect;     // x, y, width, height, in pixels of the window
    vec4 shape;    // radius of its corners; 0 the volume in space, 1 a cut; part of its image that is drawn; images gathered
    vec4 origin;   // space: the eye, and the tangent of half the angle of view. A cut: the point at its centre, and units for a pixel
    vec4 right;    // w: the thickness of a cut
    vec4 down;     // w: 0 the mean, 1 the brightest, 2 the darkest
    vec4 forward;  // the direction looked along: the normal of a cut
    vec4 tint;     // the colour that names it; a: lit
};

layout(set = 0, binding = 0, std140) uniform Frame {
    vec4 size;       // of the window: width, height and their inverses
    vec4 extent;     // of the volume; w: the smallest distance between two samples
    vec4 window;     // low, high, gamma, row of the palette
    vec4 look;       // 0 density, 1 the brightest, 2 a surface; density; shade; level of the surface
    vec4 blend;      // weight of the second instant; time; number of the frame; 0 whole, 1 cut open, 2 the slab only
    vec4 cutCentre;
    vec4 cutX;       // the three axes of the cuts; w: the thickness of the cut normal to it
    vec4 cutY;
    vec4 cutZ;
    vec4 flags;      // cuts shown in space; cuts in colour; pixels for a CSS pixel; accent
    vec4 counts;     // views, panels
    vec4 sector;     // 1 when the grid is a sector of beams; nearest and farthest distance to the apex; 1 when the depth is the first index
    vec4 angles;     // first angle and the inverse of the sweep, across then along
    vec4 apex;       // where the beams meet
    View views[4];
    vec4 panels[48];  // three for each: rectangle; radius, blur, refraction, opacity; tint and its strength
} frame;

layout(set = 0, binding = 1) uniform sampler3D volumeA;
layout(set = 0, binding = 2) uniform sampler3D volumeB;
layout(set = 0, binding = 3) uniform sampler2D palettes;
layout(set = 0, binding = 4) uniform sampler2D source0;
layout(set = 0, binding = 5) uniform sampler2D source1;
layout(set = 0, binding = 6) uniform sampler2D source2;
layout(set = 0, binding = 7) uniform sampler2D source3;

layout(push_constant) uniform Push {
    vec4 a, b, c, d;
} push;

const float paletteRows = 14.0;

float stored(vec3 at) {
    const float first = texture(volumeA, at).r;
    return frame.blend.x > 0.0 ? mix(first, texture(volumeB, at).r, frame.blend.x) : first;
}
/// Where a point of the volume is in its texture. A sector of beams is bent back to its grid of angles and depth.
vec3 place(vec3 world) {
    if (frame.sector.x < 0.5) return world / frame.extent.xyz;
    const vec3 from = world - frame.apex.xyz;
    const vec2 turned = atan(from.xy, vec2(max(from.z, 1e-6)));
    const vec3 natural = vec3((turned - frame.angles.xz) * frame.angles.yw, (length(from) - frame.sector.y) / (frame.sector.z - frame.sector.y));
    return frame.sector.w > 0.5 ? natural.zyx : natural;
}
bool within(vec3 at) {
    return all(greaterThanEqual(at, vec3(0.0))) && all(lessThanEqual(at, vec3(1.0)));
}
/// A stored sample through the window: 0 below it, 1 above.
float windowed(float value) {
    return pow(clamp((value - frame.window.x) / max(frame.window.y - frame.window.x, 1e-5), 0.0, 1.0), frame.window.z);
}
/// A colour of one of the colormaps, with the opacity a density takes at that level.
vec4 mapped(float level, float row) {
    return texture(palettes, vec2(level * (255.0 / 256.0) + 0.5 / 256.0, (row + 0.5) / paletteRows));
}
/// The colormap of the volume in space.
vec4 palette(float level) {
    return mapped(level, frame.window.w);
}
/// What is seen at a place of the texture: nothing outside it.
float seen(vec3 at) {
    return within(at) ? windowed(stored(at)) : 0.0;
}
float roundedBox(vec2 p, vec2 halfSize, float radius) {
    const vec2 q = abs(p) - halfSize + radius;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}
float hash(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
