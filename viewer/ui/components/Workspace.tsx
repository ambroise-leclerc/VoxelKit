import {motion} from 'motion/react';
import {useEffect, useMemo, useRef, useState} from 'react';
import {T} from '../bridge';
import {soft, viewPlace} from '../glass';
import {t} from '../i18n';
import {Icon} from '../icons';
import {area, change, get, length, number, onFrame, set, useStore, type Layout} from '../store';

export const viewNames = ['Space', 'Axial', 'Coronal', 'Sagittal'];
export const viewTints = ['#5cccff', '#ff7366', '#66eb94', '#859eff'];
export const inks = ['#ffcc40', '#59e6ff', '#ff739e', '#99ff80', '#c79eff', '#ffffff'];
const thicknessKeys = ['thicknessA', 'thicknessB', 'thicknessC'] as const;

interface Box { x: number; y: number; w: number; h: number }
const nothing: Box = {x: 0, y: 0, w: 0, h: 0};
/// Where each of the four views is, in a stage of this size.
const arrange = (layout: Layout, main: number, W: number, H: number): Box[] => {
    const g = 10, boxes: Box[] = [nothing, nothing, nothing, nothing];
    if (layout === 'four') {
        const w = (W - g) / 2, h = (H - g) / 2;
        return [{x: 0, y: 0, w, h}, {x: w + g, y: 0, w, h}, {x: 0, y: h + g, w, h}, {x: w + g, y: h + g, w, h}];
    }
    if (layout === 'probe') {
        // The probe: the volume takes most of the stage, and the one cut it makes is beside it.
        const side = Math.max(260, Math.min(W * 0.34, 560));
        boxes[0] = {x: 0, y: 0, w: W - side - g, h: H};
        boxes[1] = {x: W - side, y: 0, w: side, h: H};
        for (const cut of [2, 3]) boxes[cut] = {x: W - side / 2, y: H / 2, w: 0, h: 0};
        return boxes;
    }
    if (layout === 'cuts') {
        const w = (W - 2 * g) / 3;
        for (let cut = 1; cut <= 3; ++cut) boxes[cut] = {x: (cut - 1) * (w + g), y: 0, w, h: H};
        boxes[0] = {x: W / 2, y: H / 2, w: 0, h: 0};
        return boxes;
    }
    const first = layout === 'space' ? 0 : main, side = Math.max(220, Math.min(W * 0.3, 460)), h = (H - 2 * g) / 3;
    boxes[first] = {x: 0, y: 0, w: W - side - g, h: H};
    [0, 1, 2, 3].filter((view) => view !== first).forEach((view, row) => { boxes[view] = {x: W - side, y: row * (h + g), w: side, h}; });
    return boxes;
};

/// A length that reads well for a bar of about this many units.
const round = (about: number) => {
    const power = 10 ** Math.floor(Math.log10(about)), lead = about / power;
    return (lead >= 5 ? 5 : lead >= 2 ? 2 : 1) * power;
};

function View({view, box}: {view: number; box: Box}) {
    const unit = useStore((s) => s.volume?.unit ?? ''), thickness = useStore((s) => view ? s.settings[thicknessKeys[view - 1]] : 0);
    const layout = useStore((s) => s.layout), main = useStore((s) => s.main);
    const bar = useRef<HTMLDivElement>(null), barText = useRef<HTMLSpanElement>(null), probe = useRef<HTMLDivElement>(null);
    useEffect(() => onFrame((frame) => {
        if (view && bar.current && barText.current) {
            const scale = frame[T.scaleA + view - 1];  // units for one CSS pixel
            const units = round(scale * 110);
            bar.current.style.width = `${units / scale}px`;
            barText.current.textContent = length(units, unit, 2);
        }
        if (probe.current) {
            const on = frame[T.hoverView] === view && frame[T.hoverValid] > 0;
            probe.current.style.opacity = on ? '1' : '0';
            if (on) probe.current.textContent = `${number(frame[T.hoverValue])}   ·   ${frame[T.hoverI]}, ${frame[T.hoverJ]}, ${frame[T.hoverK]}`;
        }
    }), [view, unit]);
    const probing = layout === 'probe', big = (layout === 'space' && view === 0) || (layout === 'cut' && view === main) || probing;
    const grow = () => {
        if (big) set({layout: 'four'});
        else if (view === 0) set({layout: 'space'});
        else set({layout: 'cut', main: view});
    };
    const shown = box.w > 40;
    return <motion.div className="view" ref={viewPlace(view)} initial={false} animate={{left: box.x, top: box.y, width: box.w, height: box.h, opacity: shown ? 1 : 0}} transition={soft}
        style={{'--tint': viewTints[view]} as React.CSSProperties}>
        {shown && <>
            <div className="view-head" data-webfront-region="">
                <i />{t(probing && view === 1 ? 'Probe' : viewNames[view])}
                {view > 0 && thickness > 0 && <button className="chip" title={t('Thickness')} onClick={() => change({[thicknessKeys[view - 1]]: 0})}>{length(thickness, unit, 2)}</button>}
            </div>
            <button className="view-grow" data-webfront-region="" onClick={grow} title={t(big ? 'Four views' : view === 0 ? 'Space first' : 'One cut first')}><Icon name={big ? 'four' : 'grow'} size={16} /></button>
            {probing && view === 0 && <div className="hint">{t('Drag the centre to slide the cut, the white handle to tilt it, the ring to turn it')}</div>}
            {view > 0 && <div className="scale"><div ref={bar} /><span ref={barText} /></div>}
            <div className="probe" ref={probe} />
        </>}
    </motion.div>;
}

/// The texts of the annotations, where the engine says their anchors are.
function Labels() {
    const host = useRef<HTMLDivElement>(null);
    useEffect(() => onFrame((frame) => {
        const element = host.current;
        if (!element) return;
        const {annotations, volume} = get(), unit = volume?.unit ?? '', count = Math.max(0, Math.floor((frame.length - T.labels) / 5));
        while (element.children.length < count) element.appendChild(document.createElement('div'));
        for (let n = 0; n < element.children.length; ++n) {
            const label = element.children[n] as HTMLElement, at = T.labels + n * 5;
            const note = n < count ? annotations.find((a) => a.id === frame[at + 3]) : undefined;
            if (!note) { label.style.display = 'none'; continue; }
            const measured = note.kind === 1 ? length(note.value, unit) : note.kind >= 3 ? area(note.value, unit) : note.kind === 0 && note.samples > 0 ? number(note.mean) : '';
            const text = [note.text, measured].filter(Boolean).join('  ·  ');
            label.style.display = text ? '' : 'none';
            label.textContent = text;
            label.style.transform = `translate(${frame[at] + 12}px, ${frame[at + 1] - 26}px)`;
            label.style.setProperty('--ink', inks[note.colour % inks.length]);
            label.classList.toggle('on', frame[T.selected] === note.id);
        }
    }), []);
    return <div className="labels" ref={host} />;
}

/// The views, in what the panels leave them: `inset` is the room the panels took against each edge of the window.
export function Stage({inset}: {inset: {l: number; t: number; r: number; b: number}}) {
    const layout = useStore((s) => s.layout), main = useStore((s) => s.main), hidden = useStore((s) => s.hidden);
    const [size, setSize] = useState({w: innerWidth, h: innerHeight});
    useEffect(() => { const resized = () => setSize({w: innerWidth, h: innerHeight}); addEventListener('resize', resized); return () => removeEventListener('resize', resized); }, []);
    const room = hidden ? {l: 12, t: 12, r: 12, b: 12} : inset;
    const W = Math.max(200, size.w - room.l - room.r), H = Math.max(160, size.h - room.t - room.b);
    const boxes = useMemo(() => arrange(layout, main, W, H), [layout, main, W, H]);
    return <>
        <motion.div className="stage" initial={false} animate={{left: room.l, top: room.t, width: W, height: H}} transition={soft}>
            {boxes.map((box, view) => <View key={view} view={view} box={box} />)}
        </motion.div>
        <Labels />
    </>;
}
