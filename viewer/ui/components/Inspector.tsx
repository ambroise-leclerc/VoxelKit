import {AnimatePresence, motion} from 'motion/react';
import {useEffect, useRef, useState} from 'react';
import {type Annotation, type Settings, viewer} from '../bridge';
import {Grip, Panel, spring} from '../glass';
import {t} from '../i18n';
import {Icon, Mark} from '../icons';
import type {Box} from '../panels';
import {area, change, detach, dock, get, length, number, open, preset, set, toast, useStore, type Tab} from '../store';
import {inks, viewNames, viewTints} from './Workspace';

/// The colormaps of the engine: one is chosen, and the name of the one under the pointer is read.
function Colormaps({label, value, onChange}: {label: string; value: number; onChange: (row: number) => void}) {
    const maps = useStore((s) => s.colormaps);
    const [over, setOver] = useState(-1);
    return <>
        <h3 className="with-name">{label}<b>{maps[over < 0 ? value : over]?.name}</b></h3>
        <div className="palettes" onPointerLeave={() => setOver(-1)}>{maps.map((map, row) =>
            <button key={row} className={row === value ? 'on' : ''} style={{background: map.gradient}} onPointerEnter={() => setOver(row)} onClick={() => onChange(row)} aria-label={map.name} />)}</div>
    </>;
}
function Slider({label, value, low, high, step = 0.01, text, onChange}: {label: string; value: number; low: number; high: number; step?: number; text?: string; onChange: (v: number) => void}) {
    const part = Math.min(1, Math.max(0, (value - low) / (high - low)));
    return <label className="slider">
        <span>{label}</span><b>{text ?? number(value)}</b>
        <input type="range" min={low} max={high} step={step} value={value} style={{'--part': part} as React.CSSProperties} onChange={(e) => onChange(Number(e.target.value))} />
    </label>;
}
function Choice<V extends number | string>({value, options, onChange}: {value: V; options: [V, string][]; onChange: (v: V) => void}) {
    return <div className="choice">{options.map(([option, label]) =>
        <button key={String(option)} className={option === value ? 'on' : ''} onClick={() => onChange(option)}>
            {option === value && <motion.i layoutId={`choice-${options.map((o) => o[0]).join('-')}`} transition={spring} />}<span>{label}</span>
        </button>)}</div>;
}
function Toggle({label, value, onChange}: {label: string; value: boolean; onChange: (v: boolean) => void}) {
    return <button className={`toggle ${value ? 'on' : ''}`} onClick={() => onChange(!value)}><span>{label}</span><i><motion.b layout transition={spring} /></i></button>;
}

/// The histogram of the volume, and over it the window: its two ends are dragged, or the whole of it.
function Histogram() {
    const histogram = useStore((s) => s.volume?.histogram), low = useStore((s) => s.settings.low), high = useStore((s) => s.settings.high), gradient = useStore((s) => s.colormaps[s.settings.slicePalette]?.gradient);
    const volume = useStore((s) => s.volume);
    const canvas = useRef<HTMLCanvasElement>(null), host = useRef<HTMLDivElement>(null);
    // A window that is a sliver of the whole range is shown with what surrounds it, not lost at one end: the part of the range that
    // is drawn follows it, between two gestures.
    const [zoom, setZoom] = useState<[number, number]>([0, 1]), dragging = useRef(false);
    useEffect(() => {
        if (dragging.current) return;
        const span = high - low, [a, b] = zoom, shown = b - a;
        if (low >= a && high <= b && span > shown * 0.12 && (span < shown * 0.8 || shown >= 1)) return;
        const next: [number, number] = span > 0.3 ? [0, 1] : [Math.max(0, low - span * 0.8), Math.min(1, high + span * 2.2)];
        if (Math.abs(next[0] - a) > 1e-4 || Math.abs(next[1] - b) > 1e-4) setZoom(next);
    }, [low, high, zoom]);
    useEffect(() => {
        const c = canvas.current, context = c?.getContext('2d');
        if (!c || !context || !histogram) return;
        const ratio = devicePixelRatio || 1, w = c.clientWidth * ratio, h = c.clientHeight * ratio;
        c.width = w; c.height = h;
        context.clearRect(0, 0, w, h);
        const most = Math.max(1e-9, ...histogram.slice(1));  // the first bar is often the empty space around the subject
        context.beginPath();
        context.moveTo(0, h);
        const [a, b] = zoom, bars = histogram.length;
        for (let i = Math.max(0, Math.floor(a * bars) - 1); i < Math.min(bars, Math.ceil(b * bars) + 1); ++i) {
            const y = h - Math.min(1, Math.log1p(400 * histogram[i] / most) / Math.log(401)) * (h - 4);
            context.lineTo((i / bars - a) / (b - a) * w, y);
            context.lineTo(((i + 1) / bars - a) / (b - a) * w, y);
        }
        context.lineTo(w, h);
        const fill = context.createLinearGradient(0, 0, 0, h);
        fill.addColorStop(0, 'rgba(255,255,255,.55)');
        fill.addColorStop(1, 'rgba(255,255,255,.08)');
        context.fillStyle = fill;
        context.fill();
    }, [histogram, zoom]);
    const drag = (what: 'low' | 'high' | 'both') => (e: React.PointerEvent) => {
        e.preventDefault(); e.stopPropagation();
        const width = (host.current?.clientWidth ?? 1) / (zoom[1] - zoom[0]), from = e.clientX, was = {low: get().settings.low, high: get().settings.high};
        dragging.current = true;
        const move = (m: PointerEvent) => {
            const by = (m.clientX - from) / width;
            if (what === 'low') change({low: Math.min(was.low + by, was.high - 0.004)});
            else if (what === 'high') change({high: Math.max(was.high + by, was.low + 0.004)});
            else change({low: was.low + by, high: was.high + by});
        };
        const up = () => { removeEventListener('pointermove', move); removeEventListener('pointerup', up); dragging.current = false; setZoom((z) => [z[0], z[1]]); };
        addEventListener('pointermove', move); addEventListener('pointerup', up);
    };
    const inside = (v: number) => Math.min(1, Math.max(0, (v - zoom[0]) / (zoom[1] - zoom[0])));
    const l = inside(low), h = inside(high);
    const real = (part: number) => volume ? number(volume.lowest + part * (volume.highest - volume.lowest)) : '';
    return <div className="histogram" ref={host}>
        <canvas ref={canvas} />
        <div className="range" style={{left: `${l * 100}%`, width: `${(h - l) * 100}%`, background: gradient}} onPointerDown={drag('both')}>
            <i className="low" onPointerDown={drag('low')} /><i className="high" onPointerDown={drag('high')} />
        </div>
        <div className="ends"><span>{real(low)}</span><span>{real(high)}</span></div>
    </div>;
}

function Look() {
    const s = useStore((state) => state.settings);
    return <>
        <h3>{t('Presets')}</h3>
        <div className="presets">
            {([['scanner', 'Scanner'], ['angio', 'Angiography'], ['volume', 'Volume'], ['surface', 'Surface']] as const).map(([name, label]) =>
                <motion.button key={name} whileHover={{y: -2}} whileTap={{scale: 0.95}} onClick={() => void preset(name)}><i className={`preset ${name}`} />{t(label)}</motion.button>)}
        </div>
        <h3>{t('Window')}</h3>
        <Histogram />
        <Slider label={t('Contrast')} value={s.gamma} low={0.3} high={3} onChange={(gamma) => change({gamma})} />
        <Colormaps label={t('Colormap of the cuts')} value={s.slicePalette} onChange={(slicePalette) => change({slicePalette})} />
        <Colormaps label={t('Colormap in space')} value={s.palette} onChange={(palette) => change({palette})} />
        <h3>{t('In space')}</h3>
        <Choice value={s.render} options={[[0, t('Density')], [1, t('Brightest')], [2, t('Surface')]]} onChange={(render) => change({render})} />
        {s.render === 0 && <Slider label={t('Opacity')} value={Math.log10(s.density)} low={-1.3} high={1.3} text={number(s.density)} onChange={(v) => change({density: 10 ** v})} />}
        {s.render === 2 && <Slider label={t('Level')} value={s.surface} low={0.02} high={0.98} onChange={(surface) => change({surface})} />}
        {s.render !== 1 && <Slider label={t('Relief')} value={s.shade} low={0} high={1} onChange={(shade) => change({shade})} />}
        <Choice value={s.clip} options={[[0, t('Whole')], [1, t('Cut open')], [2, t('Slab only')]]} onChange={(clip) => change({clip})} />
        <Toggle label={t('Show the cuts in space')} value={s.planes} onChange={(planes) => change({planes})} />
    </>;
}

function Cuts() {
    const s = useStore((state) => state.settings), volume = useStore((state) => state.volume);
    if (!volume) return null;
    const most = Math.hypot(volume.extentX, volume.extentY, volume.extentZ) * 0.5;
    const probing = useStore((state) => state.layout === 'probe');
    const all: [keyof Settings, keyof Settings][] = [['thicknessA', 'modeA'], ['thicknessB', 'modeB'], ['thicknessC', 'modeC']], keys = probing ? all.slice(0, 1) : all;
    return <>
        {keys.map(([thickness, mode], cut) => {
            const value = s[thickness] as number;
            return <section key={cut} className="cut" style={{'--tint': viewTints[cut + 1]} as React.CSSProperties}>
                <h3><i />{t(probing ? 'Probe' : viewNames[cut + 1])}</h3>
                <Slider label={t('Thickness')} value={Math.sqrt(value / most)} low={0} high={1} step={0.002} text={value > 0 ? length(value, volume.unit) : t('one sample')}
                    onChange={(v) => change({[thickness]: most * v * v})} />
                <Choice value={s[mode] as number} options={[[0, t('Mean')], [1, t('Brightest')], [2, t('Darkest')]]} onChange={(v) => change({[mode]: v})} />
            </section>;
        })}
        <h3>{t('Views')}</h3>
        <div className="buttons wrap">
            {([['reset', 'Reset'], ['fit', 'Fit'], ['front', 'Front'], ['side', 'Side'], ['top', 'Top']] as const).map(([name, label]) =>
                <button key={name} onClick={() => void viewer.viewpoint(name)}>{t(label)}</button>)}
        </div>
        {volume.instants > 1 && <Toggle label={t('Blend between instants')} value={s.smooth} onChange={(smooth) => change({smooth})} />}
    </>;
}

function Curve({values, colour}: {values: number[]; colour: string}) {
    const low = Math.min(...values), high = Math.max(...values), span = high - low || 1;
    const points = values.map((v, i) => `${(i / Math.max(1, values.length - 1) * 100).toFixed(2)},${(26 - (v - low) / span * 24).toFixed(2)}`).join(' ');
    return <div className="curve">
        <svg viewBox="0 0 100 28" preserveAspectRatio="none"><polyline points={points} fill="none" stroke={colour} strokeWidth="1.6" vectorEffect="non-scaling-stroke" strokeLinejoin="round" /></svg>
        <span>{number(low)} – {number(high)} · {t('over time')}</span>
    </div>;
}
const kinds = ['mark', 'distance', 'note', 'ellipse', 'outline'];
function Note({note, unit}: {note: Annotation; unit: string}) {
    const ink = inks[note.colour % inks.length];
    const measured = note.kind === 1 || note.kind === 2 ? `${t('length')} ${length(note.value, unit)}` : note.kind >= 3 ? `${t('area')} ${area(note.value, unit)}` : '';
    return <motion.li layout initial={{opacity: 0, y: 10}} animate={{opacity: 1, y: 0}} exit={{opacity: 0, scale: 0.94}} transition={spring} style={{'--ink': ink} as React.CSSProperties}>
        <div className="note-head">
            <button className="note-kind" onClick={() => void viewer.editAnnotation(note.id, note.text, (note.colour + 1) % 5)} title={t('Colours')}><Icon name={kinds[note.kind]} size={17} /></button>
            <input defaultValue={note.text} placeholder={t('A few words…')} maxLength={120} onChange={(e) => void viewer.editAnnotation(note.id, e.target.value, note.colour)} />
            <button onClick={() => void viewer.focusAnnotation(note.id)} title={t('Fit')}><Icon name="target" size={17} /></button>
            <button onClick={() => void viewer.removeAnnotation(note.id)} title={t('Remove')}><Icon name="trash" size={17} /></button>
        </div>
        <div className="note-facts">
            {measured && <span>{measured}</span>}
            {note.samples > 0 && <span>{note.samples > 1 ? `${t('mean')} ${number(note.mean)} ± ${number(note.deviation)}` : `${t('value')} ${number(note.mean)}`}</span>}
            {note.samples > 1 && <span>{number(note.lowest)} – {number(note.highest)} · {note.samples} {t('samples')}</span>}
        </div>
        {note.curve.length > 1 && note.samples > 0 && <Curve values={note.curve} colour={ink} />}
    </motion.li>;
}
function Notes() {
    const notes = useStore((s) => s.annotations), unit = useStore((s) => s.volume?.unit ?? '');
    const save = async () => { const path = await viewer.exportAnnotations(); if (path) toast('picture', `${t('Annotations saved')} · ${path}`); };
    return <>
        {notes.length === 0 && <p className="empty">{t('No annotation yet. Pick a tool and draw on a cut.')}</p>}
        <ul className="notes"><AnimatePresence initial={false}>{notes.map((note) => <Note key={note.id} note={note} unit={unit} />)}</AnimatePresence></ul>
        {notes.length > 0 && <div className="buttons">
            <button onClick={() => void save()}><Icon name="save" size={16} />{t('Export')}</button>
            <button onClick={() => void viewer.removeAnnotation(0)}><Icon name="trash" size={16} />{t('Remove all')}</button>
        </div>}
    </>;
}

function Facts() {
    const v = useStore((s) => s.volume), device = useStore((s) => s.device);
    if (!v) return null;
    const rows: [string, string][] = [
        [t('Size'), `${v.sizeX} × ${v.sizeY} × ${v.sizeZ}${v.instants > 1 ? ` × ${v.instants} ${t('instants')}` : ''}`],
        [t('Spacing'), v.sector ? t('Scan sector, redrawn in space') : [v.spacingX, v.spacingY, v.spacingZ].map((s) => length(s, v.unit)).join(' × ')],
        [t('Extent'), [v.extentX, v.extentY, v.extentZ].map((s) => length(s, v.unit)).join(' × ')],
        [t('Samples'), v.sample], [t('Values'), `${number(v.lowest)} – ${number(v.highest)}`], [t('Format'), v.format],
        [t('Memory'), `${(v.bytes / 2 ** 20).toFixed(v.bytes < 2 ** 30 ? 0 : 1)} MiB`],
        ...(v.reducedBy > 1 ? [[t('Shown at'), `1/${v.reducedBy} ${t('of its samples')}`] as [string, string]] : []),
        ...(v.credit ? [[t('Source'), v.credit] as [string, string]] : []), [t('Graphics card'), device],
    ];
    return <>
        <dl className="facts">{rows.map(([name, value]) => <div key={name}><dt>{name}</dt><dd>{value}</dd></div>)}</dl>
        {v.datasets.length > 1 && <><h3>{t('Other volumes of this file')}</h3>
            <div className="buttons wrap">{v.datasets.map((dataset) => <button key={dataset} onClick={() => open(v.source, v.name, dataset)}>{dataset}</button>)}</div></>}
        {v.facts.length > 0 && <dl className="facts small">{v.facts.map(([name, value], i) => <div key={i}><dt>{name}</dt><dd title={value}>{value}</dd></div>)}</dl>}
    </>;
}

const tabs: [Tab, string][] = [['look', 'Look'], ['cuts', 'Cuts'], ['notes', 'Notes'], ['facts', 'Facts']];
function Sheets() {
    const tab = useStore((s) => s.tab), count = useStore((s) => s.annotations.length);
    return <>
        <nav className="tabs">{tabs.map(([name, label]) =>
            <button key={name} className={tab === name ? 'on' : ''} onClick={() => set({tab: name})}>
                {tab === name && <motion.i layoutId="tab" transition={spring} />}<span>{t(label)}{name === 'notes' && count > 0 && <sup>{count}</sup>}</span>
            </button>)}</nav>
        <div className="sheet">
            <AnimatePresence mode="wait" initial={false}>
                <motion.div key={tab} initial={{opacity: 0, y: 8}} animate={{opacity: 1, y: 0}} exit={{opacity: 0, y: -6}} transition={{duration: 0.16}}>
                    {tab === 'look' ? <Look /> : tab === 'cuts' ? <Cuts /> : tab === 'notes' ? <Notes /> : <Facts />}
                </motion.div>
            </AnimatePresence>
        </div>
    </>;
}
/// The inspector in the window: a panel that moves, and that leaves for a window of its own where the system makes one.
export function Inspector({box}: {box: Box}) {
    const detaches = useStore((s) => s.detaches);
    return <Panel name="inspector" box={box} sized="both" radius={26} className="inspector">
        <header className="panel-head">
            <Grip name="inspector" upright /><b>{t('Inspector')}</b>
            {detaches && <button onClick={() => detach('inspector')} title={t('Detach in its own window')} aria-label={t('Detach in its own window')}><Icon name="detach" size={17} /></button>}
            <button onClick={() => set({inspector: false})} title={t('Close')} aria-label={t('Close')}><Icon name="close" size={17} /></button>
        </header>
        <Sheets />
    </Panel>;
}
/// The inspector alone, in its own window: it takes all of it.
export function InspectorWindow() {
    const name = useStore((s) => s.volume?.name ?? '');
    return <div className="inspector alone">
        <header className="panel-head">
            <span className="brand-mark"><Mark size={22} /></span><b>{name || t('Inspector')}</b>
            <button onClick={() => dock('inspector')} title={t('Put back in the window')} aria-label={t('Put back in the window')}><Icon name="attach" size={17} /></button>
        </header>
        <Sheets />
    </div>;
}
