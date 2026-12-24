import {AnimatePresence, MotionConfig} from 'motion/react';
import {createRoot} from 'react-dom/client';
import './style.css';
import {onFailure, T, toAnnotations, toVolume, viewer} from './bridge';
import {Arrival, Dock, Flash, Help, HelpSheet, Island, Preferences, SnapHint, Timeline, Toasts, toggleInspector, tools} from './components/Chrome';
import {Files, Gallery} from './components/Gallery';
import {Inspector, InspectorWindow} from './components/Inspector';
import {Stage} from './components/Workspace';
import {onPanelsMoved, startGlass, useArrangement} from './glass';
import {speak, t} from './i18n';
import {Icon, Mark} from './icons';
import {currentFrame, dock, docked, get, hear, onFrame, publishFrame, readSettings, remember, role, sayEverything, set, setTool, takePicture, toast, useStore} from './store';
import {publishRegions} from './vendor/regions.mjs';

// What C++ calls in the page.
globalThis.voxelkit = {
    onFrame: publishFrame,
    /// The numbers of the last frame and the state of the page, for a scenario (docs/CAPTURE.md).
    frame: () => Array.from(currentFrame()),
    state: get, set,
    onVolume: (values) => {
        const volume = toVolume(values);
        set({volume, opening: null, gallery: false, annotations: [], ...(role === 'main' ? {tab: get().tab === 'notes' ? 'look' as const : get().tab} : {})});
        void viewer.settings().then((settings) => settings && set({settings}));
    },
    onAnnotations: (list) => {
        const annotations = toAnnotations(list), before = get().annotations.length;
        set({annotations, ...(annotations.length > before && role === 'main' ? {tab: 'notes' as const, inspector: true} : {})});
    },
    // A volume named on the command line comes before the page asked for anything.
    onProgress: (stage: string, fraction: number) => { const {opening} = get(); set({opening: {title: opening?.title ?? '', stage, fraction}}); },
    onError: (message: string) => { set({opening: null, gallery: !get().volume}); if (role === 'main') toast('error', message); },
    // The panels that have a window of their own: what the pages share, and the panel whose window closed.
    onShared: hear,
    onJoined: sayEverything,
    onDocked: docked,
};
onFailure((message) => toast('error', message));
speak(get().language);
document.documentElement.dataset.role = role;

const cursors = ['default', 'grab', 'move', 'grabbing', 'crosshair'];
let cursor = 0;
onFrame((frame) => {
    if (frame[T.cursor] !== cursor) { cursor = frame[T.cursor]; document.documentElement.style.cursor = cursors[cursor] ?? 'default'; }
    if (frame[T.tool] !== get().tool) set({tool: frame[T.tool]});
});
setInterval(() => { if (get().volume && !get().gallery) void readSettings(); }, 300);

const keyDown = (e: KeyboardEvent) => {
    if (e.target instanceof HTMLInputElement && e.target.type !== 'range') { if (e.key === 'Escape') e.target.blur(); return; }
    if (e.ctrlKey || e.metaKey || e.altKey || role !== 'main') return;
    const s = get();
    if (e.key === 'Escape') {
        if (s.files) set({files: false});
        else if (s.help) set({help: false});
        else if (s.preferences) set({preferences: false});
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
        Space: () => void viewer.play(!(frame[T.playing] > 0)), KeyG: () => set({gallery: true, preferences: false}), KeyP: () => void takePicture(),
        KeyH: () => { if (s.detached.help) dock('help'); else set({help: !s.help}); }, KeyI: () => toggleInspector(s.inspector, s.detached.inspector),
        Tab: () => set({hidden: !s.hidden, preferences: false}), KeyF: () => { set({fullscreen: !s.fullscreen}); void viewer.fullscreen(!s.fullscreen); },
        Digit1: () => set({layout: 'four'}), Digit2: () => set({layout: 'space'}), Digit3: () => set({layout: 'cuts'}), Digit4: () => set({layout: 'probe'}), Delete: () => { if (frame[T.selected]) void viewer.removeAnnotation(frame[T.selected]); },
    };
    if (actions[e.code]) { e.preventDefault(); actions[e.code](); }
};
addEventListener('keydown', keyDown);
addEventListener('contextmenu', (e) => e.preventDefault());
addEventListener('dragover', (e) => e.preventDefault());

function App() {
    const gallery = useStore((s) => s.gallery), hidden = useStore((s) => s.hidden), volume = useStore((s) => s.volume), opening = useStore((s) => s.opening);
    const inspector = useStore((s) => s.inspector && !s.detached.inspector), preferences = useStore((s) => s.preferences);
    const timed = (volume?.instants ?? 1) > 1, {boxes, inset, edge} = useArrangement(timed);
    const ready = Boolean(volume) && !gallery && !opening, chrome = ready && !hidden;
    return <MotionConfig reducedMotion="user">
        {ready && <Stage inset={inset} />}
        <SnapHint edge={chrome ? edge : null} />
        <AnimatePresence>{chrome && <Island key="island" box={boxes.island} />}</AnimatePresence>
        <AnimatePresence>{chrome && <Dock key="dock" box={boxes.dock} />}</AnimatePresence>
        <AnimatePresence>{chrome && inspector && <Inspector key="inspector" box={boxes.inspector} />}</AnimatePresence>
        <AnimatePresence>{chrome && timed && <Timeline key="timeline" box={boxes.timeline} />}</AnimatePresence>
        <AnimatePresence>{chrome && preferences && <Preferences key="preferences" island={boxes.island} />}</AnimatePresence>
        <AnimatePresence>{gallery && !opening && <Gallery key="gallery" />}</AnimatePresence>
        <Arrival /><Files /><Help /><Toasts /><Flash />
    </MotionConfig>;
}

/// The page of a panel that has a window of its own: that panel, and nothing of the scene.
function Alone() {
    useStore((s) => s.language);
    return <MotionConfig reducedMotion="user">
        {role === 'inspector' ? <InspectorWindow /> : <div className="help alone">
            <header className="panel-head">
                <span className="brand-mark"><Mark size={22} /></span><b>{t('Help')}</b>
                <button onClick={() => dock('help')} title={t('Put back in the window')} aria-label={t('Put back in the window')}><Icon name="attach" size={17} /></button>
            </header>
            <div className="help-sheet"><HelpSheet /></div>
        </div>}
        <Toasts />
    </MotionConfig>;
}

const start = async () => {
    await globalThis.webFront.ready;
    if (role !== 'main') {
        // What is kept first, then the engine: the page of the window answers with what the pages share now.
        await remember();
        const [device, colormaps] = await Promise.all([viewer.join(), viewer.colormaps()]);
        set({device: device ?? '', colormaps});
        return;
    }
    const [device, sources, colormaps, detaches] = await Promise.all([viewer.attach(), viewer.catalogue(), viewer.colormaps(), viewer.detaches(), remember()]);
    set({colormaps, detaches});
    set({device: device ?? '', sources});
    const regions = publishRegions(globalThis.webFront, {onError: (error) => console.warn(error)});
    onPanelsMoved(() => regions.refresh());
    startGlass();
};
createRoot(document.getElementById('root') ?? document.body.appendChild(document.createElement('div'))).render(role === 'main' ? <App /> : <Alone />);
void start();
