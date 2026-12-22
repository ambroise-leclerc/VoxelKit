import {AnimatePresence, motion} from 'motion/react';
import {useEffect, useRef} from 'react';
import {T, viewer} from '../bridge';
import {Glass, soft, spring} from '../glass';
import {t} from '../i18n';
import {Icon, Mark} from '../icons';
import {length, onFrame, set, setTool, takePicture, useStore, type Layout} from '../store';

export const tools: [string, string, string][] = [
    ['navigate', 'Navigate', 'V'], ['window', 'Window', 'W'], ['mark', 'Mark', 'M'], ['distance', 'Distance', 'D'], ['note', 'Note', 'N'], ['ellipse', 'Ellipse', 'E'],
    ['outline', 'Outline', 'O'], ['turn', 'Turn the cuts', 'R'],
];
const layouts: [Layout, string, string][] = [['four', 'four', 'Four views'], ['space', 'space', 'Space first'], ['cuts', 'cuts', 'Three cuts'], ['probe', 'probe', 'Probe']];

export function Island() {
    const volume = useStore((s) => s.volume), layout = useStore((s) => s.layout), inspector = useStore((s) => s.inspector), fullscreen = useStore((s) => s.fullscreen);
    const rate = useRef<HTMLSpanElement>(null);
    useEffect(() => onFrame((frame) => {
        if (rate.current) rate.current.textContent = frame[T.fps] > 0.5 ? `${Math.round(frame[T.fps])} fps` : '';
    }), []);
    if (!volume) return null;
    const size = `${volume.sizeX} × ${volume.sizeY} × ${volume.sizeZ}${volume.instants > 1 ? ` × ${volume.instants}` : ''}`;
    return <Glass radius={23} className="island" initial={{y: -70, opacity: 0}} animate={{y: 0, opacity: 1}} exit={{y: -70, opacity: 0}} transition={soft}>
        <button className="brand" onClick={() => set({gallery: true})} title={t('Gallery')}><Mark size={26} /></button>
        <div className="island-name"><b>{volume.name}</b><span className="dim">{size}{volume.sector ? '' : ` · ${length(volume.spacingX, volume.unit, 3)}`}</span></div>
        <span className="dim rate" ref={rate} />
        <div className="group">{layouts.map(([name, icon, label]) =>
            <button key={name} className={`tool ${layout === name || (name === 'space' && layout === 'cut') ? 'on' : ''}`} onClick={() => set({layout: name})} data-tip={t(label)}><Icon name={icon} /></button>)}</div>
        <div className="group">
            <button className="tool" onClick={() => void takePicture()} data-tip={`${t('Picture')} · P`}><Icon name="picture" /></button>
            <button className="tool" onClick={() => { set({fullscreen: !fullscreen}); void viewer.fullscreen(!fullscreen); }} data-tip={`${t('Full screen')} · F`}><Icon name="full" /></button>
            <button className="tool" onClick={() => set({help: true})} data-tip={`${t('Help')} · H`}><Icon name="help" /></button>
            <button className={`tool ${inspector ? 'on' : ''}`} onClick={() => set({inspector: !inspector})} data-tip={`${t('Panel')} · I`}><Icon name="panel" /></button>
        </div>
    </Glass>;
}

export function Dock() {
    const tool = useStore((s) => s.tool);
    return <Glass radius={24} className="dock" initial={{x: -90, opacity: 0}} animate={{x: 0, opacity: 1}} exit={{x: -90, opacity: 0}} transition={soft}>
        {tools.map(([icon, label, key], n) =>
            <motion.button key={icon} className={`tool ${tool === n ? 'on' : ''} ${n === 2 || n === 7 ? 'apart' : ''}`} whileHover={{scale: 1.1}} whileTap={{scale: 0.9}} onClick={() => setTool(n)} data-tip={`${t(label)} · ${key}`} data-side="right">
                {tool === n && <motion.i layoutId="tool" transition={spring} />}<Icon name={icon} size={22} />
            </motion.button>)}
    </Glass>;
}

const rates = [1, 2, 4, 8, 12, 16, 24, 30, 60];
export function Timeline() {
    const volume = useStore((s) => s.volume), inspector = useStore((s) => s.inspector);
    const slider = useRef<HTMLInputElement>(null), text = useRef<HTMLSpanElement>(null), pace = useRef<HTMLSpanElement>(null), button = useRef<HTMLButtonElement>(null);
    const dragging = useRef(false), playing = useRef(true), rate = useRef(12);
    const seconds = volume?.frameSeconds ?? 0, count = volume?.instants ?? 1;
    useEffect(() => onFrame((frame) => {
        const instant = frame[T.instant];
        if (slider.current && !dragging.current) {
            slider.current.value = String(instant);
            slider.current.style.setProperty('--part', String(instant / Math.max(1, count - 1)));
        }
        if (text.current) text.current.textContent = `${Math.floor(instant) + 1} / ${count}${seconds > 0 ? `   ·   ${(instant * seconds).toFixed(seconds < 0.01 ? 3 : 2)} s` : ''}`;
        playing.current = frame[T.playing] > 0;
        rate.current = frame[T.rate];
        button.current?.classList.toggle('playing', playing.current);
        if (pace.current) pace.current.textContent = `${Number(rate.current.toPrecision(2))} / s`;
    }), [count, seconds]);
    if (!volume || count < 2) return null;
    const faster = (by: number) => {
        const nearest = rates.reduce((best, r, i) => Math.abs(r - rate.current) < Math.abs(rates[best] - rate.current) ? i : best, 0);
        void viewer.rate(rates[Math.min(rates.length - 1, Math.max(0, nearest + by))]);
    };
    return <Glass radius={24} className="timeline" style={{right: inspector ? 352 : 14}} initial={{y: 100, opacity: 0}} animate={{y: 0, opacity: 1}} exit={{y: 100, opacity: 0}} transition={soft}>
        <button ref={button} className="play" onClick={() => void viewer.play(!playing.current)} aria-label={t('Play')}><Icon name="play" size={22} /><Icon name="pause" size={22} /></button>
        <input ref={slider} type="range" min={0} max={count - 1} step={0.01} defaultValue={0}
            onPointerDown={() => { dragging.current = true; void viewer.play(false); }} onPointerUp={() => { dragging.current = false; }}
            onChange={(e) => { e.target.style.setProperty('--part', String(Number(e.target.value) / (count - 1))); void viewer.seek(Number(e.target.value)); }} />
        <span className="dim instant" ref={text} />
        <div className="pace"><button onClick={() => faster(-1)} aria-label="-"><Icon name="minus" size={15} /></button><span className="dim" ref={pace} /><button onClick={() => faster(1)} aria-label="+"><Icon name="plus" size={15} /></button></div>
    </Glass>;
}

/// While a volume comes: what is being done, and how far it is.
export function Arrival() {
    const opening = useStore((s) => s.opening);
    return <AnimatePresence>{opening && <Glass key="arrival" radius={30} className="arrival" initial={{scale: 0.9, opacity: 0}} animate={{scale: 1, opacity: 1}} exit={{scale: 1.06, opacity: 0}} transition={soft}>
        <motion.div className="pulse" animate={{rotate: 360}} transition={{repeat: Infinity, duration: 9, ease: 'linear'}}><Mark size={54} /></motion.div>
        <h2>{opening.title}</h2>
        <p className="dim">{t(opening.stage)}{opening.fraction > 0 ? ` · ${Math.round(opening.fraction * 100)} %` : '…'}</p>
        <div className="bar"><motion.i animate={{width: `${Math.max(3, opening.fraction * 100)}%`}} transition={{type: 'spring', stiffness: 120, damping: 24}} /></div>
        <button className="quiet" onClick={() => { set({opening: null, gallery: true}); void viewer.home(); }}>{t('Gallery')}</button>
    </Glass>}</AnimatePresence>;
}

export function Toasts() {
    const toasts = useStore((s) => s.toasts);
    return <div className="toasts"><AnimatePresence>{toasts.map((toast) =>
        <Glass key={toast.id} radius={18} className={`toast ${toast.kind}`} layout initial={{y: 30, opacity: 0, scale: 0.94}} animate={{y: 0, opacity: 1, scale: 1}} exit={{opacity: 0, scale: 0.94}} transition={spring}>
            <i />{toast.kind === 'picture' && !toast.text.includes('·') ? `${t('Picture saved')} · ${toast.text}` : toast.text}
        </Glass>)}</AnimatePresence></div>;
}

export function Flash() {
    const flash = useStore((s) => s.flash);
    return flash ? <motion.div key={flash} className="flash" initial={{opacity: 0.5}} animate={{opacity: 0}} transition={{duration: 0.5}} /> : null;
}

const gestures: [string, string][] = [
    ['Drag in space', 'turn the volume'], ['Wheel in space', 'come closer'], ['Wheel on a cut', 'go through the volume'], ['Shift + wheel on a cut', 'thicken the cut'],
    ['Ctrl + wheel on a cut', 'magnify'], ['Click on a cut', 'bring the cuts there'], ['Drag where the lines meet', 'move the three cuts'], ['Drag a line of a cut', 'turn the two other cuts'],
    ['Shift + drag in space', 'turn the cuts'], ['Right button', 'brightness and contrast'],
    ['Probe: drag its centre', 'slide the cut'], ['Probe: drag the white handle', 'tilt the cut'], ['Probe: drag the ring', 'turn the cut on itself'], ['Probe: click on the volume', 'bring the cut there'],
    ['Probe: Shift + wheel in space', 'thicken the cut'],
];
const keys: [string, string][] = [
    ['V W M D N E O R', 'tools'], ['Space', 'play and pause'], ['← →', 'one instant'], ['1 2 3 4', 'views'], ['P', 'picture'], ['F', 'full screen'], ['G', 'gallery'], ['Tab', 'hide the interface'], ['H', 'this help'],
];
export function Help() {
    const help = useStore((s) => s.help);
    return <AnimatePresence>{help && <motion.div key="help" className="veil" data-webfront-region="" initial={{opacity: 0}} animate={{opacity: 1}} exit={{opacity: 0}} onClick={() => set({help: false})}>
        <Glass radius={30} className="help" initial={{scale: 0.92, y: 20}} animate={{scale: 1, y: 0}} exit={{scale: 0.95, opacity: 0}} transition={soft} onClick={(e: React.MouseEvent) => e.stopPropagation()}>
            <button className="close" onClick={() => set({help: false})} aria-label="close"><Icon name="close" /></button>
            <section><h2>{t('Gestures')}</h2><dl>{gestures.map(([what, does]) => <div key={what}><dt>{t(what)}</dt><dd>{t(does)}</dd></div>)}</dl></section>
            <section><h2>{t('Keys')}</h2><dl>{keys.map(([what, does]) => <div key={what}><dt>{what.split(' ').map((key) => <kbd key={key}>{key}</kbd>)}</dt><dd>{t(does)}</dd></div>)}</dl></section>
        </Glass>
    </motion.div>}</AnimatePresence>;
}
