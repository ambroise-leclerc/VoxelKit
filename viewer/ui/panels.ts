// Where the panels of the page are. Each is kept as its distance to the two edges of the window it is nearest to, so that it
// follows them when the window changes size. A panel left against an edge makes room for itself: the views draw beside it.
// Elsewhere it floats over them.
export type PanelName = 'island' | 'dock' | 'inspector' | 'timeline';
export interface Place { x: number; y: number; right: boolean; bottom: boolean }
export interface Box { x: number; y: number; w: number; h: number }
export interface Drag { name: PanelName; x: number; y: number }
export type Edge = 'left' | 'right' | 'top' | 'bottom';
export interface Arrangement { boxes: Record<PanelName, Box>; inset: {l: number; t: number; r: number; b: number}; edge: Edge | null }

export const margin = 14;
/// How near an edge a panel is dropped to be taken against it.
const reach = 34;
export const homes: Record<PanelName, Place> = {
    dock: {x: margin, y: 78, right: false, bottom: false},
    island: {x: 86, y: margin, right: false, bottom: false},
    inspector: {x: margin, y: margin, right: true, bottom: false},
    timeline: {x: 86, y: margin, right: false, bottom: true},
};
/// The dock and the inspector are columns, taken against the left or the right edge; the island and the timeline are rows,
/// taken against the top or the bottom one.
const column = (name: PanelName) => name === 'dock' || name === 'inspector';

const between = (value: number, low: number, high: number) => Math.min(Math.max(value, low), Math.max(low, high));

/// The place a panel is given when it is let go in `box`.
export const settle = (name: PanelName, box: Box, width: number, height: number): Place => {
    const right = box.x + box.w / 2 > width / 2, bottom = box.y + box.h / 2 > height / 2;
    let x = right ? width - box.x - box.w : box.x, y = bottom ? height - box.y - box.h : box.y;
    if (column(name) && x < margin + reach) x = margin;
    if (!column(name) && y < margin + reach) y = margin;
    return {x: Math.round(x), y: Math.round(y), right, bottom};
};

/// Where every panel is in a window of this size, and what they leave to the views. `sizes` gives what the panels measure
/// themselves: the height of the dock, the width of the island.
export const arrange = (width: number, height: number, places: Record<PanelName, Place>, sizes: {dock: number; island: number}, shown: Record<PanelName, boolean>, drag: Drag | null): Arrangement => {
    const inset = {l: margin, t: margin, r: margin, b: margin};
    let edge: Edge | null = null;
    const place = (name: PanelName, w: number, h: number): Box => {
        const p = places[name], held = drag?.name === name ? drag : null;
        const box = {x: between(held ? held.x : p.right ? width - p.x - w : p.x, 4, width - w - 4), y: between(held ? held.y : p.bottom ? height - p.y - h : p.y, 4, height - h - 4), w, h};
        if (held) {
            const near = settle(name, box, width, height);
            if (column(name) && near.x === margin) edge = near.right ? 'right' : 'left';
            if (!column(name) && near.y === margin) edge = near.bottom ? 'bottom' : 'top';
        }
        return box;
    };
    const against = (name: PanelName) => shown[name] && drag?.name !== name && (column(name) ? places[name].x : places[name].y) <= margin;

    const dock = place('dock', 58, sizes.dock), inspector = place('inspector', 324, height - 2 * margin);
    inspector.y = margin;
    for (const [name, box] of [['dock', dock], ['inspector', inspector]] as const) {
        if (!against(name)) continue;
        if (places[name].right) { box.x = width - inset.r - box.w; inset.r += box.w + margin; }
        else { box.x = inset.l; inset.l += box.w + margin; }
    }
    const island = place('island', Math.min(sizes.island, width - 8), 52);
    if (against('island')) {
        island.x = between(island.x, inset.l, width - inset.r - island.w);
        if (places.island.bottom) { island.y = height - inset.b - island.h; inset.b += island.h + 12; }
        else { island.y = inset.t; inset.t += island.h + 12; }
    }
    const timeline = place('timeline', Math.max(320, width - inset.l - inset.r), 68);
    timeline.x = inset.l;
    if (against('timeline')) {
        if (places.timeline.bottom) { timeline.y = height - inset.b - timeline.h; inset.b += timeline.h + margin; }
        else { timeline.y = inset.t; inset.t += timeline.h + margin; }
    }
    return {boxes: {dock, inspector, island, timeline}, inset, edge};
};
