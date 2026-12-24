// Drawn on a grid of 24, with one stroke: they take the colour of the text.
const paths: Record<string, string> = {
    navigate: 'M5 3.5l13 7.2-5.6 1.6-1.9 5.6z',
    window: 'M12 3.5a8.5 8.5 0 1 0 0 17zM12 3.5a8.5 8.5 0 0 1 0 17',
    mark: 'M12 4v4M12 16v4M4 12h4M16 12h4M12 11.2a.8.8 0 1 0 0 1.6.8.8 0 0 0 0-1.6',
    distance: 'M4.5 16.5l12-12 3 3-12 12zM8 13l1.6 1.6M10.6 10.4l1.6 1.6M13.2 7.8l1.6 1.6',
    note: 'M5 5.5h14v10H11l-4 3.5v-3.5H5z',
    ellipse: 'M12 6c4.4 0 8 2.7 8 6s-3.6 6-8 6-8-2.7-8-6 3.600-6 8-6z',
    outline: 'M5 14c-1.500-4 1.500-9 6-8.500 3 .3 3.500 2.500 6 3 3 .6 3 4.500 1 7-2.500 3-6 3.500-9 2.500-2-.6-3.300-2-4-4z',
    turn: 'M19.500 12a7.500 7.500 0 1 1-2.400-5.500M17.500 3v4h-4',
    gallery: 'M4.500 4.500h6v6h-6zM13.500 4.500h6v6h-6zM4.500 13.500h6v6h-6zM13.500 13.500h6v6h-6z',
    picture: 'M4 8h3.500l1.500-2.500h6L16.500 8H20v11H4zM12 10.500a3 3 0 1 0 0 6 3 3 0 0 0 0-6',
    full: 'M4.500 9.500v-5h5M19.500 9.500v-5h-5M4.500 14.500v5h5M19.500 14.500v5h-5',
    help: 'M9.300 9.300a2.800 2.800 0 1 1 3.900 2.600c-.8.4-1.200 1-1.200 1.900M12 17v.3M12 3.500a8.500 8.500 0 1 0 0 17 8.500 8.500 0 0 0 0-17',
    panel: 'M4 5h16v14H4zM14.500 5v14',
    play: 'M8 5.500v13l10.500-6.500z',
    pause: 'M8 5.500v13M16 5.500v13',
    folder: 'M3.500 6.500h6l2 2.500h9v9.500h-17z',
    file: 'M6.500 3.500h7l4 4v13h-11zM13.500 3.500v4h4',
    up: 'M12 19V6M6.500 11.500L12 6l5.500 5.500',
    close: 'M6 6l12 12M18 6L6 18',
    trash: 'M5 7h14M9.500 7V4.500h5V7M7 7l.8 12.500h8.400L17 7',
    target: 'M12 4.500a7.500 7.500 0 1 0 0 15 7.500 7.500 0 0 0 0-15M12 9.500a2.500 2.500 0 1 0 0 5 2.500 2.500 0 0 0 0-5',
    save: 'M12 4v10.500M7.500 10.500l4.500 4.500 4.500-4.500M5 19.500h14',
    four: 'M4.500 4.500h6.500v6.500H4.500zM13 4.500h6.500v6.500H13zM4.500 13h6.500v6.500H4.500zM13 13h6.500v6.500H13z',
    space: 'M4.500 4.500h9.500v15H4.500zM16 4.500h3.500v3.700H16zM16 10.200h3.500v3.700H16zM16 15.800h3.500v3.700H16z',
    probe: 'M4.500 4.500h15v15h-15zM8 16.500l8-9M10.200 9.700l3.800 3.400M16 7.500m-1.300 0a1.300 1.300 0 1 0 2.600 0a1.300 1.300 0 1 0-2.600 0',
    cuts: 'M4.500 4.500h4v15h-4zM10 4.500h4v15h-4zM15.500 4.500h4v15h-4z',
    grow: 'M14 4.500h5.500V10M19.500 4.500L13 11M10 19.500H4.500V14M4.500 19.500L11 13',
    minus: 'M6 12h12', plus: 'M6 12h12M12 6v12',
    grip: 'M9 6.500v.010M15 6.500v.010M9 12v.010M15 12v.010M9 17.500v.010M15 17.500v.010',
    detach: 'M13.500 4.500h6v6M19.500 4.500l-8 8M10 6.500H4.500v13h13V14',
    attach: 'M10.500 19.500h-6v-6M4.500 19.500l8-8M14 17.500h5.500v-13h-13V10',
    sliders: 'M5 7h9M18 7h1M5 12h1M10 12h9M5 17h7M16 17h3M16 5v4M8 10v4M14 15v4',
};
export function Icon({name, size = 20}: {name: string; size?: number}) {
    return <svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.7" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
        <path d={paths[name] ?? ''} />
    </svg>;
}
/// The mark of the program: a cube of samples, cut through.
export function Mark({size = 28}: {size?: number}) {
    return <svg width={size} height={size} viewBox="0 0 32 32" fill="none" aria-hidden="true">
        <path d="M16 3l11 6.300v13.400L16 29 5 22.700V9.300z" stroke="currentColor" strokeWidth="1.800" strokeLinejoin="round" opacity=".55" />
        <path d="M5 13.500l11 6.300 11-6.300M16 19.800V29" stroke="currentColor" strokeWidth="1.800" strokeLinejoin="round" opacity=".55" />
        <path d="M8 20.500l14-13 3.500 2-14 13z" fill="var(--accent)" opacity=".9" />
    </svg>;
}
