import {AnimatePresence, motion} from 'motion/react';
import {useEffect, useRef} from 'react';
import {T, viewer} from '../bridge';
import {Glass, Grip, Panel, soft, spring} from '../glass';
import {languages, t} from '../i18n';
import {Icon, Mark} from '../icons';
import type {Box, Edge} from '../panels';
import {accents, chooseAccent, chooseLanguage, detach, dock, length, onFrame, resetPanels, role, set, setTool, takePicture, useStore, type Layout} from '../store';

export const tools: [string, string, string][] = [
    ['navigate', 'Navigate', 'V'], ['window', 'Window', 'W'], ['mark', 'Mark', 'M'], ['distance', 'Distance', 'D'], ['note', 'Note', 'N'], ['ellipse', 'Ellipse', 'E'],
    ['outline', 'Outline', 'O'], ['turn', 'Turn the cuts', 'R'],
];
const layouts: [Layout, string, string][] = [['four', 'four', 'Four views'], ['space', 'space', 'Space first'], ['cuts', 'cuts', 'Three cuts'], ['probe', 'probe', 'Probe']];

/// The inspector shows, hides, or comes back from its own window.
export const toggleInspector = (shown: boolean, away: boolean) => { if (away) dock('inspector'); else set({inspector: !shown}); };

export function Island({box}: {box: Box}) {
    const volume = useStore((s) => s.volume), layout = useStore((s) => s.layout), inspector = useStore((s) => s.inspector), fullscreen = useStore((s) => s.fullscreen);
    const away = useStore((s) => s.detached.inspector), preferences = useStore((s) => s.preferences);
    const rate = useRef<HTMLSpanElement>(null);
    useEffect(() => onFrame((frame) => {
        if (rate.current) rate.current.textContent = frame[T.fps] > 0.5 ? `${Math.round(frame[T.fps])} fps` : '';
    }), []);
    if (!volume) return null;
    const size = `${volume.sizeX} × ${volume.sizeY} × ${volume.sizeZ}${volume.instants > 1 ? ` × ${volume.instants}` : ''}`;
    // Under the island, its tips and the preferences open downwards; at the bottom of the window, upwards.
    const low = box.y > innerHeight / 2;
    return <Panel name="island" box={box} radius={23} className={`island ${low ? 'low' : ''}`}>
        <Grip name="island" upright />
        <button className="brand" onClick={() => set({gallery: true, preferences: false})} title={t('Gallery')}><Mark size={26} /></button>
        <div className="island-name"><b>{volume.name}</b><span className="dim">{size}{volume.sector ? '' : ` · ${length(volume.spacingX, volume.unit, 3)}`}</span></div>
        <span className="rate" ref={rate} />
        <div className="group">{layouts.map(([name, icon, label]) =>
            <button key={name} className={`tool ${layout === name || (name === 'space' && layout === 'cut') ? 'on' : ''}`} onClick={() => set({layout: name})} data-tip={t(label)}><Icon name={icon} /></button>)}</div>
        <div className="group">
            <button className="tool" onClick={() => void takePicture()} data-tip={`${t('Picture')} · P`}><Icon name="picture" /></button>
            <button className="tool" onClick={() => { set({fullscreen: !fullscreen}); void viewer.fullscreen(!fullscreen); }} data-tip={`${t('Full screen')} · F`}><Icon name="full" /></button>
            <button className="tool" onClick={() => set({help: true})} data-tip={`${t('Help')} · H`}><Icon name="help" /></button>
            <button className={`tool ${preferences ? 'on' : ''}`} onClick={() => set({preferences: !preferences})} data-tip={t('Preferences')}><Icon name="sliders" /></button>
            <button className={`tool ${inspector || away ? 'on' : ''}`} onClick={() => toggleInspector(inspector, away)} data-tip={`${t(away ? 'Put back in the window' : 'Panel')} · I`}><Icon name={away ? 'attach' : 'panel'} /></button>
        </div>
    </Panel>;
}

/// The language, the colour of the interface and the place of its panels: kept from one session to the next.
export function LanguageChoice() {
    const language = useStore((s) => s.language);
    return <div className="choice">{languages.map(([code, name]) =>
        <button key={code} className={code === language ? 'on' : ''} onClick={() => chooseLanguage(code)} lang={code}>
            {code === language && <motion.i layoutId={`language-${role}`} transition={spring} />}<span>{name}</span>
        </button>)}</div>;
}
export function Preferences({island}: {island: Box}) {
    const accent = useStore((s) => s.accent);
    const width = 292, low = island.y > innerHeight / 2;
    const left = Math.min(Math.max(island.x + island.w - width, 8), innerWidth - width - 8);
    return <Glass radius={22} className="preferences" style={{left, width, ...(low ? {bottom: innerHeight - island.y + 10} : {top: island.y + island.h + 10})}} tint={[0.006, 0.009, 0.022, 0.62]}
        initial={{opacity: 0, y: low ? 10 : -10, scale: 0.96}} animate={{opacity: 1, y: 0, scale: 1}} exit={{opacity: 0, y: low ? 10 : -10, scale: 0.96}} transition={spring}>
        <button className="close small" onClick={() => set({preferences: false})} aria-label={t('Close')}><Icon name="close" size={16} /></button>
        <h3>{t('Language')}</h3>
        <LanguageChoice />
        <h3>{t('Colour')}</h3>
        <div className="accents">{accents.map(([first, second], n) =>
            <button key={first} className={n === accent ? 'on' : ''} style={{background: `linear-gradient(135deg, ${first}, ${second})`}} onClick={() => chooseAccent(n)} aria-label={`${t('Colour')} ${n + 1}`} />)}</div>
        <h3>{t('Panels')}</h3>
        <p className="dim hint-text">{t('Drag a panel by its handle; near an edge it makes room for itself.')}</p>
        <div className="buttons"><button onClick={resetPanels}><Icon name="turn" size={16} />{t('Put the panels back')}</button></div>
    </Glass>;
}

export function Dock({box}: {box: Box}) {
    const tool = useStore((s) => s.tool);
    // The names of the tools show on the side of the dock that has the room.
    const side = box.x > innerWidth / 2 ? 'left' : 'right';
    return <Panel name="dock" box={box} radius={24} className="dock">
        <Grip name="dock" />
        {tools.map(([icon, label, key], n) =>
            <motion.button key={icon} className={`tool ${tool === n ? 'on' : ''} ${n === 2 || n === 7 ? 'apart' : ''}`} whileHover={{scale: 1.1}} whileTap={{scale: 0.9}} onClick={() => setTool(n)} data-tip={`${t(label)} · ${key}`} data-side={side}>
                {tool === n && <motion.i layoutId="tool" transition={spring} />}<Icon name={icon} size={22} />
            </motion.button>)}
    </Panel>;
}

const rates = [1, 2, 4, 8, 12, 16, 24, 30, 60];
export function Timeline({box}: {box: Box}) {
    const volume = useStore((s) => s.volume);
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
    return <Panel name="timeline" box={box} sized="width" radius={24} className="timeline">
        <Grip name="timeline" upright />
        <button ref={button} className="play" onClick={() => void viewer.play(!playing.current)} aria-label={t('Play')}><Icon name="play" size={22} /><Icon name="pause" size={22} /></button>
        <input ref={slider} type="range" min={0} max={count - 1} step={0.01} defaultValue={0}
            onPointerDown={() => { dragging.current = true; void viewer.play(false); }} onPointerUp={() => { dragging.current = false; }}
            onChange={(e) => { e.target.style.setProperty('--part', String(Number(e.target.value) / (count - 1))); void viewer.seek(Number(e.target.value)); }} />
        <span className="dim instant" ref={text} />
        <div className="pace"><button onClick={() => faster(-1)} aria-label="-"><Icon name="minus" size={15} /></button><span className="dim" ref={pace} /><button onClick={() => faster(1)} aria-label="+"><Icon name="plus" size={15} /></button></div>
    </Panel>;
}

/// While a panel is dragged near an edge: the edge it will be taken against lights up.
export function SnapHint({edge}: {edge: Edge | null}) {
    return <AnimatePresence>{edge && <motion.div key={edge} className={`snap ${edge}`} initial={{opacity: 0}} animate={{opacity: 1}} exit={{opacity: 0}} transition={{duration: 0.18}} />}</AnimatePresence>;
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
    ['V W M D N E O R', 'tools'], ['Space', 'play and pause'], ['← →', 'one instant'], ['1 2 3 4', 'views'], ['P', 'picture'], ['F', 'full screen'], ['G', 'gallery'], ['I', 'the panel'], ['Tab', 'hide the interface'],
    ['H', 'this help'],
];
/// The gestures and the keys: in the help of the window, or alone in a window of their own, kept beside the work.
export function HelpSheet() {
    useStore((s) => s.language);
    return <>
        <section><h2>{t('Gestures')}</h2><dl>{gestures.map(([what, does]) => <div key={what}><dt>{t(what)}</dt><dd>{t(does)}</dd></div>)}</dl></section>
        <section><h2>{t('Keys')}</h2><dl>{keys.map(([what, does]) => <div key={what}><dt>{what.split(' ').map((key) => <kbd key={key}>{key}</kbd>)}</dt><dd>{t(does)}</dd></div>)}</dl></section>
    </>;
}
export function Help() {
    const help = useStore((s) => s.help), detaches = useStore((s) => s.detaches);
    return <AnimatePresence>{help && <motion.div key="help" className="veil" data-webfront-region="" initial={{opacity: 0}} animate={{opacity: 1}} exit={{opacity: 0}} onClick={() => set({help: false})}>
        <Glass radius={30} className="help" initial={{scale: 0.92, y: 20}} animate={{scale: 1, y: 0}} exit={{scale: 0.95, opacity: 0}} transition={soft} onClick={(e: React.MouseEvent) => e.stopPropagation()}>
            <div className="corner">
                {detaches && <button className="close plain" onClick={() => detach('help')} title={t('Detach in its own window')} aria-label={t('Detach in its own window')}><Icon name="detach" size={18} /></button>}
                <button className="close" onClick={() => set({help: false})} aria-label={t('Close')}><Icon name="close" /></button>
            </div>
            <HelpSheet />
        </Glass>
    </motion.div>}</AnimatePresence>;
}
