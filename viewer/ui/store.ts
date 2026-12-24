import {useSyncExternalStore} from 'react';
import {type Annotation, type Colormap, defaults, type Settings, type Source, T, viewer, type Volume} from './bridge';
import {type Language, speak, systemLanguage, t} from './i18n';
import {type Drag, homes, type PanelName, type Place} from './panels';
import {preferences} from './vendor/services.mjs';

export type Tab = 'look' | 'cuts' | 'notes' | 'facts';
export type Layout = 'four' | 'space' | 'cut' | 'cuts' | 'probe';
/// What this page shows: the whole interface in the window of the application, or one panel in a window of its own.
export type Role = 'main' | 'inspector' | 'help';
export type Detachable = Exclude<Role, 'main'>;
export interface Toast { id: number; kind: 'error' | 'picture' | 'info'; text: string }
export interface State {
    device: string; sources: Source[]; colormaps: Colormap[]; volume: Volume | null; opening: {title: string; stage: string; fraction: number} | null;
    gallery: boolean; files: boolean; help: boolean; hidden: boolean; fullscreen: boolean; inspector: boolean; tab: Tab; layout: Layout; main: number;
    tool: number; settings: Settings; annotations: Annotation[]; toasts: Toast[]; flash: number;
    language: Language; accent: number; places: Record<PanelName, Place>; sizes: {dock: number; island: number}; drag: Drag | null;
    preferences: boolean; detaches: boolean; detached: Record<Detachable, boolean>;
}
const asked = new URLSearchParams(location.search).get('panel');
export const role: Role = asked === 'inspector' || asked === 'help' ? asked : 'main';

let state: State = {
    device: '', sources: [], colormaps: [], volume: null, opening: null, gallery: true, files: false, help: false, hidden: false, fullscreen: false, inspector: true, tab: 'look',
    layout: 'four', main: 1, tool: 0, settings: defaults, annotations: [], toasts: [], flash: 0,
    language: systemLanguage, accent: 0, places: homes, sizes: {dock: 404, island: 640}, drag: null, preferences: false, detaches: false, detached: {inspector: false, help: false},
};

/// The colours of the interface: the one that marks what is chosen, and the one it shades into.
export const accents: [string, string][] = [['#6fc3ff', '#a78bfa'], ['#5eead4', '#60a5fa'], ['#f0abfc', '#818cf8'], ['#fdba74', '#fb7185'], ['#bef264', '#2dd4bf']];
const paint = (accent: number) => {
    const [first, second] = accents[accent] ?? accents[0];
    document.documentElement.style.setProperty('--accent', first);
    document.documentElement.style.setProperty('--accent2', second);
};

// What the pages share and the engine does not hold. The page of the window and those of the panels that left it for a window of
// their own each say what they change, and hear what the others change (Host.cpp relays it).
const shared = ['language', 'accent', 'tab', 'layout'] as const;
let connected = false;
const say = (keys: readonly (typeof shared)[number][]) => { if (connected && keys.length) void viewer.share(JSON.stringify(Object.fromEntries(keys.map((key) => [key, state[key]])))); };
export const sayEverything = () => say(shared);
export const hear = (text: string) => {
    let said: Partial<State>;
    try { said = JSON.parse(text) as Partial<State>; } catch { return; }
    const next: Partial<State> = {};
    if (said.language === 'en' || said.language === 'fr') next.language = said.language;
    if (typeof said.accent === 'number' && accents[said.accent]) next.accent = said.accent;
    if (typeof said.tab === 'string' && ['look', 'cuts', 'notes', 'facts'].includes(said.tab)) next.tab = said.tab;
    if (typeof said.layout === 'string' && ['four', 'space', 'cut', 'cuts', 'probe'].includes(said.layout)) next.layout = said.layout;
    apply(next, true);
};

const listeners = new Set<() => void>();
export const get = () => state;
const apply = (next: Partial<State>, heard: boolean) => {
    // The probe is a way of the engine too: one cut, moved by hand in space. The page that chooses it tells the engine.
    if (!heard && role === 'main' && next.layout && (next.layout === 'probe') !== (state.layout === 'probe')) void viewer.probe(next.layout === 'probe');
    const before = state;
    state = {...state, ...next};
    if (state.language !== before.language) speak(state.language);
    if (state.accent !== before.accent) paint(state.accent);
    if (!heard) say(shared.filter((key) => state[key] !== before[key]));
    for (const listener of listeners) listener();
};
export const set = (next: Partial<State>) => apply(next, false);
const subscribe = (listener: () => void) => { listeners.add(listener); return () => { listeners.delete(listener); }; };
/// What a component shows of the state. Every one of them also follows the language, in which it writes.
export const useStore = <R>(select: (state: State) => R): R => {
    useSyncExternalStore(subscribe, () => state.language);
    return useSyncExternalStore(subscribe, () => select(state));
};

// What is kept from one session to the next, by the preferences service of WebFront: a file of the application, where the storage
// of the page would be lost with the port it is served at.
type Kept = ReturnType<typeof preferences>;
let service: Kept | null = null;
const kept = (): Kept | null => { try { return service ??= preferences(); } catch { return null; } };
export const recall = async <V>(key: string, fallback: V): Promise<V> => {
    try { return (await kept()?.get<V>(key, fallback)) ?? fallback; } catch { return fallback; }
};
export const keep = (key: string, value: unknown) => { void kept()?.set(key, value).catch(() => {}); };

const isPlace = (p: unknown): p is Place => typeof p === 'object' && p !== null && ['x', 'y'].every((key) => Number.isFinite((p as Record<string, unknown>)[key]))
    && ['right', 'bottom'].every((key) => typeof (p as Record<string, unknown>)[key] === 'boolean');
/// Once the bridge is there: takes back what was kept, and from now on says what this page changes.
export const remember = async () => {
    const [language, accent, places] = await Promise.all([recall<string>('language', ''), recall<number>('accent', 0), recall<Record<string, unknown>>('panels', {})]);
    const next: Partial<State> = {};
    if (language === 'en' || language === 'fr') next.language = language;
    if (accents[accent]) next.accent = accent;
    next.places = {...homes};
    for (const name of Object.keys(homes) as PanelName[]) { const place = places?.[name]; if (isPlace(place)) next.places[name] = place; }
    apply(next, true);
    connected = true;
};
export const chooseLanguage = (language: Language) => { set({language}); keep('language', language); };
export const chooseAccent = (accent: number) => { set({accent}); keep('accent', accent); };
export const movePanel = (name: PanelName, place: Place) => { const places = {...state.places, [name]: place}; set({places}); keep('panels', places); };
export const resetPanels = () => { set({places: homes}); keep('panels', homes); };

const titles: Record<Detachable, [string, number, number]> = {inspector: ['Inspector', 372, 820], help: ['Help', 620, 880]};
/// Gives a panel a window of its own, or takes it back.
export const detach = (panel: Detachable) => {
    const [title, width, height] = titles[panel];
    set({detached: {...state.detached, [panel]: true}, ...(panel === 'help' ? {help: false} : {})});
    void viewer.detach(panel, `VoxelKit · ${t(title)}`, width, height);
};
export const dock = (panel: Detachable) => { void viewer.dock(panel); };
export const docked = (panel: string) => { if (panel === 'inspector' || panel === 'help') set({detached: {...state.detached, [panel]: false}}); };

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
