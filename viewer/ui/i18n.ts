// The interface is written in English and speaks French too. It starts in the language of the system; the user changes it in the
// preferences, and the choice is kept (store.ts).
export type Language = 'en' | 'fr';
export const languages: [Language, string][] = [['en', 'English'], ['fr', 'Français']];

const french: Record<string, string> = {
    'Volumes over time, cut any way you like.': 'Des volumes dans le temps, coupés comme vous voulez.',
    'Open a file': 'Ouvrir un fichier', 'Open': 'Ouvrir', 'Everything': 'Tout', 'Medical': 'Médical', 'Science': 'Sciences', 'Over time': 'Dans le temps', 'Demonstrations': 'Démonstrations',
    'On this computer': 'Sur cet ordinateur', 'instants': 'instants', 'Made here, nothing to fetch': 'Calculé ici, rien à télécharger', 'Fetched once from its authors, then kept here': 'Téléchargé une fois chez ses auteurs, puis gardé ici',
    'HDF5, NIfTI, NRRD, MetaImage and raw volumes': 'Volumes HDF5, NIfTI, NRRD, MetaImage et bruts', 'Drives': 'Lecteurs', 'Nothing to open here': 'Rien à ouvrir ici',
    'Navigate': 'Naviguer', 'Window': 'Fenêtrage', 'Mark': 'Marque', 'Distance': 'Distance', 'Note': 'Note', 'Ellipse': 'Ellipse', 'Outline': 'Contour', 'Turn the cuts': 'Tourner les coupes',
    'Look': 'Rendu', 'Cuts': 'Coupes', 'Notes': 'Annotations', 'Facts': 'Données', 'Presets': 'Préréglages', 'Scanner': 'Scanner', 'Angiography': 'Angiographie', 'Volume': 'Volume', 'Surface': 'Surface',
    'In space': 'Dans l\'espace', 'Density': 'Densité', 'Brightest': 'Maximum', 'Colours': 'Couleurs', 'Contrast': 'Contraste', 'Opacity': 'Opacité', 'Relief': 'Relief', 'Level': 'Niveau',
    'Whole': 'Entier', 'Cut open': 'Ouvert', 'Slab only': 'Tranche seule', 'Show the cuts in space': 'Montrer les coupes dans l\'espace', 'Colormap of the cuts': 'Colormap des coupes', 'Colormap in space': 'Colormap dans l\'espace', 'Probe': 'Sonde',
    'Drag the centre to slide the cut, the white handle to tilt it, the ring to turn it': 'Glisser le centre pour déplacer la coupe, la poignée blanche pour l\'incliner, l\'anneau pour la tourner',
    'Probe: drag its centre': 'Sonde : glisser son centre', 'slide the cut': 'déplacer la coupe', 'Probe: drag the white handle': 'Sonde : glisser la poignée blanche', 'tilt the cut': 'incliner la coupe',
    'Probe: drag the ring': 'Sonde : glisser l\'anneau', 'turn the cut on itself': 'tourner la coupe sur elle-même', 'Probe: click on the volume': 'Sonde : cliquer sur le volume', 'bring the cut there': 'y amener la coupe',
    'Probe: Shift + wheel in space': 'Sonde : Maj + molette dans l\'espace',
    'Blend between instants': 'Fondre entre les instants', 'Thickness': 'Épaisseur', 'one sample': 'un échantillon', 'Mean': 'Moyenne', 'Darkest': 'Minimum', 'Views': 'Vues',
    'Reset': 'Réinitialiser', 'Fit': 'Ajuster', 'Front': 'Face', 'Side': 'Côté', 'Top': 'Dessus', 'Space': 'Espace', 'Four views': 'Quatre vues', 'Space first': 'L\'espace d\'abord', 'One cut first': 'Une coupe d\'abord', 'Three cuts': 'Trois coupes',
    'No annotation yet. Pick a tool and draw on a cut.': 'Aucune annotation. Prenez un outil et dessinez sur une coupe.', 'Export': 'Exporter', 'Remove': 'Retirer', 'Remove all': 'Tout retirer', 'A few words…': 'Quelques mots…',
    'mean': 'moyenne', 'samples': 'échantillons', 'length': 'longueur', 'area': 'surface', 'value': 'valeur', 'over time': 'dans le temps',
    'Size': 'Taille', 'Spacing': 'Pas', 'Extent': 'Étendue', 'Samples': 'Échantillons', 'Values': 'Valeurs', 'Format': 'Format', 'Memory': 'Mémoire', 'Shown at': 'Affiché à', 'of its samples': 'de ses échantillons',
    'Scan sector, redrawn in space': 'Secteur de balayage, redressé dans l\'espace', 'Other volumes of this file': 'Autres volumes de ce fichier', 'Source': 'Source', 'Graphics card': 'Carte graphique',
    'Gallery': 'Galerie', 'Picture': 'Image', 'Full screen': 'Plein écran', 'Help': 'Aide', 'Panel': 'Panneau', 'Play': 'Lire', 'Pause': 'Pause', 'per second': 'par seconde',
    'Picture saved': 'Image enregistrée', 'Annotations saved': 'Annotations enregistrées',
    'read': 'lecture', 'fetch': 'téléchargement', 'compute': 'calcul', 'reduce': 'réduction', 'measure': 'mesure', 'inflate': 'décompression', 'Opening': 'Ouverture',
    'Gestures': 'Gestes', 'Keys': 'Touches',
    'Drag in space': 'Glisser dans l\'espace', 'turn the volume': 'tourner le volume', 'Wheel in space': 'Molette dans l\'espace', 'come closer': 'approcher',
    'Wheel on a cut': 'Molette sur une coupe', 'go through the volume': 'traverser le volume', 'Shift + wheel on a cut': 'Maj + molette sur une coupe', 'thicken the cut': 'épaissir la coupe',
    'Ctrl + wheel on a cut': 'Ctrl + molette sur une coupe', 'magnify': 'agrandir', 'Drag a line of a cut': 'Glisser une ligne d\'une coupe', 'turn the two other cuts': 'tourner les deux autres coupes',
    'Drag where the lines meet': 'Glisser le croisement des lignes', 'move the three cuts': 'déplacer les trois coupes', 'Click on a cut': 'Cliquer sur une coupe', 'bring the cuts there': 'y amener les coupes',
    'Right button': 'Bouton droit', 'brightness and contrast': 'luminosité et contraste', 'Shift + drag in space': 'Maj + glisser dans l\'espace', 'turn the cuts': 'tourner les coupes',
    'tools': 'outils', 'play and pause': 'lecture et pause', 'one instant': 'un instant', 'views': 'vues', 'picture': 'image', 'full screen': 'plein écran', 'gallery': 'galerie', 'this help': 'cette aide', 'hide the interface': 'cacher l\'interface',
    'the panel': 'le panneau',
    'Axial': 'Axiale', 'Coronal': 'Coronale', 'Sagittal': 'Sagittale',
    'Inspector': 'Inspecteur', 'Preferences': 'Préférences', 'Language': 'Langue', 'Colour': 'Couleur', 'Panels': 'Panneaux', 'Put the panels back': 'Remettre les panneaux en place',
    'Drag to move, double-click to put back': 'Glisser pour déplacer, double-clic pour remettre en place', 'Drag a panel by its handle; near an edge it makes room for itself.': 'Glissez un panneau par sa poignée ; près d\'un bord, il se fait sa place.',
    'Detach in its own window': 'Détacher dans sa propre fenêtre', 'Put back in the window': 'Remettre dans la fenêtre', 'Close': 'Fermer',
};
let language: Language = navigator.language.toLowerCase().startsWith('fr') ? 'fr' : 'en';
/// The language of the system, which the interface speaks until the user chooses.
export const systemLanguage = language;
export const speak = (next: Language) => { language = next; document.documentElement.lang = next; };
export const t = (text: string): string => (language === 'fr' && french[text]) || text;
