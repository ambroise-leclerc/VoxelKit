import {useSyncExternalStore} from 'react';
import {type Annotation, type Colormap, defaults, type Settings, type Source, T, viewer, type Volume} from './bridge';

export type Tab = 'look' | 'cuts' | 'notes' | 'facts';
export type Layout = 'four' | 'space' | 'cut' | 'cuts' | 'probe';
export interface Toast { id: number; kind: 'error' | 'picture' | 'info'; text: string }
export interface State {
    device: string; sources: Source[]; colormaps: Colormap[]; volume: Volume | null; opening: {title: string; stage: string; fraction: number} | null;
    gallery: boolean; files: boolean; help: boolean; hidden: boolean; fullscreen: boolean; inspector: boolean; tab: Tab; layout: Layout; main: number;
    tool: number; settings: Settings; annotations: Annotation[]; toasts: Toast[]; flash: number;
}
let state: State = {
    device: '', sources: [], colormaps: [], volume: null, opening: null, gallery: true, files: false, help: false, hidden: false, fullscreen: false, inspector: true, tab: 'look',
    layout: 'four', main: 1, tool: 0, settings: defaults, annotations: [], toasts: [], flash: 0,
};
const listeners = new Set<() => void>();
export const get = () => state;
export const set = (next: Partial<State>) => {
    // The probe is a way of the engine too: one cut, moved by hand in space.
    if (next.layout && (next.layout === 'probe') !== (state.layout === 'probe')) void viewer.probe(next.layout === 'probe');
    state = {...state, ...next};
    for (const listener of listeners) listener();
};
const subscribe = (listener: () => void) => { listeners.add(listener); return () => { listeners.delete(listener); }; };
export const useStore = <R>(select: (state: State) => R): R => useSyncExternalStore(subscribe, () => select(state));

// The numbers of each frame do not go through React: whoever draws them listens here.
let frame: ArrayLike<number> = new Float64Array(T.labels);
const frameListeners = new Set<(frame: ArrayLike<number>) => void>();
export const currentFrame = () => frame;
export const onFrame = (listener: (frame: ArrayLike<number>) => void) => { frameListeners.add(listener); return () => { frameListeners.delete(listener); }; };
export const publishFrame = (next: ArrayLike<number>) => {
    frame = next;
    for (const listener of frameListeners) listener(next);
};

let toastId = 0;
export const toast = (kind: Toast['kind'], text: string) => {
    const id = ++toastId;
    set({toasts: [...state.toasts.slice(-2), {id, kind, text}]});
    setTimeout(() => set({toasts: state.toasts.filter((t) => t.id !== id)}), kind === 'error' ? 8000 : 4500);
};

// Sliders move faster than frames: the last value of each frame is sent. What the engine changes by itself (a window dragged on
// the image, a cut thickened with the wheel) is read back when the page is not the one that moves it.
let pending = 0, touched = 0;
export const change = (next: Partial<Settings>) => {
    touched = performance.now();
    set({settings: {...state.settings, ...next}});
    pending ||= requestAnimationFrame(() => { pending = 0; void viewer.set(state.settings); });
};
export const readSettings = async () => {
    if (pending || performance.now() - touched < 350) return;
    const settings = await viewer.settings();
    if (!settings || pending || performance.now() - touched < 350) return;
    if ((Object.keys(settings) as (keyof Settings)[]).some((key) => settings[key] !== state.settings[key])) set({settings});
};
export const open = (uri: string, title = '', dataset = '') => {
    set({opening: {title: title || uri.replace(/[/\\]+$/, '').split(/[/\\]/).pop() || uri, stage: 'read', fraction: 0}, gallery: false, files: false, tool: 0});
    void viewer.tool(0);
    void (dataset || /[/\\.]/.test(uri) ? viewer.open(uri, dataset) : viewer.fetch(uri));
};
export const setTool = (tool: number) => { set({tool}); void viewer.tool(tool); };
export const preset = async (name: string) => { await viewer.preset(name); touched = 0; await readSettings(); };
export const takePicture = async () => {
    const path = await viewer.picture();
    if (!path) return;
    set({flash: state.flash + 1});
    toast('picture', path);
};

// What the lengths of a volume are read in: metres become millimetres or micrometres when they are small.
export const length = (value: number, unit: string, digits = 3): string => {
    let v = value, u = unit || '';
    if (u === 'm' && Math.abs(v) < 0.1) { v *= 1000; u = 'mm'; }
    if (u === 'mm' && Math.abs(v) < 0.1) { v *= 1000; u = 'µm'; }
    if (u === 'µm' && Math.abs(v) >= 1000) { v /= 1000; u = 'mm'; }
    return `${Number(v.toPrecision(digits))}${u ? ' ' + u : ''}`;
};
export const area = (value: number, unit: string): string => {
    let v = value, u = unit || '';
    if (u === 'm' && Math.abs(v) < 0.01) { v *= 1e6; u = 'mm'; }
    if (u === 'mm' && Math.abs(v) < 0.01) { v *= 1e6; u = 'µm'; }
    if (u === 'µm' && Math.abs(v) >= 1e5) { v /= 1e6; u = 'mm'; }
    return `${Number(v.toPrecision(3))}${u ? ' ' + u + '²' : ''}`;
};
export const number = (value: number): string => Math.abs(value) >= 1e5 || (value !== 0 && Math.abs(value) < 1e-3) ? value.toExponential(2) : String(Number(value.toPrecision(4)));
