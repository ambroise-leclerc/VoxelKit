import {AnimatePresence, MotionConfig} from 'motion/react';
import {createRoot} from 'react-dom/client';
import './style.css';
import {onFailure, T, toAnnotations, toVolume, viewer} from './bridge';
import {Arrival, Dock, Flash, Help, Island, Timeline, Toasts, tools} from './components/Chrome';
import {Files, Gallery} from './components/Gallery';
import {Inspector} from './components/Inspector';
import {Stage} from './components/Workspace';
import {onPanelsMoved, startGlass} from './glass';
import {currentFrame, get, onFrame, publishFrame, readSettings, set, setTool, takePicture, toast, useStore} from './store';
import {publishRegions} from './vendor/regions.mjs';

// What C++ calls in the page.
globalThis.voxelkit = {
    onFrame: publishFrame,
    /// The numbers of the last frame and the state of the page, for a scenario (docs/CAPTURE.md).
    frame: () => Array.from(currentFrame()),
    state: get, set,
    onVolume: (values) => {
        const volume = toVolume(values);
        set({volume, opening: null, gallery: false, annotations: [], tab: get().tab === 'notes' ? 'look' : get().tab});
        void viewer.settings().then((settings) => settings && set({settings}));
    },
    onAnnotations: (list) => {
        const annotations = toAnnotations(list), before = get().annotations.length;
        set({annotations, ...(annotations.length > before ? {tab: 'notes' as const, inspector: true} : {})});
    },
    // A volume named on the command line comes before the page asked for anything.
    onProgress: (stage: string, fraction: number) => { const {opening} = get(); set({opening: {title: opening?.title ?? '', stage, fraction}}); },
    onError: (message: string) => { set({opening: null, gallery: !get().volume}); toast('error', message); },
};
onFailure((message) => toast('error', message));

const cursors = ['default', 'grab', 'move', 'grabbing', 'crosshair'];
let cursor = 0;
onFrame((frame) => {
    if (frame[T.cursor] !== cursor) { cursor = frame[T.cursor]; document.documentElement.style.cursor = cursors[cursor] ?? 'default'; }
    if (frame[T.tool] !== get().tool) set({tool: frame[T.tool]});
});
setInterval(() => { if (get().volume && !get().gallery) void readSettings(); }, 300);

const keyDown = (e: KeyboardEvent) => {
    if (e.target instanceof HTMLInputElement && e.target.type !== 'range') { if (e.key === 'Escape') e.target.blur(); return; }
    if (e.ctrlKey || e.metaKey || e.altKey) return;
    const s = get();
    if (e.key === 'Escape') {
        if (s.files) set({files: false});
        else if (s.help) set({help: false});
        else if (s.gallery && s.volume) set({gallery: false});
        else if (s.tool) setTool(0);
        else if (s.hidden) set({hidden: false});
        return;
    }
    if (s.gallery || !s.volume) return;
    const frame = currentFrame();
    if (e.code === 'ArrowLeft' || e.code === 'ArrowRight') {
        e.preventDefault();
        const count = frame[T.instants];
        void viewer.play(false);
        void viewer.seek((Math.round(frame[T.instant]) + (e.code === 'ArrowLeft' ? count - 1 : 1)) % count);
        return;
    }
    if (e.repeat) return;
    const tool = tools.findIndex(([, , key]) => `Key${key}` === e.code);
    if (tool >= 0) { setTool(tool); return; }
    const actions: Record<string, () => void> = {
        Space: () => void viewer.play(!(frame[T.playing] > 0)), KeyG: () => set({gallery: true}), KeyP: () => void takePicture(), KeyH: () => set({help: !s.help}), KeyI: () => set({inspector: !s.inspector}),
        Tab: () => set({hidden: !s.hidden}), KeyF: () => { set({fullscreen: !s.fullscreen}); void viewer.fullscreen(!s.fullscreen); },
        Digit1: () => set({layout: 'four'}), Digit2: () => set({layout: 'space'}), Digit3: () => set({layout: 'cuts'}), Digit4: () => set({layout: 'probe'}), Delete: () => { if (frame[T.selected]) void viewer.removeAnnotation(frame[T.selected]); },
    };
    if (actions[e.code]) { e.preventDefault(); actions[e.code](); }
};
addEventListener('keydown', keyDown);
addEventListener('contextmenu', (e) => e.preventDefault());
addEventListener('dragover', (e) => e.preventDefault());

function App() {
    const gallery = useStore((s) => s.gallery), hidden = useStore((s) => s.hidden), volume = useStore((s) => s.volume), inspector = useStore((s) => s.inspector), opening = useStore((s) => s.opening);
    const ready = Boolean(volume) && !gallery && !opening, chrome = ready && !hidden;
    return <MotionConfig reducedMotion="user">
        {ready && <Stage />}
        <AnimatePresence>{chrome && <Island key="island" />}</AnimatePresence>
        <AnimatePresence>{chrome && <Dock key="dock" />}</AnimatePresence>
        <AnimatePresence>{chrome && inspector && <Inspector key="inspector" />}</AnimatePresence>
        <AnimatePresence>{chrome && <Timeline key="timeline" />}</AnimatePresence>
        <AnimatePresence>{gallery && !opening && <Gallery key="gallery" />}</AnimatePresence>
        <Arrival /><Files /><Help /><Toasts /><Flash />
    </MotionConfig>;
}

const start = async () => {
    await globalThis.webFront.ready;
    const [device, sources, colormaps] = await Promise.all([viewer.attach(), viewer.catalogue(), viewer.colormaps()]);
    set({colormaps});
    set({device: device ?? '', sources});
    const regions = publishRegions(globalThis.webFront, {onError: (error) => console.warn(error)});
    onPanelsMoved(() => regions.refresh());
    startGlass();
};
createRoot(document.getElementById('root') ?? document.body.appendChild(document.createElement('div'))).render(<App />);
void start();
