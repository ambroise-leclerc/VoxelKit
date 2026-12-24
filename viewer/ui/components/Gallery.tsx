import {AnimatePresence, motion} from 'motion/react';
import {useEffect, useMemo, useState} from 'react';
import {type FileEntry, type Source, viewer} from '../bridge';
import {Glass, soft, spring} from '../glass';
import {t} from '../i18n';
import {Icon, Mark} from '../icons';
import {keep, open, recall, set, useStore} from '../store';
import {LanguageChoice} from './Chrome';

const hash = (text: string) => { let h = 2166136261; for (const c of text) h = Math.imul(h ^ c.charCodeAt(0), 16777619); return h >>> 0; };
const hues: Record<string, [number, number]> = {medical: [352, 212], science: [38, 150], demo: [268, 190]};

/// A picture for a volume nobody fetched yet: drawn from its name, so each has its own and none is a promise of what it holds.
function Art({source}: {source: Source}) {
    const shapes = useMemo(() => {
        let seed = hash(source.id);
        const next = () => { seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0; return seed / 2 ** 32; };
        const [warm, cold] = hues[source.kind] ?? hues.science;
        const rings = Array.from({length: 7}, (_, i) => ({cx: 50 + (next() - 0.5) * 16, cy: 42 + (next() - 0.5) * 14, rx: 8 + i * 6.5 + next() * 3, ry: 6 + i * 5 + next() * 4, turn: next() * 180}));
        return {warm, cold, rings, x: 20 + next() * 60, y: 20 + next() * 50};
    }, [source.id, source.kind]);
    const {warm, cold, rings, x, y} = shapes;
    return <svg className="art" viewBox="0 0 100 84" preserveAspectRatio="xMidYMid slice" aria-hidden="true">
        <defs>
            <radialGradient id={`a-${source.id}`} cx={`${x}%`} cy={`${y}%`} r="75%"><stop offset="0" stopColor={`hsl(${warm} 85% 62%)`} stopOpacity=".95" /><stop offset=".45" stopColor={`hsl(${cold} 70% 32%)`} stopOpacity=".75" /><stop offset="1" stopColor="#05070d" /></radialGradient>
        </defs>
        <rect width="100" height="84" fill={`url(#a-${source.id})`} />
        {rings.map((r, i) => <ellipse key={i} cx={r.cx} cy={r.cy} rx={r.rx} ry={r.ry} transform={`rotate(${r.turn} ${r.cx} ${r.cy})`} fill="none" stroke="#fff" strokeOpacity={0.34 - i * 0.04} strokeWidth=".35" />)}
        <path d="M0 58 L100 30" stroke="#fff" strokeOpacity=".55" strokeWidth=".4" strokeDasharray="1.2 1.6" />
    </svg>;
}

function Card({source, index}: {source: Source; index: number}) {
    return <motion.button className="card" layout initial={{opacity: 0, y: 26}} animate={{opacity: 1, y: 0}} exit={{opacity: 0, scale: 0.94}} transition={{...spring, delay: Math.min(index * 0.028, 0.4)}}
        whileHover={{y: -6, scale: 1.02}} whileTap={{scale: 0.97}} onClick={() => open(source.id, source.title)}
        onPointerMove={(e: React.PointerEvent<HTMLButtonElement>) => { const r = e.currentTarget.getBoundingClientRect(); e.currentTarget.style.setProperty('--px', `${e.clientX - r.left}px`); e.currentTarget.style.setProperty('--py', `${e.clientY - r.top}px`); }}>
        <div className="card-art"><Art source={source} />
            <span className="badge">{source.modality}</span>
            {source.instants > 1 && <span className="badge time">{source.instants} {t('instants')}</span>}
        </div>
        <div className="card-text">
            <b>{source.title}</b><span className="dim">{source.place}</span>
            <p>{source.description}</p>
            <footer><span className={source.here ? 'here' : ''} title={t(source.megabytes ? 'Fetched once from its authors, then kept here' : 'Made here, nothing to fetch')}>
                {source.megabytes ? (source.here ? t('On this computer') : `${source.megabytes < 10 ? source.megabytes.toFixed(1) : Math.round(source.megabytes)} MB`) : t('Made here, nothing to fetch')}</span>
                <span className="dim" title={`${source.credit}\n${source.licence}`}>{source.credit}</span></footer>
        </div>
    </motion.button>;
}

const filters: [string, (s: Source) => boolean][] = [
    ['Everything', () => true], ['Over time', (s) => s.instants > 1], ['Medical', (s) => s.kind === 'medical'], ['Science', (s) => s.kind === 'science'], ['Demonstrations', (s) => s.kind === 'demo'],
];
export function Gallery() {
    const sources = useStore((s) => s.sources), volume = useStore((s) => s.volume), device = useStore((s) => s.device);
    const [filter, setFilter] = useState(0);
    const shown = sources.filter(filters[filter][1]);
    return <Glass radius={34} className="gallery" tint={[0.004, 0.007, 0.018, 0.62]} initial={{opacity: 0, scale: 0.97}} animate={{opacity: 1, scale: 1}} exit={{opacity: 0, scale: 1.03}} transition={soft}>
        <div className="aurora" aria-hidden="true"><i /><i /><i /></div>
        <div className="gallery-scroll">
            <header>
                <motion.div className="hero-mark" initial={{rotate: -30, scale: 0.6, opacity: 0}} animate={{rotate: 0, scale: 1, opacity: 1}} transition={{...soft, delay: 0.1}}><Mark size={58} /></motion.div>
                <div><h1>VoxelKit</h1><p className="dim">{t('Volumes over time, cut any way you like.')}</p></div>
                <div className="hero-actions">
                    <LanguageChoice />
                    <motion.button className="primary" whileHover={{scale: 1.04}} whileTap={{scale: 0.96}} onClick={() => set({files: true})}><Icon name="folder" />{t('Open a file')}</motion.button>
                    {volume && <button className="close" onClick={() => set({gallery: false})} aria-label={t('Close')}><Icon name="close" /></button>}
                </div>
            </header>
            <nav className="filters">{filters.map(([label], n) =>
                <button key={label} className={n === filter ? 'on' : ''} onClick={() => setFilter(n)}>{n === filter && <motion.i layoutId="filter" transition={spring} />}<span>{t(label)}</span></button>)}
                <span className="dim formats">{t('HDF5, NIfTI, NRRD, MetaImage and raw volumes')}</span></nav>
            <div className="cards"><AnimatePresence mode="popLayout">{shown.map((source, index) => <Card key={source.id} source={source} index={index} />)}</AnimatePresence></div>
            <p className="dim device">{device}</p>
        </div>
    </Glass>;
}

const sizeOf = (bytes: number) => bytes >= 2 ** 30 ? `${(bytes / 2 ** 30).toFixed(1)} GiB` : bytes >= 2 ** 20 ? `${Math.round(bytes / 2 ** 20)} MiB` : `${Math.max(1, Math.round(bytes / 1024))} KiB`;
export function Files() {
    const shownFiles = useStore((s) => s.files);
    const [directory, setDirectory] = useState(''), [files, setFiles] = useState<FileEntry[]>([]);
    const go = async (where: string) => { const answer = await viewer.files(where); if (answer) { setDirectory(answer.directory); setFiles(answer.files); keep('directory', answer.directory); } };
    useEffect(() => { if (shownFiles) void recall('directory', '').then(go); }, [shownFiles]);
    return <AnimatePresence>{shownFiles && <motion.div key="files" className="veil" data-webfront-region="" initial={{opacity: 0}} animate={{opacity: 1}} exit={{opacity: 0}} onClick={() => set({files: false})}>
        <Glass radius={30} className="files" tint={[0.004, 0.007, 0.018, 0.7]} initial={{scale: 0.92, y: 24}} animate={{scale: 1, y: 0}} exit={{scale: 0.95, opacity: 0}} transition={soft} onClick={(e: React.MouseEvent) => e.stopPropagation()}>
            <header><h2>{t('Open a file')}</h2><span className="dim path">{directory === 'drives' ? t('Drives') : directory}</span>
                <button className="quiet" onClick={() => void go('drives')}>{t('Drives')}</button>
                <button className="close" onClick={() => set({files: false})} aria-label={t('Close')}><Icon name="close" /></button></header>
            <ul>
                {files.length === 0 && <li className="empty">{t('Nothing to open here')}</li>}
                {files.map((file) => <li key={file.path}>
                    <button onClick={() => file.directory ? void go(file.path) : open(file.path)}>
                        <Icon name={file.name === '..' ? 'up' : file.directory ? 'folder' : 'file'} size={19} /><span>{file.name}</span>{!file.directory && <span className="dim">{sizeOf(file.size)}</span>}
                    </button></li>)}
            </ul>
        </Glass>
    </motion.div>}</AnimatePresence>;
}
