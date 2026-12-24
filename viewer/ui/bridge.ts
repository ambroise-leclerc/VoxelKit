// What the C++ side offers, with types. A structure crosses the bridge as the array of its fields (src/Host.cpp describes them).
interface Bridge {
    ready: Promise<unknown>;
    cppFunction(name: string): (...args: unknown[]) => Promise<any>;
}
declare global {
    var webFront: Bridge;
    var voxelkit: Record<string, (...args: any[]) => unknown>;
}

export interface Source {
    id: string; title: string; place: string; description: string; format: string; licence: string; credit: string; kind: string; modality: string;
    megabytes: number; instants: number; here: boolean; tags: string[];
}
export interface FileEntry { name: string; path: string; directory: boolean; volume: boolean; size: number }
export interface Volume {
    name: string; format: string; source: string; unit: string; sample: string; credit: string; sizeX: number; sizeY: number; sizeZ: number; instants: number;
    spacingX: number; spacingY: number; spacingZ: number; frameSeconds: number; extentX: number; extentY: number; extentZ: number; lowest: number; highest: number;
    bytes: number; reducedBy: number; sector: boolean; histogram: number[]; facts: [string, string][]; datasets: string[];
}
export interface Settings {
    render: number; palette: number; clip: number; slicePalette: number; low: number; high: number; gamma: number; density: number; shade: number; surface: number;
    thicknessA: number; thicknessB: number; thicknessC: number; modeA: number; modeB: number; modeC: number; planes: boolean; smooth: boolean;
}
export const defaults: Settings = {
    render: 0, palette: 2, clip: 0, slicePalette: 0, low: 0, high: 1, gamma: 1, density: 1, shade: 0.6, surface: 0.35,
    thicknessA: 0, thicknessB: 0, thicknessC: 0, modeA: 0, modeB: 0, modeC: 0, planes: true, smooth: true,
};
export interface Colormap { name: string; gradient: string }
export interface Annotation {
    id: number; kind: number; colour: number; text: string; value: number; mean: number; lowest: number; highest: number; deviation: number; samples: number;
    x: number; y: number; z: number; curve: number[];
}

const named = <T>(keys: (keyof T)[]) => (values: any[]) => Object.fromEntries(keys.map((key, i) => [key, values[i]])) as T;
const settingKeys = Object.keys(defaults) as (keyof Settings)[];
const toSource = named<Source>(['id', 'title', 'place', 'description', 'format', 'licence', 'credit', 'kind', 'modality', 'megabytes', 'instants', 'here', 'tags']);
const toFile = named<FileEntry>(['name', 'path', 'directory', 'volume', 'size']);
const volumeOf = named<Volume>(['name', 'format', 'source', 'unit', 'sample', 'credit', 'sizeX', 'sizeY', 'sizeZ', 'instants', 'spacingX', 'spacingY', 'spacingZ', 'frameSeconds',
    'extentX', 'extentY', 'extentZ', 'lowest', 'highest', 'bytes', 'reducedBy', 'sector', 'histogram', 'facts', 'datasets']);
const annotationOf = named<Annotation>(['id', 'kind', 'colour', 'text', 'value', 'mean', 'lowest', 'highest', 'deviation', 'samples', 'x', 'y', 'z', 'curve']);
// A vector of numbers arrives as a typed array, whose map() only makes numbers.
export const toVolume = (values: any[]): Volume => { const v = volumeOf(values); return {...v, histogram: Array.from(v.histogram), facts: Array.from(v.facts), datasets: Array.from(v.datasets)}; };
export const toAnnotations = (list: any[][]): Annotation[] => Array.from(list).map((values) => { const a = annotationOf(values); return {...a, curve: Array.from(a.curve)}; });
export const toSettings = named<Settings>(settingKeys);

/// Where each number of a frame is: the fields of `Telemetry`, in order, then five numbers for each label.
export const T = {
    time: 0, fps: 1, gpu: 2, width: 3, height: 4, state: 5, progress: 6, instant: 7, instants: 8, playing: 9, rate: 10, hoverView: 11, hoverValid: 12, hoverValue: 13,
    hoverI: 14, hoverJ: 15, hoverK: 16, hoverX: 17, hoverY: 18, hoverZ: 19, cursor: 20, scaleA: 21, scaleB: 22, scaleC: 23, resolution: 24, samples: 25, presented: 26,
    tool: 27, selected: 28, low: 29, high: 30, labels: 31,
} as const;

let report: (message: string) => void = () => {};
export const onFailure = (handler: (message: string) => void) => { report = handler; };
const call = async <R = void>(name: string, ...args: unknown[]): Promise<R | undefined> => {
    try {
        return await globalThis.webFront.cppFunction(name)(...args) as R;
    } catch (error) {
        report(error instanceof Error ? error.message : String(error));
        return undefined;
    }
};

export const viewer = {
    attach: () => call<string>('viewer.attach'),
    /// For the page of a panel that has a window of its own: it is told the volume as the page of the window was.
    join: () => call<string>('viewer.join'),
    detaches: async () => (await call<boolean>('viewer.detaches')) === true,
    detach: (panel: string, title: string, width: number, height: number) => call('viewer.detach', panel, title, width, height),
    dock: (panel: string) => call('viewer.dock', panel),
    share: (state: string) => call('viewer.share', state),
    catalogue: async () => Array.from((await call<any[][]>('viewer.catalogue')) ?? []).map(toSource),
    files: async (directory: string) => {
        const answer = await call<[string, any[][]]>('viewer.files', directory);
        return answer ? {directory: answer[0], files: Array.from(answer[1]).map(toFile)} : undefined;
    },
    settings: async () => { const s = await call<any[]>('viewer.settings'); return s && toSettings(s); },
    set: (settings: Settings) => call('viewer.set', settingKeys.map((key) => settings[key])),
    open: (uri: string, dataset = '') => call('viewer.open', uri, dataset),
    fetch: (id: string) => call('viewer.fetch', id),
    home: () => call('viewer.home'),
    panels: (values: Float32Array) => call('viewer.panels', values),
    views: (values: Float32Array) => call('viewer.views', values),
    viewpoint: (name: string) => call('viewer.viewpoint', name),
    preset: (name: string) => call('viewer.preset', name),
    tool: (tool: number) => call('viewer.tool', tool),
    modifiers: (held: number) => call('viewer.modifiers', held),
    probe: (on: boolean) => call('viewer.probe', on),
    colormaps: async () => Array.from((await call<any[][]>('viewer.colormaps')) ?? []).map(named<Colormap>(['name', 'gradient'])),
    play: (playing: boolean) => call('viewer.play', playing),
    seek: (instant: number) => call('viewer.seek', instant),
    rate: (perSecond: number) => call('viewer.rate', perSecond),
    removeAnnotation: (id: number) => call('viewer.removeAnnotation', id),
    editAnnotation: (id: number, text: string, colour: number) => call('viewer.editAnnotation', id, text, colour),
    focusAnnotation: (id: number) => call('viewer.focusAnnotation', id),
    exportAnnotations: () => call<string>('viewer.exportAnnotations'),
    picture: () => call<string>('viewer.picture'),
    fullscreen: (on: boolean) => call('viewer.fullscreen', on),
};
