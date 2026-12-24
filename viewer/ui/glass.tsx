import {motion, type HTMLMotionProps} from 'motion/react';
import {type Ref, useCallback, useEffect, useMemo, useRef, useState} from 'react';
import {viewer} from './bridge';
import {t} from './i18n';
import {Icon} from './icons';
import {arrange, type Arrangement, type Box, homes, type PanelName, settle} from './panels';
import {get, movePanel, set, useStore} from './store';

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

/// The light of the pointer on a panel: the style sheet draws it where these two properties say.
const light = (e: React.PointerEvent<HTMLDivElement>) => {
    const r = e.currentTarget.getBoundingClientRect();
    e.currentTarget.style.setProperty('--px', `${e.clientX - r.left}px`);
    e.currentTarget.style.setProperty('--py', `${e.clientY - r.top}px`);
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
    return <motion.div ref={attach} className={`glass ${className}`} style={{borderRadius: radius, ...style}} onPointerMove={light} {...(region ? {'data-webfront-region': ''} : {})} {...rest} />;
}

export const spring = {type: 'spring', stiffness: 420, damping: 34, mass: 0.9} as const;
export const soft = {type: 'spring', stiffness: 210, damping: 26} as const;

/// Where the panels are, and what they leave to the views, in the window as it is now.
export const useArrangement = (timed: boolean): Arrangement => {
    const places = useStore((s) => s.places), sizes = useStore((s) => s.sizes), drag = useStore((s) => s.drag);
    const inspector = useStore((s) => s.inspector && !s.detached.inspector);
    const [size, setSize] = useState({w: innerWidth, h: innerHeight});
    useEffect(() => { const resized = () => setSize({w: innerWidth, h: innerHeight}); addEventListener('resize', resized); return () => removeEventListener('resize', resized); }, []);
    return useMemo(() => arrange(size.w, size.h, places, sizes, {island: true, dock: true, inspector, timeline: timed}, drag), [size, places, sizes, drag, inspector, timed]);
};

type PanelProps = Props & {name: PanelName; box: Box; sized?: 'width' | 'height' | 'both'};
/// A panel that the user moves by its handle (`Grip`). `sized`: what of its size the arrangement decides; the rest is its content's.
export function Panel({name, box, sized, className = '', innerRef, ...rest}: PanelProps) {
    const held = useStore((s) => s.drag?.name === name);
    // What the content decides is measured, for the arrangement to know it.
    const observer = useRef<ResizeObserver | null>(null);
    const watch = useCallback((element: HTMLDivElement | null) => {
        if (typeof innerRef === 'function') innerRef(element);
        else if (innerRef) innerRef.current = element;
        observer.current?.disconnect();
        observer.current = null;
        if (!element || (name !== 'dock' && name !== 'island')) return;
        const read = () => {
            const value = name === 'dock' ? element.offsetHeight : element.offsetWidth, sizes = get().sizes;
            if (value > 0 && Math.abs(sizes[name] - value) >= 1) set({sizes: {...sizes, [name]: value}});
        };
        observer.current = new ResizeObserver(read);
        observer.current.observe(element);
        read();
    }, [name, innerRef]);
    const place = {left: box.x, top: box.y, ...(sized === 'width' || sized === 'both' ? {width: box.w} : {}), ...(sized === 'height' || sized === 'both' ? {height: box.h} : {})};
    return <Glass innerRef={watch} className={`panel ${className} ${held ? 'held' : ''}`} initial={{...place, opacity: 0, scale: 0.94}} animate={{...place, opacity: 1, scale: 1}} exit={{opacity: 0, scale: 0.94}}
        transition={held ? {duration: 0} : soft} {...rest} />;
}

/// The handle of a panel: dragged, it moves the panel; let go near an edge, the panel is taken against it. A double click puts
/// the panel back where it was at first.
export function Grip({name, upright = false}: {name: PanelName; upright?: boolean}) {
    const start = (e: React.PointerEvent<HTMLButtonElement>) => {
        const panel = e.currentTarget.closest<HTMLElement>('.panel');
        if (e.button !== 0 || !panel) return;
        e.preventDefault();
        const r = panel.getBoundingClientRect(), dx = e.clientX - r.left, dy = e.clientY - r.top, w = panel.offsetWidth, h = panel.offsetHeight;
        try { e.currentTarget.setPointerCapture(e.pointerId); } catch { /* a pointer made by a script has nothing to capture */ }
        const move = (m: PointerEvent) => set({drag: {name, x: m.clientX - dx, y: m.clientY - dy}});
        const up = () => {
            removeEventListener('pointermove', move); removeEventListener('pointerup', up); removeEventListener('pointercancel', up);
            const drag = get().drag;
            if (drag) movePanel(name, settle(name, {x: Math.min(Math.max(drag.x, 4), innerWidth - w - 4), y: Math.min(Math.max(drag.y, 4), innerHeight - h - 4), w, h}, innerWidth, innerHeight));
            set({drag: null});
        };
        addEventListener('pointermove', move); addEventListener('pointerup', up); addEventListener('pointercancel', up);
    };
    return <button className={`grip ${upright ? 'upright' : ''}`} onPointerDown={start} onDoubleClick={() => movePanel(name, homes[name])} title={t('Drag to move, double-click to put back')}
        aria-label={t('Drag to move, double-click to put back')}><Icon name="grip" size={18} /></button>;
}
