import {motion, type HTMLMotionProps} from 'motion/react';
import {type Ref, useCallback, useRef} from 'react';
import {viewer} from './bridge';

// The panels of the page are transparent. What shows behind them is the scene itself, that the Vulkan engine bends and blurs
// under their outline: at each frame of the page, where they are goes to the engine as one typed array. The views of the volume
// go the same way: the page lays them out and animates them, the engine draws in them.
export interface GlassShape { radius: number; blur?: number; refraction?: number; tint?: [number, number, number, number] }
const panels = new Map<HTMLElement, GlassShape>();
const views = new Map<HTMLElement, number>();
let sentPanels = new Float32Array(0), sentViews = new Float32Array(0), busyPanels = false, busyViews = false, refreshRegions = () => {};
export const onPanelsMoved = (handler: () => void) => { refreshRegions = handler; };

const opacityOf = (element: HTMLElement) => {
    let opacity = 1;
    for (let node: HTMLElement | null = element; node && node !== document.body; node = node.parentElement) opacity *= Number(getComputedStyle(node).opacity);
    return opacity;
};
const same = (a: Float32Array, b: Float32Array) => a.length === b.length && a.every((v, i) => Math.abs(v - b[i]) < 0.01);
const measure = () => {
    requestAnimationFrame(measure);
    let moved = false;
    if (!busyPanels) {
        const values: number[] = [];
        for (const [element, shape] of panels) {
            const r = element.getBoundingClientRect();
            const opacity = opacityOf(element);
            if (r.width < 2 || r.height < 2 || opacity < 0.01 || values.length >= 16 * 12) continue;
            const [red, green, blue, strength] = shape.tint ?? [0.008, 0.012, 0.026, 0.5];
            values.push(r.x, r.y, r.width, r.height, Math.min(shape.radius, r.height / 2), shape.blur ?? 1, shape.refraction ?? 20, opacity, red, green, blue, strength);
        }
        const next = new Float32Array(values);
        if (!same(next, sentPanels)) {
            sentPanels = next;
            busyPanels = moved = true;  // the next measure waits for the answer: the latest position wins, none queues
            void viewer.panels(next).finally(() => { busyPanels = false; });
        }
    }
    if (!busyViews) {
        const values: number[] = [];
        for (const [element, kind] of views) {
            const r = element.getBoundingClientRect();
            if (r.width < 8 || r.height < 8) continue;
            values.push(kind, r.x, r.y, r.width, r.height, Number.parseFloat(getComputedStyle(element).borderTopLeftRadius) || 0);
        }
        const next = new Float32Array(values);
        if (!same(next, sentViews)) {
            sentViews = next;
            busyViews = moved = true;
            void viewer.views(next).finally(() => { busyViews = false; });
        }
    }
    if (moved) refreshRegions();
};
export const startGlass = () => { requestAnimationFrame(measure); };
/// A place of the page where the engine draws a view: 0 the volume in space, 1 to 3 the cuts.
export const viewPlace = (kind: number) => (element: HTMLElement | null) => {
    for (const [known, k] of views) if (k === kind) views.delete(known);
    if (element) views.set(element, kind);
};

type Props = HTMLMotionProps<'div'> & GlassShape & {region?: boolean; innerRef?: Ref<HTMLDivElement>};
export function Glass({radius, blur, refraction, tint, region = true, innerRef, style, className = '', ...rest}: Props) {
    const held = useRef<HTMLDivElement | null>(null);
    const attach = useCallback((element: HTMLDivElement | null) => {
        if (held.current) panels.delete(held.current);
        held.current = element;
        if (element) panels.set(element, {radius, blur, refraction, tint});
        if (typeof innerRef === 'function') innerRef(element);
        else if (innerRef) innerRef.current = element;
    }, [radius, blur, refraction, tint, innerRef]);
    return <motion.div ref={attach} className={`glass ${className}`} style={{borderRadius: radius, ...style}} {...(region ? {'data-webfront-region': ''} : {})} {...rest} />;
}

export const spring = {type: 'spring', stiffness: 420, damping: 34, mass: 0.9} as const;
export const soft = {type: 'spring', stiffness: 210, damping: 26} as const;
