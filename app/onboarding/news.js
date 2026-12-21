// "Quoi de neuf dans Bro" (the page's "news" flag): what the last versions
// brought, then every feature in short animations. embed.py puts it in
// onboarding.html, whose renderer, colors and demos it uses. Its first screen
// is the announcement; the second lists everything, one demo at a time.
// "Essayer" asks the window to do it: "bro:try:NAME"
// (SidebarView::TryNews).

Object.assign(ENGLISH, {
  'Quoi de neuf dans Bro': 'What’s new in Bro',
  'Une nouvelle barre d’adresse, une Bibliothèque, vos films et votre musique, et beaucoup d’autres choses.': 'A new address bar, a Library, your movies and music, and much more.',
  'Tout voir en détail': 'See everything in detail',
  'Plus tard': 'Later',
  'Les nouveautés restent dans le menu Aide et dans les Réglages.': 'You can come back to this from the Help menu and from Settings.',
  'Nouveautés': 'New',
  'Mini tutos': 'Mini tutorials',
  'Accueil': 'Home',
  'Essayer': 'Try it',
  'Précédent': 'Previous',
  'Suivant': 'Next',
  'Raccourci': 'Shortcut',
  // The announcement's tiles.
  'En haut de la page, au centre.': 'At the top of the page, centered.',
  'Vos fichiers, images et archives.': 'Your files, images and archives.',
  'Netflix, Spotify et les autres.': 'Netflix, Spotify and more.',
  'Deux couleurs pour chaque Space.': 'Two colors for each Space.',
  'Douze, à choisir.': 'Twelve to choose from.',
  'Clair, sombre ou automatique.': 'Light, dark or automatic.',
  // News.
  'La barre d’adresse': 'The address bar',
  'L’adresse, en haut de la page': 'The address, on top of the page',
  'Elle est au centre, avec les réglages du site à droite. Cliquez dessus pour la changer ou lancer une recherche. Vous préférez la barre latérale ? Les deux sont dans Réglages › Apparence.': 'It sits in the middle, with the site’s settings on the right. Click it to change it or to search. Prefer the sidebar? Both are in Settings › Appearance.',
  'La Bibliothèque': 'The Library',
  'Tout ce que vous gardez, au même endroit': 'Everything you keep, in one place',
  'Le bouton en bas à gauche ouvre la Bibliothèque : vos fichiers, vos images et vidéos, les onglets archivés, vos Boosts et vos Spaces.': 'The button at the bottom left opens the Library: your files, images and videos, archived tabs, Boosts and Spaces.',
  'Films, séries et musique': 'Movies, shows and music',
  'Vos films, vos séries, votre musique': 'Your movies, your shows, your music',
  'Les vidéos et la musique protégées marchent maintenant dans Bro : Netflix, Disney+, Prime Video, Spotify, Deezer, HBO Max, Canal+, Apple TV et d’autres. Rien à installer.': 'Protected videos and music now work in Bro: Netflix, Disney+, Prime Video, Spotify, Deezer, HBO Max, Canal+, Apple TV and more. Nothing to install.',
  'Les dégradés': 'Gradients',
  'Des dégradés pour vos Spaces': 'Gradients for your Spaces',
  'Déplacez les deux points sur le disque : toute la fenêtre prend leurs couleurs. C’est dans le menu « … » du Space, puis Couleur.': 'Move the two dots on the disc: the whole window takes their colors. It’s in the Space’s “…” menu, under Color.',
  'L’icône de Bro': 'Bro’s icon',
  'Douze icônes au choix': 'Twelve icons to choose from',
  'Choisissez celle qui va avec votre Dock, dans Réglages › Apparence. Trois d’entre elles se débloquent quand une personne que vous invitez installe Bro.': 'Pick the one that suits your Dock, in Settings › Appearance. Three of them unlock when someone you invite installs Bro.',
  'Le mode sombre': 'Dark mode',
  'Clair, sombre, ou comme votre Mac': 'Light, dark, or like your Mac',
  'Bro peut rester sombre même si votre Mac est clair, et l’inverse. Les sites qui ont un mode sombre suivent.': 'Bro can stay dark even when your Mac is light, and the other way round. Sites with a dark mode follow.',
  'Le bouton « + »': 'The “+” button',
  'Tout créer d’un seul bouton': 'Create anything from one button',
  'En bas à droite de la barre latérale : un onglet, un Space, un dossier, un Little Bro, une fenêtre privée, une capture ou un split.': 'At the bottom right of the sidebar: a tab, a Space, a folder, a Little Bro, a private window, a capture or a split.',
  'Onglets ouverts': 'Open tabs',
  'Tous les onglets, ou seulement les ouverts': 'All tabs, or only the open ones',
  'Passez la souris sur le nom du Space, puis cliquez sur l’œil. Les onglets fermés se cachent ; un autre clic les ramène.': 'Move the pointer over the Space’s name, then click the eye. Closed tabs hide; another click brings them back.',
  'Dossier ou split': 'Folder or split',
  'Glissez un onglet sur un autre': 'Drag a tab onto another',
  'Bro montre ce qui va se passer : à gauche, un dossier ; à droite, les deux pages côte à côte.': 'Bro shows what will happen: on the left, a folder; on the right, both pages side by side.',
  'Les dossiers': 'Folders',
  'Des dossiers bien alignés': 'Neatly aligned folders',
  'Les onglets d’un dossier s’alignent avec les autres, et l’icône du dossier s’ouvre et se ferme avec lui.': 'A folder’s tabs line up with the others, and the folder’s icon opens and closes with it.',
  'Les Boosts': 'Boosts',
  'Un site à votre goût': 'A site the way you like it',
  'Changez ses couleurs, sa police, la taille du texte, passez-le en sombre ou cachez ce qui vous gêne. Dans le menu du site, puis Boost.': 'Change its colors, its font, its text size, turn it dark or hide what bothers you. In the site’s menu, under Boost.',
  'Little Bro et l’Aperçu': 'Little Bro and Preview',
  'Fermer, garder ou mettre côte à côte': 'Close, keep or put side by side',
  'Trois grands boutons à côté de la petite fenêtre : la fermer, en faire un onglet, ou l’ouvrir à côté de la page.': 'Three large buttons beside the small window: close it, turn it into a tab, or open it next to the page.',
  'Questions à la page': 'Ask the page',
  'Posez une question à la page': 'Ask the page a question',
  'Tapez votre question dans la barre de commande : la réponse s’affiche avec le passage d’où elle vient. Avec Apple Intelligence, sans quitter votre Mac.': 'Type your question in the command bar: the answer shows with the passage it comes from. With Apple Intelligence, without leaving your Mac.',
  'Aperçu d’un lien': 'Link preview',
  'Un lien en quelques phrases': 'A link in a few sentences',
  'Gardez ⇧ enfoncée sur un lien : son titre, son image et un court résumé s’affichent. À activer dans Réglages › Intelligence.': 'Hold ⇧ over a link: its title, its image and a short summary show. Turn it on in Settings › Intelligence.',
  'Suivre une page': 'Watch a page',
  'Prévenu quand une page change': 'Know when a page changes',
  'Un prix, un produit de retour, une annonce : Bro regarde la page pour vous et vous prévient. Dans le menu du site, puis « Réglages de ce site ».': 'A price, a product back in stock, an ad: Bro checks the page for you and lets you know. In the site’s menu, then “This site’s settings”.',
  'Les assistants IA': 'AI assistants',
  'Un assistant peut agir dans vos pages': 'An assistant can act in your pages',
  'Claude ou un autre peut cliquer, écrire et changer de page, seulement si vous l’acceptez. Le bouton « Arrêter » reste toujours visible.': 'Claude or another one can click, type and change pages, only if you agree. The “Stop” button always stays visible.',
  'Importer': 'Import',
  'Arrivez avec toutes vos affaires': 'Bring everything with you',
  'Arc, Zen, Safari, Firefox, Chrome : vos Spaces, dossiers, favoris, historique et mots de passe.': 'Arc, Zen, Safari, Firefox, Chrome: your Spaces, folders, favorites, history and passwords.',
  'Les raccourcis': 'Shortcuts',
  'Vos raccourcis, vos touches': 'Your shortcuts, your keys',
  'Dans Réglages › Raccourcis, cliquez sur un raccourci et tapez le vôtre. Bro vous prévient s’il sert déjà.': 'In Settings › Shortcuts, click a shortcut and type your own. Bro tells you if it’s already in use.',
  'Les publicités': 'Ads',
  'Un bloqueur toujours à jour': 'An ad blocker that stays up to date',
  'Les listes se mettent à jour toutes seules. Et dans « Mes filtres », vous ajoutez ce que vous voulez cacher.': 'The lists update on their own. And in “My filters”, you add what you want to hide.',
  'La mémoire': 'Memory',
  'Plus léger, même avec beaucoup d’onglets': 'Lighter, even with many tabs',
  'Les onglets que vous n’utilisez plus se figent, puis s’endorment. Un clic les réveille, là où vous en étiez.': 'Tabs you no longer use freeze, then fall asleep. A click wakes them, right where you were.',
  'Pour les développeurs': 'For developers',
  'Des outils sur vos pages locales': 'Tools on your local pages',
  'Sur localhost, la barre d’adresse montre l’adresse entière, et quatre boutons : copier, capturer, inspecter, outils de développement.': 'On localhost, the address bar shows the whole address and four buttons: copy, capture, inspect, developer tools.',
  'Les Réglages': 'Settings',
  'Des Réglages mieux rangés': 'Tidier Settings',
  'Huit pages claires, et les détails un clic plus loin. Partout dans Bro, les passages d’un écran à l’autre sont plus doux.': 'Eight clear pages, with the details one click further. Everywhere in Bro, moving from one screen to another is smoother.',
  // Tutorials.
  'Les Spaces': 'Spaces',
  'Vos sites en boutons': 'Your sites as buttons',
  'Onglets regroupés': 'Grouped tabs',
  'Côte à côte': 'Side by side',
  'La barre de commande': 'The command bar',
  'Tout commence par ⌘T': 'It all starts with ⌘T',
  'Une adresse, une recherche, un onglet déjà ouvert ou une action de Bro : tapez quelques lettres, puis ⏎.': 'An address, a search, a tab that’s already open or one of Bro’s actions: type a few letters, then ⏎.',
  'L’Aperçu': 'Preview',
  'Regardez un lien sans quitter la page': 'Look at a link without leaving the page',
  'Cliquez sur un lien en tenant ⇧ : sa page s’ouvre par-dessus. Échap la ferme, ⌘⏎ la garde dans un onglet.': 'Click a link while holding ⇧: its page opens on top. Esc closes it, ⌘⏎ keeps it in a tab.',
  'Une petite fenêtre pour un lien': 'A small window for a link',
  'Les liens de vos autres apps s’ouvrent dans une petite fenêtre. Lisez, puis fermez ou gardez la page dans le bon Space.': 'Links from your other apps open in a small window. Read, then close it or keep the page in the right Space.',
  'La capture': 'Capture',
  'Une zone, ou toute la page': 'An area, or the whole page',
  'Dessinez une zone, ou cliquez pour prendre toute la page. L’image est copiée, et vous pouvez l’enregistrer.': 'Draw an area, or click to take the whole page. The image is copied, and you can save it.',
  'La vidéo qui vous suit': 'The video that follows you',
  'Changez d’onglet, la vidéo reste': 'Switch tabs, the video stays',
  'Elle passe dans un petit lecteur au-dessus des autres pages, et revient à sa place avec son onglet.': 'It moves to a small player above the other pages, and goes back to its place with its tab.',
  'Focus': 'Focus',
  'Une page, et rien d’autre': 'One page, and nothing else',
  'La barre latérale s’efface, un minuteur démarre et les sites qui distraient attendent la pause.': 'The sidebar goes away, a timer starts and distracting sites wait for the break.',
  'Le mode lecture': 'Reading mode',
  'L’article, sans le reste': 'The article, without the rest',
  'Plus de publicités ni de menus. Choisissez la taille du texte, la police, ou écoutez l’article.': 'No more ads or menus. Choose the text size, the font, or listen to the article.',
  'Les dispositions': 'Layouts',
  'Vos fenêtres, remises en place': 'Your windows, back in place',
  'Enregistrez vos fenêtres comme elles sont, sur tous vos écrans, et retrouvez-les d’un raccourci.': 'Save your windows as they are, on all your screens, and bring them back with a shortcut.',
  'Ranger': 'Tidy',
  'Vos onglets du jour, par sujet': 'Today’s tabs, by topic',
  'Cliquez sur « Ranger » dans la liste du jour : Bro regroupe les onglets par sujet. « Nettoyer » les ferme.': 'Click “Tidy” in today’s list: Bro groups the tabs by topic. “Clean” closes them.',
  'Cacher la barre latérale': 'Hide the sidebar',
  'Toute la place pour la page': 'All the room for the page',
  'Un raccourci cache la barre latérale. Approchez la souris du bord gauche pour la revoir.': 'A shortcut hides the sidebar. Move the pointer to the left edge to see it again.',
  'Sur votre iPhone': 'On your iPhone',
  'Les mêmes Spaces dans votre poche': 'The same Spaces in your pocket',
  'Vos Spaces, vos onglets épinglés et vos favoris passent par votre iCloud, du Mac à l’iPhone.': 'Your Spaces, pinned tabs and favorites go through your iCloud, from Mac to iPhone.',
  // In the demos.
  'Rechercher': 'Search',
  'Lisbonne': 'Lisbon',
  'lisbonne': 'lisbon',
  'Voyage à Lisbonne': 'Trip to Lisbon',
  'Billets': 'Tickets',
  'Carnet': 'Notes',
  'Musées': 'Museums',
  'Fichiers': 'Files',
  'Médias': 'Media',
  'Archives': 'Archive',
  'Bail Lyon.pdf': 'Lyon lease.pdf',
  'Recette.pdf': 'Recipe.pdf',
  'Photos.zip': 'Photos.zip',
  'Nuancier.sketch': 'Palette.sketch',
  'Facture.pdf': 'Invoice.pdf',
  'Hier': 'Yesterday',
  'Couleur, police': 'Color, font',
  'Mode sombre': 'Dark mode',
  '2 éléments cachés': '2 items hidden',
  'Automatique': 'Automatic',
  'Clair': 'Light',
  'Sombre': 'Dark',
  'Nouvel onglet': 'New tab',
  'Nouveau Space': 'New Space',
  'Nouveau dossier': 'New folder',
  'Nouveau Little Bro': 'New Little Bro',
  'Fenêtre privée': 'Private window',
  'Capturer la page': 'Capture the page',
  'Ouvrir en split': 'Open in split',
  'Dossier': 'Folder',
  'Intensité': 'Intensity',
  'Texte': 'Text',
  'Couleur': 'Color',
  'Garder': 'Keep',
  'Split': 'Split',
  'Combien de temps faut-il ?': 'How long does it take?',
  'Environ 40 minutes, dont 25 de cuisson.': 'About 40 minutes, 25 of them in the oven.',
  'Dans la page': 'In the page',
  'La tour de Belém': 'Belém Tower',
  'Une tour du XVIᵉ siècle au bord du Tage. Elle se visite du mardi au dimanche.': 'A 16th-century tower on the river Tagus. Open Tuesday to Sunday.',
  'Le prix a changé': 'The price changed',
  'Casque audio': 'Headphones',
  'Laisser Claude agir dans vos pages ?': 'Let Claude act in your pages?',
  'Autoriser': 'Allow',
  'Refuser': 'Deny',
  'Claude agit dans Bro': 'Claude is acting in Bro',
  'Arrêter': 'Stop',
  'Nouveau': 'New',
  'Capture': 'Capture',
  'Tapez les touches…': 'Type the keys…',
  'Publicité': 'Ad',
  'Mémoire': 'Memory',
  'Général': 'General',
  'Apparence': 'Appearance',
  'Onglets et liens': 'Tabs and links',
  'Sites web': 'Websites',
  'Intelligence': 'Intelligence',
  'Raccourcis': 'Shortcuts',
  'Boosts': 'Boosts',
  'Mes filtres': 'My filters',
  'Enregistrer': 'Save',
  'Copiée': 'Copied',
  'Bureau': 'Office',
  'Maison': 'Home',
  'Cuisine': 'Cooking',
  'Aujourd’hui': 'Today',
  'Nettoyer': 'Clean',
  'Tarte aux pommes': 'Apple pie',
  'Pain maison': 'Homemade bread',
  'Vols': 'Flights',
  'Hôtels': 'Hotels',
});

// ---- Parts -------------------------------------------------------------------

const ROUNDED = 'M4 3h8a2 2 0 0 1 2 2v6a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2z';
// Bro's own icons (bro_icons.cc), on their 16 px grid.
const GLYPHS = {
  back: ['M10 3.5 5.5 8l4.5 4.5'], forward: ['M6 3.5 10.5 8 6 12.5'], chevron: ['M6 4l4 4-4 4'],
  reload: ['M12.8 9.2A5 5 0 1 1 11.6 4.4', 'M12.3 2.3v2.8H9.5'],
  plus: ['M8 3.5v9M3.5 8h9'], x: ['M4.5 4.5l7 7M11.5 4.5l-7 7'], more: ['M3.5 8h.01M8 8h.01M12.5 8h.01'],
  split: [ROUNDED, 'M8 3v10'], side: [ROUNDED, 'M6 3v10'],
  folder: ['M2 4.6c0-.6.4-1.1 1-1.1h3.2l1.5 1.6H13c.6 0 1 .4 1 1v5.8c0 .6-.4 1.1-1 1.1H3c-.6 0-1-.5-1-1.1z'],
  folderOpen: ['M2 11.5V4.6c0-.6.4-1.1 1-1.1h3.2l1.5 1.6H12c.6 0 1 .4 1 1v1', 'M2.2 12.6 4 7.8c.2-.4.5-.7 1-.7h8.8c.6 0 1 .6.8 1.1l-1.5 4c-.2.5-.6.8-1.1.8H3c-.5 0-.9-.2-.8-.4z'],
  eye: ['M1.5 8S3.9 3.5 8 3.5 14.5 8 14.5 8 12.1 12.5 8 12.5 1.5 8 1.5 8z', 'M8 6a2 2 0 1 1 0 4 2 2 0 0 1 0-4z'],
  eyeOff: ['M6.6 3.7c.4-.1.9-.2 1.4-.2 4.1 0 6.5 4.5 6.5 4.5s-.7 1.3-1.9 2.5M4.1 5C2.4 6.2 1.5 8 1.5 8s2.4 4.5 6.5 4.5c1.1 0 2.1-.3 2.9-.8', 'M6.6 6.6a2 2 0 0 0 2.8 2.8', 'M2.5 2.5l11 11'],
  moon: ['M13.5 8.8A5.6 5.6 0 1 1 7.2 2.5a5 5 0 0 0 6.3 6.3z'],
  import: ['M8 2.5v7M5 6.8l3 3 3-3', 'M2.5 10.5v2c0 .6.4 1 1 1h9c.6 0 1-.4 1-1v-2'],
  search: ['M7 2.8a4.2 4.2 0 1 1 0 8.4 4.2 4.2 0 0 1 0-8.4z', 'M10.2 10.2l3.3 3.3'],
  sliders: ['M2.5 5h6M12 5h1.5M2.5 11H4M7.5 11h6', 'M10.2 3.3a1.7 1.7 0 1 1 0 3.4 1.7 1.7 0 0 1 0-3.4z', 'M5.8 9.3a1.7 1.7 0 1 1 0 3.4 1.7 1.7 0 0 1 0-3.4z'],
  shield: ['M8 2 3 4v3.6c0 3 2.1 5.4 5 6.4 2.9-1 5-3.4 5-6.4V4z'],
  file: ['M4 2.5h5l3 3v8H4z', 'M9 2.5v3h3'], image: [ROUNDED, 'M2.5 11.5 6 8l2.5 2.5L10.5 9l3 2.5'],
  archive: ['M2.5 3.5h11v3h-11z', 'M3.5 6.5v6h9v-6', 'M6.5 9h3'],
  brush: ['M13 3 7.5 8.5M6.8 9a2.2 2.2 0 0 1 .2 3c-1 1.2-3.2 1.2-4.5.7 1.2-.5 1-1.500 1.300-2.500A2.100 2.100 0 0 1 6.800 9z'],
  target: ['M8 2.500a5.500 5.500 0 1 1 0 11 5.500 5.500 0 0 1 0-11z', 'M8 6a2 2 0 1 1 0 4 2 2 0 0 1 0-4z'],
  window: ['M4 3.500h8a1.500 1.500 0 0 1 1.500 1.500v6a1.500 1.500 0 0 1-1.500 1.500H4A1.500 1.500 0 0 1 2.500 11V5A1.500 1.500 0 0 1 4 3.500z', 'M2.500 6.200h11'],
  capture: ['M2.500 5.500v-2c0-.6.4-1 1-1h2M10.500 2.500h2c.6 0 1 .4 1 1v2M13.500 10.500v2c0 .6-.4 1-1 1h-2M5.500 13.500h-2c-.6 0-1-.4-1-1v-2'],
  expand: ['M9.500 3h3.500v3.500M13 3 9 7M6.500 13H3V9.500M3 13l4-4'],
  play: ['M5.500 3.500v9l7-4.500z'], pause: ['M5.500 4v8M10.500 4v8'],
  link: ['M6.800 9.200l2.400-2.400', 'M7.500 4.800 9 3.300a2.600 2.600 0 0 1 3.700 3.700l-1.500 1.500M8.500 11.200 7 12.700A2.600 2.600 0 0 1 3.300 9l1.500-1.500'],
  code: ['M5.500 4.500 2 8l3.500 3.500M10.500 4.500 14 8l-3.500 3.500'],
  sparkle: ['M8 2.500 9.400 6.600 13.500 8 9.400 9.400 8 13.500 6.600 9.400 2.500 8l4.100-1.400z'],
  bell: ['M4 11V7.500a4 4 0 0 1 8 0V11l1 1H3z', 'M6.800 13.800h2.400'], bot: ['M4 5.500h8c.8 0 1.500.7 1.500 1.500v4c0 .8-.7 1.500-1.500 1.500H4c-.8 0-1.500-.7-1.500-1.500V7c0-.8.7-1.500 1.500-1.500z', 'M8 5.500V3M6 8.500v1M10 8.500v1'],
  keyboard: ['M3 4.500h10c.6 0 1 .4 1 1v5c0 .6-.4 1-1 1H3c-.6 0-1-.4-1-1v-5c0-.6.4-1 1-1z', 'M4.800 7h.01M8 7h.01M11.200 7h.01M5.500 9.300h5'],
  bars: ['M3.500 13V9M8 13V3.500M12.500 13V7'], grid: ['M3 3h4v4H3zM9 3h4v4H9zM3 9h4v4H3zM9 9h4v4H9z'],
  book: ['M8 4.200C6.500 3.200 4.500 3 2.500 3v9c2 0 4 .2 5.500 1.200 1.500-1 3.500-1.200 5.500-1.200V3c-2 0-4 .2-5.500 1.200z', 'M8 4.200v9'],
  clock: ['M8 2.500a5.500 5.500 0 1 1 0 11 5.500 5.500 0 0 1 0-11z', 'M8 5v3l2 1.500'],
  screens: ['M2 3.500h8v6H2z', 'M12 6.500h2v6H6v-1'], clean: ['M3 4.500h10M5 8h6M7 11.500h2'],
  phone: ['M5.500 2h5c.6 0 1 .4 1 1v10c0 .6-.4 1-1 1h-5c-.6 0-1-.4-1-1V3c0-.6.4-1 1-1z', 'M7.300 12h1.400'],
  star: ['M8 2.500l1.700 3.500 3.800.5-2.800 2.700.7 3.800L8 11.200 4.600 13l.7-3.800L2.500 6.500 6.300 6z'], group: ['M3 3h10v10H3z', 'M6 11h.01M8 11h.01M10 11h.01'],
};
const gl = (name, size, color, x) => ce('svg', { width: size || 14, height: size || 14, viewBox: '0 0 16 16', fill: 'none', stroke: color || 'currentColor', strokeWidth: name === 'more' ? 2.2 : 1.4, strokeLinecap: 'round', strokeLinejoin: 'round', style: Object.assign({ display: 'block', flex: 'none' }, x) }, GLYPHS[name].map((d, i) => ce('path', { key: i, d })));
const box = (style, ...kids) => ce('div', { style }, ...kids);
const abs = (l, t, w, hh, x) => Object.assign({ position: 'absolute', left: l, top: t, width: w, height: hh }, x);
const rowC = x => Object.assign({ display: 'flex', alignItems: 'center' }, x);
const ink = a => `rgba(var(--s-ln),${a})`;
const PANEL = { background: 'var(--s-surf)', boxShadow: `0 0 0 1px ${ink(0.1)}, var(--s-lift)` };
const COLORS = ['#0057FF', '#7C6CFF', '#E58BF0', '#FF8A5B', '#34C38F', '#5BB4FF'];
const key = (t, on) => ce('span', { style: rowC({ justifyContent: 'center', minWidth: 24, height: 24, padding: '0 7px', borderRadius: 6, fontSize: 12.5, fontWeight: 600, color: on ? '#fff' : 'var(--s-ink)', background: on ? '#0057FF' : ink(0.08), boxShadow: `inset 0 -1px 0 ${ink(0.1)}`, transition: 'background 200ms, color 200ms' }) }, t);
// A pointer, in the demo's pixels.
const ptr = (l, t, on, ms) => cursorAt(l + 'px', t + 'px', on !== false, ms);

// A word typed letter by letter, from when it is mounted.
function Typed({ text, ms }) {
  const [n, setN] = useState(0);
  useEffect(() => {
    const id = setInterval(() => setN(k => Math.min(text.length, k + 1)), ms || 70);
    return () => clearInterval(id);
  }, []);
  return ce('span', null, text.slice(0, n));
}
// A number going from one value to the other, for the bars that fill.
const fill = (w, color, x) => box(Object.assign({ height: 4, borderRadius: 2, background: ink(0.12), overflow: 'hidden' }, x), box({ height: '100%', width: w, borderRadius: 2, background: color, transition: 'width 900ms ease' }));

// The Space's name, its eye and its "…" as in the sidebar.
const spaceRow = (name, color, o = {}) => box(rowC({ height: 30, padding: '0 4px 0 8px', gap: 8, fontWeight: 600 }),
  box({ width: 8, height: 8, borderRadius: '50%', background: color, flex: 'none', transition: 'background 500ms' }),
  box({ flex: 1, whiteSpace: 'nowrap', overflow: 'hidden' }, name),
  box(rowC({ gap: 2, opacity: o.show ? 1 : 0, transition: 'opacity 180ms', color: 'var(--s-fg3)' }),
    box({ width: 22, height: 22, borderRadius: 6, display: 'grid', placeItems: 'center', color: o.off ? color : 'inherit', background: o.off ? 'var(--s-accsoft)' : o.hot ? ink(0.08) : 'transparent', transition: 'background 200ms' }, gl(o.off ? 'eyeOff' : 'eye')),
    box({ width: 22, height: 22, display: 'grid', placeItems: 'center' }, gl('more'))));

// The page's bar: back, forward, reload, the address in the middle.
const pageBar = (address, o = {}) => box(rowC({ position: 'relative', height: 34, flex: 'none', padding: '0 10px', gap: 8, color: 'var(--s-fg3)', borderBottom: `1px solid ${ink(0.06)}` }),
  gl('back', 13), gl('forward', 13, null, { opacity: 0.45 }), gl('reload', 13),
  box(rowC({ position: 'absolute', left: '50%', top: 5, height: 24, transform: 'translateX(-50%)', padding: '0 12px', gap: 7, borderRadius: 8, fontSize: 12.5, fontWeight: 500, whiteSpace: 'nowrap', color: 'var(--s-ink)', background: o.hot ? ink(0.08) : 'transparent', transition: 'background 200ms' }),
    o.icon || null, address),
  box({ flex: 1 }), ...(o.tools || []), gl('shield', 13), gl('sliders', 13));

// A window: its sidebar and its page. `o`: side (its views), bar, body, w
// (the sidebar's width, 0 when hidden), tint (a background).
const bro = (o, ...over) => ce('div', { style: FRAME },
  o.tint ? box({ position: 'absolute', inset: 0, background: o.tint, opacity: o.tintOpacity || 0.14, transition: 'background 600ms, opacity 400ms' }) : null,
  box({ position: 'absolute', left: 0, top: 0, bottom: 0, width: SB_W, padding: 10, transform: `translateX(${o.w === 0 ? -SB_W : 0}px)`, transition: tr('transform', 420) }, ...(o.side || [])),
  box({ position: 'absolute', left: o.w === 0 ? 8 : SB_W, right: 8, top: 8, bottom: 8, borderRadius: 10, background: 'var(--s-card)', boxShadow: `0 0 0 1px ${ink(0.06)}`, overflow: 'hidden', display: 'flex', flexDirection: 'column', transition: tr('left', 420) },
    o.bar || null, box({ position: 'relative', flex: 1, overflow: 'hidden' }, o.body)),
  ...over);
// A page of nothing in particular.
const filler = (accent, x) => box(Object.assign({ position: 'absolute', inset: 0, padding: 18, display: 'flex', flexDirection: 'column', gap: 11 }, x),
  box({ height: 110, borderRadius: 10, background: accent, opacity: 0.4, transition: 'background 500ms', flex: 'none' }), line('52%', { height: 10 }), line('86%'), line('78%'), line('64%'), line('82%'), line('46%'));
const ROWS = () => [['mail.google.com', 'Gmail'], ['notion.so', 'Notion'], ['figma.com', 'Figma'], ['youtube.com', 'YouTube']];
const tabRows = (active, list) => (list || ROWS()).map(([d, n], k) => row(d, n, { key: k, background: k === active ? ink(0.09) : 'transparent' }));
const side = (...kids) => [box({ height: 18 }), ...kids];

// ---- The news ------------------------------------------------------------------

function AddressDemo() {
  const i = useLoop([1500, 700, 2000, 2600]);
  const open = i === 1 || i === 2, there = i === 3;
  const result = (icon, text, on) => box(rowC({ height: 34, padding: '0 10px', gap: 10, borderRadius: 8, background: on ? ink(0.08) : 'transparent' }), icon, text);
  return bro({
    side: side(spaceRow(T('Perso'), COLORS[0]), ...tabRows(2)),
    bar: pageBar(there ? 'wikipedia.org' : 'figma.com', { hot: i === 1, icon: there ? null : fav('figma.com', 13) }),
    body: ce('div', { key: there ? 'w' : 'f', style: { position: 'absolute', inset: 0, animation: 'ob-in 400ms ease both' } }, filler(there ? COLORS[3] : COLORS[1])),
  },
  open ? ce('div', { key: 'field', style: Object.assign(abs(SB_W + 70, 44, 380, 'auto'), PANEL, { borderRadius: 14, padding: 8, animation: 'ob-pop 260ms ease both', zIndex: 4 }) },
    box(rowC({ height: 38, padding: '0 10px', gap: 10, fontSize: 15, fontWeight: 500 }), gl('search', 15, 'var(--s-fg3)'), i === 2 ? ce(Typed, { key: 't', text: T('lisbonne'), ms: 110 }) : ce('span', { style: { background: 'var(--s-accsoft)', borderRadius: 4, padding: '2px 4px' } }, 'figma.com')),
    i === 2 ? ce('div', { key: 'r', style: { animation: 'ob-in 300ms ease 700ms both' } },
      result(gl('search', 14, 'var(--s-fg3)'), T('Lisbonne'), true),
      result(fav('docs.google.com'), T('Voyage à Lisbonne'))) : null) : null,
  ptr(there ? 560 : 448, there ? 250 : open ? 140 : i === 0 ? 24 : 24, true, 700));
}

function LibraryDemo() {
  const i = useLoop([2100, 2100, 2100, 2100, 2100]);
  const S = [['file', 'Fichiers'], ['image', 'Médias'], ['archive', 'Archives'], ['brush', 'Boosts'], ['target', 'Spaces']];
  const item = (icon, name, note) => box(rowC({ height: 44, gap: 11, padding: '0 8px' }), icon,
    box({ minWidth: 0 }, box({ fontWeight: 500, whiteSpace: 'nowrap' }, name), box({ fontSize: 11, color: 'var(--s-fg3)', marginTop: 2 }, note)));
  const doc = c => box({ width: 26, height: 30, borderRadius: 5, background: c, opacity: 0.85, flex: 'none' });
  const dot = (a, b) => box({ width: 26, height: 26, borderRadius: '50%', background: `linear-gradient(135deg, ${a}, ${b})`, flex: 'none' });
  const lists = [
    [['Bail Lyon.pdf', '1,2 Mo', 0], ['Recette.pdf', '340 Ko', 3], ['Photos.zip', '84 Mo', 4], ['Nuancier.sketch', '6 Mo', 2], ['Facture.pdf', '96 Ko', 5]].map(([n, s, c]) => item(doc(COLORS[c]), T(n), EN ? s.replace(',', '.').replace('Mo', 'MB').replace('Ko', 'KB') : s)),
    [box({ display: 'grid', gridTemplateColumns: '1fr 1fr', gap: 8, padding: 4 }, [0, 3, 4, 2, 5, 1].map((c, k) => box({ height: k % 3 ? 62 : 78, borderRadius: 8, background: `linear-gradient(160deg, ${COLORS[c]}, ${COLORS[(c + 2) % 6]})`, opacity: 0.85 })))],
    [['figma.com', 'Figma'], ['notion.so', 'Notion'], ['youtube.com', 'YouTube'], ['linear.app', 'Linear'], ['slack.com', 'Slack']].map(([d, n]) => item(fav(d, 20), n, T('Hier'))),
    [['wikipedia.org', 'Couleur, police', 0], ['github.com', 'Mode sombre', 1], ['lemonde.fr', '2 éléments cachés', 3]].map(([n, s, c]) => item(box({ width: 26, height: 26, borderRadius: 8, background: COLORS[c], display: 'grid', placeItems: 'center', flex: 'none' }, gl('brush', 14, '#fff')), n, T(s))),
    [['Perso', 0, 1], ['Travail', 2, 3], ['Client', 4, 5]].map(([n, a, b]) => item(dot(COLORS[a], COLORS[b]), T(n), '')),
  ];
  return ce('div', { style: FRAME },
    box({ position: 'absolute', left: 0, top: 0, bottom: 0, width: 76, padding: '0 5px', display: 'flex', flexDirection: 'column', justifyContent: 'center', gap: 12 },
      S.map(([g, n], k) => box({ height: 56, flex: 'none', borderRadius: 10, display: 'flex', flexDirection: 'column', alignItems: 'center', justifyContent: 'center', gap: 5, fontSize: 10.5, fontWeight: 500, color: k === i ? 'var(--s-ink)' : 'var(--s-fg3)', background: k === i ? ink(0.09) : 'transparent', transition: 'background 250ms, color 250ms' }, gl(g, 20), T(n)))),
    box({ position: 'absolute', left: 78, top: 8, bottom: 8, width: 246, borderRadius: 10, background: 'var(--s-card)', boxShadow: `0 0 0 1px ${ink(0.06)}`, padding: 12, overflow: 'hidden' },
      ce('div', { key: i, style: { animation: 'ob-up 420ms cubic-bezier(.22,1,.36,1) both' } },
        box({ fontSize: 15, fontWeight: 700, margin: '4px 8px 10px' }, T(S[i][1])),
        box(rowC({ height: 28, margin: '0 8px 8px', padding: '0 9px', gap: 7, borderRadius: 8, background: ink(0.06), color: 'var(--s-fg3)', fontSize: 12 }), gl('search', 13), T('Rechercher')), ...lists[i])),
    box({ position: 'absolute', left: 332, right: 8, top: 8, bottom: 8, borderRadius: 10, background: 'var(--s-card)', boxShadow: `0 0 0 1px ${ink(0.06)}`, overflow: 'hidden', opacity: 0.6 }, filler(COLORS[1])),
    ptr(44, 53 + i * 68, true, 500));
}

const SERVICES = [['Netflix', '#E50914'], ['Disney+', '#1B4DE4'], ['Prime Video', '#0F79AF'], ['Spotify', '#17A34A'], ['Deezer', '#A238FF'], ['HBO Max', '#5B2BD9'], ['Canal+', '#1F2230'], ['Apple TV', '#3A3D4D']];
const streams = (i, w) => SERVICES.map(([n, c], k) => box(rowC({ justifyContent: 'center', width: w, height: 34, borderRadius: 9, background: c, color: '#fff', fontSize: 12, fontWeight: 700, opacity: i === k ? 1 : 0.5, transform: i === k ? 'translateY(-3px)' : 'none', transition: 'opacity 300ms, transform 300ms' }), n));
function StreamDemo() {
  const i = useLoop(SERVICES.map(() => 1500));
  const [n, c] = SERVICES[i], music = i === 3 || i === 4;
  return bro({ side: side(spaceRow(T('Perso'), COLORS[0]), ...tabRows(-1), box(rowC({ height: 32, padding: '0 8px', gap: 10, borderRadius: 8, background: ink(0.09) }), box({ width: 16, height: 16, borderRadius: 4, background: c, transition: 'background 300ms' }), n)),
    bar: pageBar(n.toLowerCase().replace(/[ +]/g, m => m === '+' ? 'plus' : '') + '.com'),
    body: box({ position: 'absolute', inset: 0, padding: 16, display: 'flex', flexDirection: 'column', gap: 14 },
      box({ position: 'relative', flex: 1, borderRadius: 12, background: `linear-gradient(150deg, ${c}, #0B0D18)`, overflow: 'hidden', color: '#fff' },
        ce('div', { key: i, style: { position: 'absolute', inset: 0, display: 'grid', placeItems: 'center', animation: 'ob-in 350ms ease both' } },
          box({ display: 'flex', flexDirection: 'column', alignItems: 'center', gap: 14 },
            box({ width: 54, height: 54, borderRadius: music ? 14 : '50%', background: 'rgba(255,255,255,0.18)', display: 'grid', placeItems: 'center' }, music ? box({ display: 'flex', alignItems: 'flex-end', gap: 3, height: 22 }, [14, 22, 10, 18].map((hh, k) => box({ width: 4, height: hh, borderRadius: 2, background: '#fff' }))) : gl('play', 26, '#fff')),
            box({ fontSize: 22, fontWeight: 700 }, n))),
        ce('div', { key: 'p' + i, style: { position: 'absolute', left: 18, right: 18, bottom: 16, height: 4, borderRadius: 2, background: 'rgba(255,255,255,0.25)', overflow: 'hidden' } }, box({ height: '100%', background: '#fff', transformOrigin: 'left', animation: 'nw-fill 1500ms linear both' }))),
      box({ display: 'grid', gridTemplateColumns: 'repeat(4, 1fr)', gap: 8 }, streams(i, '100%'))) });
}

const PAIRS = [['#0057FF', '#B06BFF', 205, 290], ['#FF6B6B', '#FFB347', 10, 50], ['#12B886', '#4DABF7', 155, 205], ['#845EF7', '#F06595', 265, 330]];
const onDisc = (hue, r) => ({ left: 75 + Math.sin(hue * Math.PI / 180) * r - 10, top: 75 - Math.cos(hue * Math.PI / 180) * r - 10 });
const WHEEL = 'radial-gradient(circle, #fff 0%, rgba(255,255,255,0) 68%), conic-gradient(#ff5f6d, #ffb347, #ffe66d, #51cf66, #22b8cf, #4c6ef5, #9775fa, #f06595, #ff5f6d)';
function GradientDemo() {
  const i = useLoop([2000, 2000, 2000, 2000]);
  const [a, b, ha, hb] = PAIRS[i], A = onDisc(ha, 52), B = onDisc(hb, 52);
  const knob = (c, p) => box({ position: 'absolute', left: p.left, top: p.top, width: 20, height: 20, borderRadius: '50%', background: c, border: '3px solid #fff', boxShadow: '0 2px 6px rgba(0,0,0,0.3)', transition: tr('left, top, background', 800) });
  return ce('div', { style: FRAME },
    PAIRS.map(([x, y], k) => box({ position: 'absolute', inset: 0, background: `linear-gradient(140deg, ${x}, ${y})`, opacity: k === i ? 0.42 : 0, transition: 'opacity 900ms' })),
    box({ position: 'absolute', left: 0, top: 0, bottom: 0, width: SB_W, padding: 10 }, ...side(spaceRow(T('Perso'), a, { show: true }), ...tabRows(0))),
    box({ position: 'absolute', left: SB_W, right: 8, top: 8, bottom: 8, borderRadius: 10, background: 'var(--s-card)', overflow: 'hidden' }, pageBar('mail.google.com'), box({ position: 'relative', height: '100%' }, filler(a))),
    ce('div', { style: Object.assign(abs(184, 66, 190, 'auto'), PANEL, { borderRadius: 16, padding: 20, zIndex: 3 }) },
      box({ position: 'relative', width: 150, height: 150, borderRadius: '50%', background: WHEEL }, knob(b, B), knob(a, A)),
      box({ marginTop: 16, height: 14, borderRadius: 7, background: `linear-gradient(90deg, ${a}, ${b})` })),
    ptr(204 + B.left + 12, 86 + B.top + 12, true, 800));
}

const ICONS = ['app', 'nuit', 'bleu', 'aurore', 'encre', 'papier', 'couchant', 'verre', 'contour', 'retro', 'pixel', 'plan'];
const ICON_DATA = { app: '{{ICON:app}}', nuit: '{{ICON:nuit}}', bleu: '{{ICON:bleu}}', aurore: '{{ICON:aurore}}', encre: '{{ICON:encre}}', papier: '{{ICON:papier}}', couchant: '{{ICON:couchant}}', verre: '{{ICON:verre}}', contour: '{{ICON:contour}}', retro: '{{ICON:retro}}', pixel: '{{ICON:pixel}}', plan: '{{ICON:plan}}' };
// The classic one is see-through: on its own plate, or white would hide it.
const appIcon = (n, z) => ce('img', { src: ICON_DATA[n], alt: '', width: z, height: z, style: { display: 'block', flex: 'none', borderRadius: z * 0.198, background: n === 'app' ? 'linear-gradient(200deg, #DDE2F0, #C3CADF)' : 'none' } });
function IconsDemo() {
  const i = useLoop(ICONS.map(() => 1100));
  return ce('div', { style: FRAME },
    box({ position: 'absolute', inset: 0, background: 'linear-gradient(150deg, #5B7CFF, #B98BFF)', opacity: 0.18 }),
    box({ position: 'absolute', left: 0, right: 0, top: 34, display: 'grid', gridTemplateColumns: 'repeat(6, 72px)', justifyContent: 'center', gap: '16px 26px' },
      ICONS.map((n, k) => box({ display: 'flex', flexDirection: 'column', alignItems: 'center', gap: 6 }, appIcon(n, 72), box({ width: 6, height: 6, borderRadius: '50%', background: k === i ? 'var(--s-acc)' : 'transparent', transition: 'background 200ms' })))),
    box(rowC({ position: 'absolute', left: '50%', bottom: 26, transform: 'translateX(-50%)', gap: 12, padding: '10px 14px', borderRadius: 22, background: ink(0.1) }),
      [0, 4].map(c => box({ width: 48, height: 48, borderRadius: 12, background: COLORS[c], opacity: 0.35 })),
      ce('div', { key: i, style: { animation: 'ob-in 350ms ease both' } }, appIcon(ICONS[i], 56)),
      [2, 3].map(c => box({ width: 48, height: 48, borderRadius: 12, background: COLORS[c], opacity: 0.35 }))));
}

const LIGHT = { '--s-surf': '#FFFFFF', '--s-sub': '#E3E6F0', '--s-card': '#F7F8FC', '--s-ink': '#12152B', '--s-fg3': '#6E7393', '--s-ln': '20,26,60' };
const DARK = { '--s-surf': '#161C3D', '--s-sub': '#2B3263', '--s-card': '#0E1330', '--s-ink': '#F3F4FB', '--s-fg3': '#9095B2', '--s-ln': '255,255,255' };
function ThemeDemo() {
  const i = useLoop([2000, 2000, 2400]);
  const pane = (theme, clip) => box(Object.assign({ position: 'absolute', inset: 0, background: 'var(--s-surf)', color: 'var(--s-ink)', clipPath: clip, transition: tr('clip-path', 800) }, theme),
    box({ position: 'absolute', left: 0, top: 0, bottom: 0, width: SB_W, padding: 10 }, ...side(spaceRow(T('Perso'), COLORS[0]), ...tabRows(1))),
    box({ position: 'absolute', left: SB_W, right: 8, top: 8, bottom: 8, borderRadius: 10, background: 'var(--s-card)', boxShadow: `0 0 0 1px ${ink(0.06)}`, overflow: 'hidden' }, pageBar('notion.so'), box({ position: 'relative', height: '100%' }, filler(COLORS[1]))));
  // Automatic: half and half.
  const at = [50, 100, 0][i];
  return ce('div', { style: FRAME }, pane(DARK, 'inset(0 0 0 0)'), pane(LIGHT, `inset(0 ${100 - at}% 0 0)`),
    box(rowC({ position: 'absolute', left: '50%', bottom: 26, transform: 'translateX(-50%)', padding: 4, gap: 2, borderRadius: 12, background: '#1B2148', color: '#fff', fontSize: 13, fontWeight: 600, boxShadow: 'var(--s-lift)' }),
      ['Automatique', 'Clair', 'Sombre'].map((n, k) => box({ width: 112, height: 34, borderRadius: 9, display: 'grid', placeItems: 'center', background: k === i ? '#0057FF' : 'transparent', transition: 'background 300ms' }, T(n)))),
    cursorAt(`calc(50% + ${(i - 1) * 114 + 12}px)`, '318px', true, 600));
}

function PlusDemo() {
  const i = useLoop([1300, 900, 900, 900, 900, 900, 900]);
  const open = i > 0, M = [['target', 'Nouveau Space'], ['folder', 'Nouveau dossier'], ['window', 'Nouveau Little Bro'], ['eye', 'Fenêtre privée'], ['capture', 'Capturer la page'], ['split', 'Ouvrir en split'], ['plus', 'Nouvel onglet']];
  const on = open ? M.length - i : -1;
  return bro({ side: side(spaceRow(T('Perso'), COLORS[0]), ...tabRows(0)), bar: pageBar('mail.google.com'), body: filler(COLORS[0]) },
    box(rowC({ position: 'absolute', left: 12, bottom: 12, width: SB_W - 24, justifyContent: 'space-between', color: 'var(--s-fg2)' }),
      gl('archive', 16), box(rowC({ gap: 10 }), [0, 1, 3].map(c => box({ width: 8, height: 8, borderRadius: '50%', background: c ? ink(0.3) : COLORS[0] }))),
      box({ width: 26, height: 26, borderRadius: 8, display: 'grid', placeItems: 'center', background: open ? ink(0.1) : 'transparent' }, gl('plus', 16, null, { transform: `rotate(${open ? 45 : 0}deg)`, transition: tr('transform', 300) }))),
    open ? ce('div', { key: 'menu', style: Object.assign({ position: 'absolute', left: 24, bottom: 48, width: 222, padding: 6, borderRadius: 14, zIndex: 4, animation: 'ob-up 240ms ease both' }, PANEL) },
      M.map(([g, n], k) => box(rowC({ height: 32, padding: '0 10px', gap: 11, borderRadius: 8, background: k === on ? ink(0.09) : 'transparent', transition: 'background 120ms', fontWeight: 500 }), gl(g, 15, 'var(--s-fg2)'), T(n)))) : null,
    ptr(open ? 150 : 178, open ? 326 - (M.length - on) * 32 + 14 : 356, true, 420));
}

function EyeDemo() {
  const i = useLoop([1200, 1100, 2600, 1400]);
  const only = i === 2, near = i > 0;
  const rows = [['mail.google.com', 'Gmail', 1], ['notion.so', 'Notion', 0], ['web.whatsapp.com', 'WhatsApp', 1], ['figma.com', 'Figma', 0], ['calendar.google.com', T('Agenda'), 0], ['youtube.com', 'YouTube', 1], ['drive.google.com', 'Drive', 0]];
  return ce('div', { style: FRAME },
    sidebar(box({ height: 18 }), spaceRow(T('Perso'), COLORS[0], { show: near, hot: near, off: only }), box({ height: 4 }),
      rows.map(([d, n, o], k) => { const hide = only && !o;
        return ce('div', { key: k, style: { height: hide ? 0 : 32, opacity: hide ? 0 : 1, overflow: 'hidden', transition: `height 480ms ${EASE} ${hide ? 200 : 0}ms, opacity 260ms ease ${hide ? 150 : 120}ms` } },
          box(rowC({ height: 32, padding: '0 8px', gap: 10 }), fav(d, 16, { filter: o ? 'none' : 'grayscale(1)', opacity: o ? 1 : 0.45 }), box({ flex: 1, color: o ? 'var(--s-ink)' : 'var(--s-fg3)' }, n))); })),
    page(COLORS[5]), ptr(near ? 156 : 120, near ? 42 : 190, true, 700));
}

function DropDemo() {
  const i = useLoop([900, 1300, 2000, 900, 1300, 2000]);
  const split = i >= 3, over = i % 3 === 1, done = i % 3 === 2;
  const half = (g, n, on) => box(rowC({ flex: 1, justifyContent: 'center', gap: 6, borderRadius: 7, fontSize: 12, fontWeight: 600, color: on ? '#fff' : 'var(--s-fg2)', background: on ? '#0057FF' : ink(0.07), transition: 'background 200ms' }), gl(g, 14), T(n));
  const list = done && !split
    ? [box(rowC({ height: 32, padding: '0 8px', gap: 10, fontWeight: 600 }), gl('folderOpen', 16, 'var(--s-acc)'), T('Nouveau dossier')), row('figma.com', 'Figma', { paddingLeft: 26 }), row('notion.so', 'Notion', { paddingLeft: 26 }), row('youtube.com', 'YouTube')]
    : done
      ? [box(rowC({ height: 34, gap: 2, padding: 2, borderRadius: 9, background: ink(0.09) }), box(rowC({ flex: 1, justifyContent: 'center', gap: 7, fontSize: 12 }), fav('figma.com', 14), 'Figma'), box({ width: 1, height: 16, background: ink(0.15) }), box(rowC({ flex: 1, justifyContent: 'center', gap: 7, fontSize: 12 }), fav('notion.so', 14), 'Notion')), row('youtube.com', 'YouTube')]
      : [over ? box({ height: 32, display: 'flex', gap: 4 }, half('folder', 'Dossier', !split), half('split', 'Split', split)) : row('figma.com', 'Figma', { background: ink(0.09) }), row('youtube.com', 'YouTube'), row('notion.so', 'Notion', { opacity: over ? 0.35 : 1 })];
  const two = done && split, pane = (c, d) => box({ position: 'relative', flex: 1, borderRadius: 10, background: 'var(--s-card)', boxShadow: `0 0 0 1px ${ink(0.06)}`, overflow: 'hidden' }, pageBar(d), box({ position: 'relative', height: '100%' }, filler(c)));
  return ce('div', { style: FRAME },
    box({ position: 'absolute', left: 0, top: 0, bottom: 0, width: SB_W, padding: 10 }, box({ height: 18 }), spaceRow(T('Perso'), COLORS[0]), ...list),
    box({ position: 'absolute', left: SB_W, right: 8, top: 8, bottom: 8, display: 'flex', gap: 8 }, pane(COLORS[1], 'figma.com'), two ? ce('div', { key: 'two', style: { flex: 1, display: 'flex', animation: 'ob-in 400ms ease both' } }, pane(COLORS[0], 'notion.so')) : null),
    over ? flyer({ key: 'f' + i, from: { left: 14, top: 122 }, to: { left: split ? 96 : 8, top: 76 }, dur: 600 },
      ce('div', { style: Object.assign(rowC({ position: 'relative', width: 104, height: 30, padding: '0 8px', gap: 8, borderRadius: 8, fontSize: 12.5 }), PANEL) }, fav('notion.so', 14), 'Notion', box({ position: 'absolute', right: 8, bottom: -10 }, ce(CURSOR)))) : null);
}

function FoldersDemo() {
  const i = useLoop([1700, 2400]), open = i === 1;
  const kids = [['drive.google.com', T('Billets')], ['docs.google.com', T('Carnet')], ['calendar.google.com', T('Musées')]];
  return bro({ side: side(spaceRow(T('Perso'), COLORS[0]), row('mail.google.com', 'Gmail'),
    box(rowC({ height: 32, padding: '0 8px', gap: 10, fontWeight: 500, whiteSpace: 'nowrap' }), gl(open ? 'folderOpen' : 'folder', 16, 'var(--s-acc)'), T('Voyage à Lisbonne')),
    box({ height: open ? 96 : 0, opacity: open ? 1 : 0, overflow: 'hidden', transition: `height 380ms ${EASE}, opacity 260ms ease` }, kids.map(([d, n]) => row(d, n, { paddingLeft: 26 }))),
    row('youtube.com', 'YouTube', { background: ink(0.09) }), row('figma.com', 'Figma')), bar: pageBar('youtube.com'), body: filler(COLORS[3]) },
    ptr(110, 102, true, 400));
}

function BoostDemo() {
  const i = useLoop([1500, 1700, 1700, 1700, 1900]);
  const tint = i >= 1, round = i >= 2, big = i >= 3, dark = i >= 4;
  const slider = (n, v) => box({ marginTop: 14 }, box({ fontSize: 12, color: 'var(--s-fg2)', marginBottom: 7 }, T(n)), fill(v, '#7C6CFF'));
  const fg = dark ? '#EDEBFF' : '#1B1E35';
  return ce('div', { style: FRAME },
    box({ position: 'absolute', inset: '8px 8px 8px 8px', borderRadius: 10, overflow: 'hidden', background: dark ? '#17132E' : tint ? '#F1EDFF' : '#FFFFFF', color: fg, transition: 'background 500ms, color 500ms' },
      box(rowC({ height: 46, padding: '0 22px', gap: 18, fontWeight: 700, background: tint ? '#7C6CFF' : '#E8E9EE', color: tint ? '#fff' : '#1B1E35', transition: 'background 500ms, color 500ms' }), 'lemonde.fr'),
      box({ padding: '22px 24px', width: 430 },
        box({ fontFamily: round ? 'ui-rounded, system-ui' : 'Georgia, serif', fontSize: big ? 28 : 22, fontWeight: 700, lineHeight: 1.2, transition: 'font-size 400ms' }, T('La tour de Belém')),
        [92, 84, 96, 70].map(w => box({ height: big ? 9 : 7, width: w + '%', marginTop: 13, borderRadius: 4, background: fg, opacity: 0.22, transition: 'height 400ms' })),
        box({ marginTop: 18, height: 100, borderRadius: 10, background: tint ? '#7C6CFF' : '#C9CBD6', opacity: 0.55, transition: 'background 500ms' }))),
    ce('div', { style: Object.assign(abs('auto', 40, 220, 'auto', { right: 24 }), PANEL, { borderRadius: 16, padding: 16 }) },
      box(rowC({ gap: 9, fontWeight: 700 }), gl('brush', 15), 'Boost'),
      box({ marginTop: 14, height: 26, borderRadius: 13, background: 'linear-gradient(90deg, #ff5f6d, #ffb347, #51cf66, #22b8cf, #7C6CFF, #f06595)', position: 'relative' }, box({ position: 'absolute', top: 3, left: tint ? 130 : 8, width: 20, height: 20, borderRadius: '50%', background: '#fff', boxShadow: '0 1px 4px rgba(0,0,0,0.35)', transition: tr('left', 600) })),
      slider('Intensité', tint ? '70%' : '10%'), slider('Texte', big ? '65%' : '35%'),
      box(rowC({ marginTop: 18, justifyContent: 'space-between', fontSize: 13 }), T('Mode sombre'), box({ width: 34, height: 20, borderRadius: 10, background: dark ? '#34C759' : ink(0.2), position: 'relative', transition: 'background 250ms' }, box({ position: 'absolute', top: 2, left: dark ? 16 : 2, width: 16, height: 16, borderRadius: '50%', background: '#fff', transition: tr('left', 250) })))));
}

// Little Bro's and the preview's three buttons. `little`: over another app.
const floating = (little, i, at) => {
  const B = [['x', 'Fermer'], ['expand', 'Garder'], ['split', 'Split']];
  return [
    ce('div', { key: 'win', style: Object.assign(abs(little ? 170 : 130, 40, 380, 300), PANEL, { borderRadius: 14, overflow: 'hidden', animation: 'ob-pop 350ms ease both' }) },
      pageBar('wikipedia.org'), box({ position: 'relative', height: 266 }, filler(COLORS[3]))),
    ce('div', { key: 'pill', style: Object.assign(abs(little ? 562 : 522, 40, 44, 'auto'), PANEL, { borderRadius: 22, padding: 5, display: 'flex', flexDirection: 'column', gap: 4, animation: 'ob-in 300ms ease 200ms both' }) },
      B.map(([g], k) => box({ width: 34, height: 34, borderRadius: '50%', display: 'grid', placeItems: 'center', background: k === at ? ink(0.12) : 'transparent', transition: 'background 200ms' }, gl(g, 16)))),
    at >= 0 ? ce('div', { key: 'tip' + at, style: Object.assign(abs(little ? 614 : 574, 49 + at * 38, 'auto', 26), rowC({ padding: '0 10px', borderRadius: 8, fontSize: 12, fontWeight: 600, background: '#1B2148', color: '#fff', whiteSpace: 'nowrap', animation: 'ob-in 200ms ease both' })) }, T(B[at][1])) : null];
};
function SideDemo() {
  const i = useLoop([900, 1300, 1300, 1300]);
  return ce('div', { style: FRAME }, box({ position: 'absolute', inset: 0, background: 'linear-gradient(150deg, #34C38F, #5BB4FF)', opacity: 0.16 }),
    ...floating(true, i, i - 1), ptr(590, i ? 66 + (i - 1) * 38 : 220, true, 500));
}

function AskDemo() {
  const i = useLoop([2500, 3200]);
  return bro({ side: side(spaceRow(T('Perso'), COLORS[0]), ...tabRows(1)), bar: pageBar('notion.so'),
    body: box({ position: 'absolute', inset: 0 }, filler(COLORS[3]), box({ position: 'absolute', left: 14, top: 183, width: '74%', height: 22, borderRadius: 6, background: '#FFD43B', opacity: i === 1 ? 0.35 : 0, transition: 'opacity 500ms 500ms' })) },
    i === 0 ? ce('div', { key: 'ask', style: Object.assign(abs(SB_W + 60, 70, 390, 'auto'), PANEL, { borderRadius: 14, padding: 10, animation: 'ob-pop 260ms ease both' }) },
      box(rowC({ height: 36, padding: '0 8px', gap: 10, fontSize: 15, fontWeight: 500 }), gl('sparkle', 16, 'var(--s-acc)'), ce(Typed, { text: T('Combien de temps faut-il ?'), ms: 60 })))
      : ce('div', { key: 'answer', style: Object.assign(abs('auto', 58, 290, 'auto', { right: 24 }), PANEL, { borderRadius: 16, padding: 18, animation: 'ob-up 450ms ease both' }) },
        box(rowC({ gap: 8, fontWeight: 600, fontSize: 12.5, color: 'var(--s-fg2)' }), gl('sparkle', 14, 'var(--s-acc)'), T('Combien de temps faut-il ?')),
        box({ marginTop: 10, fontSize: 15, lineHeight: 1.45, fontWeight: 600 }, T('Environ 40 minutes, dont 25 de cuisson.')),
        box(rowC({ marginTop: 14, gap: 8, fontSize: 12, color: 'var(--s-fg3)' }), box({ width: 10, height: 10, borderRadius: 3, background: '#FFD43B' }), T('Dans la page'))));
}

function LinkDemo() {
  const i = useLoop([1300, 900, 3400]), on = i === 2;
  return bro({ side: side(spaceRow(T('Perso'), COLORS[0]), ...tabRows(1)), bar: pageBar('notion.so'),
    body: box({ position: 'absolute', inset: 0, padding: 20, display: 'flex', flexDirection: 'column', gap: 13 }, line('46%', { height: 11 }), line('88%'), box(rowC({ gap: 8 }), line('22%'), box({ color: 'var(--s-acc)', fontWeight: 600, borderBottom: '1px solid currentColor' }, T('La tour de Belém')), line('30%')), line('80%'), line('86%'), line('60%'), line('74%')) },
    on ? ce('div', { key: 'c', style: Object.assign(abs(330, 130, 270, 'auto'), PANEL, { borderRadius: 14, overflow: 'hidden', animation: 'ob-up 350ms ease both' }) },
      box({ height: 92, background: 'linear-gradient(160deg, #FF8A5B, #5BB4FF)' }),
      box({ padding: 14 }, box({ fontWeight: 700, fontSize: 14 }, T('La tour de Belém')), box({ marginTop: 7, fontSize: 12.5, lineHeight: 1.5, color: 'var(--s-fg2)' }, T('Une tour du XVIᵉ siècle au bord du Tage. Elle se visite du mardi au dimanche.')))) : null,
    box({ position: 'absolute', left: SB_W + 24, bottom: 26 }, key('⇧', i > 0)), ptr(i ? 350 : 520, i ? 106 : 300, true, 800));
}

function WatchDemo() {
  const i = useLoop([1800, 3200]), now = i === 1;
  return bro({ side: side(spaceRow(T('Perso'), COLORS[0]), ...tabRows(0)), bar: pageBar('boutique.com'),
    body: box({ position: 'absolute', inset: 0, padding: 26, display: 'flex', gap: 26 }, box({ width: 190, height: 220, borderRadius: 14, background: 'linear-gradient(160deg, #7C6CFF, #5BB4FF)', opacity: 0.5, flex: 'none' }),
      box({ display: 'flex', flexDirection: 'column', gap: 14, flex: 1, paddingTop: 10 }, box({ fontSize: 19, fontWeight: 700 }, T('Casque audio')), box(rowC({ gap: 12, fontSize: 26, fontWeight: 700 }), ce('span', { style: { opacity: now ? 0.35 : 1, textDecoration: now ? 'line-through' : 'none', transition: 'opacity 300ms' } }, EN ? '€89' : '89 €'), now ? ce('span', { style: { color: '#2FB67C', animation: 'ob-pop 400ms ease both' } }, EN ? '€69' : '69 €') : null), line('80%'), line('64%'), line('72%'))) },
    now ? ce('div', { key: 'n', style: Object.assign(abs('auto', 20, 250, 'auto', { right: 22 }), PANEL, rowC({ gap: 12, padding: 14, borderRadius: 16, animation: 'ob-up 450ms ease both' })) },
      box({ width: 34, height: 34, borderRadius: 10, display: 'grid', placeItems: 'center', background: 'var(--s-accsoft)', color: 'var(--s-acc)', flex: 'none' }, gl('bell', 17)), box(null, box({ fontWeight: 700 }, T('Le prix a changé')), box({ marginTop: 3, fontSize: 12, color: 'var(--s-fg2)' }, T('Casque audio')))) : null);
}

function AgentDemo() {
  const i = useLoop([2300, 1300, 1500, 1500]), acts = i > 0;
  const field = (y, n, on) => box({ position: 'absolute', left: 60, top: y, width: 300, height: 34, borderRadius: 9, boxShadow: `inset 0 0 0 ${on ? 2 : 1}px ${on ? '#0057FF' : ink(0.16)}`, padding: '9px 12px', transition: 'box-shadow 200ms' }, n);
  return bro({ side: side(spaceRow(T('Travail'), COLORS[1]), ...tabRows(1)), bar: pageBar('notion.so'),
    body: box({ position: 'absolute', inset: 0 }, box({ position: 'absolute', left: 60, top: 26, fontSize: 17, fontWeight: 700 }, T('Voyage à Lisbonne')),
      field(66, i >= 1 ? ce(Typed, { key: 'a', text: T('Lisbonne'), ms: 90 }) : '', i === 1), field(112, i >= 2 ? ce(Typed, { key: 'b', text: T('Billets'), ms: 90 }) : '', i === 2),
      box({ position: 'absolute', left: 60, top: 160, height: 34, padding: '0 18px', borderRadius: 9, background: '#0057FF', color: '#fff', fontWeight: 600, display: 'grid', placeItems: 'center', transform: i === 3 ? 'scale(0.96)' : 'none', transition: 'transform 200ms' }, T('Enregistrer'))) },
    acts ? ce('div', { key: 's', style: Object.assign(rowC({ position: 'absolute', left: '50%', bottom: 24, transform: 'translateX(-30%)', gap: 12, height: 40, padding: '0 6px 0 16px', borderRadius: 20, background: '#1B2148', color: '#fff', fontWeight: 600, whiteSpace: 'nowrap', animation: 'ob-in 300ms ease both' })) }, gl('bot', 16), T('Claude agit dans Bro'), box({ height: 28, padding: '0 14px', borderRadius: 14, background: '#FF453A', display: 'grid', placeItems: 'center' }, T('Arrêter')))
      : ce('div', { key: 'q', style: Object.assign(abs(280, 96, 330, 'auto'), PANEL, { borderRadius: 16, padding: 18, animation: 'ob-pop 350ms ease both' }) },
        box({ fontWeight: 700, fontSize: 14.5 }, T('Laisser Claude agir dans vos pages ?')), box({ marginTop: 12, display: 'flex', flexDirection: 'column', gap: 8 }, line('92%'), line('70%')),
        box({ display: 'flex', gap: 8, marginTop: 16, justifyContent: 'flex-end', fontWeight: 600 }, box({ padding: '8px 14px', borderRadius: 9, background: ink(0.07) }, T('Refuser')), box({ padding: '8px 14px', borderRadius: 9, background: '#0057FF', color: '#fff' }, T('Autoriser')))),
    ptr([560, 420, 420, 300][i], [186, 130, 176, 224][i], true, 700));
}

function ImportDemo() {
  const i = useLoop([1300, 1300, 1300, 1300, 2000]);
  const B = [['Arc', 2], ['Zen', 3], ['Safari', 5], ['Firefox', 3], ['Chrome', 4]];
  const got = [box(rowC({ height: 32, padding: '0 8px', gap: 10 }), gl('folder', 16, 'var(--s-acc)'), T('Voyage à Lisbonne')), row('notion.so', 'Notion'), row('mail.google.com', 'Gmail'), row('youtube.com', 'YouTube'), row('drive.google.com', 'Drive')];
  return ce('div', { style: FRAME },
    box({ position: 'absolute', left: 56, top: 48, width: 200, display: 'flex', flexDirection: 'column', gap: 10 }, B.map(([n, c], k) => box(rowC({ height: 48, padding: '0 16px', gap: 12, borderRadius: 12, fontSize: 14, fontWeight: 600, background: k === i ? ink(0.1) : ink(0.04), transform: k === i ? 'translateX(10px)' : 'none', transition: 'background 250ms, transform 250ms' }), box({ width: 20, height: 20, borderRadius: 6, background: COLORS[c] }), n))),
    box({ position: 'absolute', left: 290, top: 150, color: 'var(--s-acc)' }, gl('forward', 34)),
    box(Object.assign({ position: 'absolute', right: 56, top: 40, bottom: 40, width: 300, borderRadius: 16, padding: 16 }, PANEL), box(rowC({ gap: 10, marginBottom: 12, fontWeight: 700 }), appIcon('app', 26), 'Bro'),
      spaceRow(T('Perso'), COLORS[0]), got.slice(0, i + 1).map((g, k) => ce('div', { key: k, style: { animation: 'ob-up 450ms ease both' } }, g))));
}

function KeysDemo() {
  const i = useLoop([1300, 1500, 2300]);
  const R = [['Nouvel onglet', ['⌘', 'T']], ['Capture', i === 2 ? ['⌃', '⌘', 'C'] : ['⇧', '⌘', '2']], ['Nouveau Little Bro', ['⌥', '⌘', 'N']], ['Ouvrir en split', ['⌥', '⌘', 'S']], ['Nouveau Space', ['⌃', '⌘', 'N']]];
  return ce('div', { style: FRAME },
    box(Object.assign({ position: 'absolute', left: 90, right: 90, top: 46, borderRadius: 16, padding: '8px 18px' }, PANEL), R.map(([n, k], j) => box(rowC({ height: 54, justifyContent: 'space-between', fontSize: 14, fontWeight: 500, borderTop: j ? `1px solid ${ink(0.07)}` : 'none' }), T(n),
      j === 1 && i === 1 ? box({ padding: '6px 12px', borderRadius: 8, fontSize: 12.5, color: 'var(--s-acc)', boxShadow: 'inset 0 0 0 1.5px var(--s-acc)' }, T('Tapez les touches…')) : ce('div', { key: j === 1 ? 'k' + i : 'k', style: rowC({ gap: 5, animation: j === 1 && i === 2 ? 'ob-pop 350ms ease both' : 'none' }) }, j === 1 && i === 2 ? box({ width: 6, height: 6, borderRadius: '50%', background: '#0057FF', marginRight: 4 }) : null, k.map(c => key(c)))))),
    ptr(i === 0 ? 590 : 572, i === 0 ? 220 : 136, true, 700));
}

function AdsDemo() {
  const i = useLoop([1300, 2800]), off = i === 1;
  const ad = hh => box({ height: off ? 0 : hh, marginBottom: off ? 0 : 12, opacity: off ? 0 : 1, borderRadius: 10, background: '#FF8A5B', color: '#fff', fontWeight: 700, display: 'grid', placeItems: 'center', overflow: 'hidden', transition: `height 450ms ${EASE}, margin 450ms ${EASE}, opacity 250ms` }, T('Publicité'));
  return bro({ side: side(spaceRow(T('Perso'), COLORS[0]), ...tabRows(-1)), bar: pageBar('lemonde.fr'),
    body: box({ position: 'absolute', inset: 0, padding: 18 }, ad(66), line('56%', { height: 11 }), box({ height: 14 }), line('88%'), box({ height: 10 }), line('80%'), box({ height: 14 }), ad(52), line('84%'), box({ height: 10 }), line('90%'), box({ height: 10 }), line('66%'), box({ height: 14 }), ad(52), line('82%'), box({ height: 10 }), line('74%'), box({ height: 10 }), line('88%')) },
    off ? ce('div', { key: 'n', style: { position: 'absolute', right: 34, top: 8, padding: '2px 6px', borderRadius: 8, fontSize: 10.5, fontWeight: 700, background: '#2FB67C', color: '#fff', animation: 'ob-pop 350ms ease both' } }, '3') : null);
}

function SleepDemo() {
  const i = useLoop([1400, 1100, 1100, 2200]);
  const L = [['mail.google.com', 'Gmail'], ['notion.so', 'Notion'], ['figma.com', 'Figma'], ['drive.google.com', 'Drive'], ['youtube.com', 'YouTube'], ['linear.app', 'Linear']];
  const asleep = k => k > 0 && k <= i * 2;
  return bro({ side: side(spaceRow(T('Travail'), COLORS[1]), ...L.map(([d, n], k) => box(rowC({ height: 32, padding: '0 8px', gap: 10, borderRadius: 8, background: k ? 'transparent' : ink(0.09) }), fav(d, 16, { filter: asleep(k) ? 'grayscale(1)' : 'none', opacity: asleep(k) ? 0.45 : 1, transition: 'filter 500ms, opacity 500ms' }), box({ flex: 1, color: asleep(k) ? 'var(--s-fg3)' : 'var(--s-ink)', transition: 'color 500ms' }, n), box({ opacity: asleep(k) ? 1 : 0, transition: 'opacity 500ms', color: 'var(--s-fg3)' }, gl('moon', 13))))),
    bar: pageBar('mail.google.com'), body: filler(COLORS[0]) },
    ce('div', { style: Object.assign(abs('auto', 'auto', 250, 'auto', { right: 26, bottom: 26 }), PANEL, { borderRadius: 14, padding: 16 }) }, box(rowC({ gap: 9, fontWeight: 600 }), gl('bars', 15), T('Mémoire')), fill(['92%', '70%', '48%', '30%'][i], '#2FB67C', { marginTop: 14, height: 8, borderRadius: 4 })));
}

function DevDemo() {
  const i = useLoop([1200, 1200, 1200, 1200]);
  return bro({ side: side(spaceRow(T('Travail'), COLORS[1]), ...tabRows(-1)),
    bar: pageBar('localhost:3000/panier', { tools: ['link', 'capture', 'target', 'code'].map((g, k) => box({ width: 22, height: 22, borderRadius: 6, display: 'grid', placeItems: 'center', color: k === i ? 'var(--s-acc)' : 'inherit', background: k === i ? 'var(--s-accsoft)' : 'transparent', transition: 'background 200ms' }, gl(g, 13))) }),
    body: box({ position: 'absolute', inset: 0 }, filler(COLORS[4]), box({ position: 'absolute', left: 14, top: 14, right: 14, height: 118, borderRadius: 10, border: '2px solid #0057FF', background: 'rgba(0,87,255,0.12)', opacity: i === 2 ? 1 : 0, transition: 'opacity 250ms' }),
      box({ position: 'absolute', left: 0, right: 0, bottom: 0, height: i === 3 ? 120 : 0, background: 'var(--s-surf)', borderTop: `1px solid ${ink(0.1)}`, overflow: 'hidden', transition: tr('height', 350) }, box({ padding: 16, display: 'flex', flexDirection: 'column', gap: 10 }, line('30%'), line('44%', { marginLeft: 16 }), line('38%', { marginLeft: 16 }), line('20%')))) });
}

function SettingsDemo() {
  const i = useLoop([1700, 1700, 1700, 2000]);
  const P = [['sliders', 'Général'], ['brush', 'Apparence'], ['grid', 'Onglets et liens'], ['shield', 'Sites web'], ['sparkle', 'Intelligence'], ['target', 'Focus'], ['keyboard', 'Raccourcis'], ['phone', 'iCloud']];
  const at = [0, 1, 3, 3][i], deeper = i === 3;
  return ce('div', { style: FRAME },
    box({ position: 'absolute', left: 0, right: 0, top: 0, height: 92, background: 'var(--s-card)', borderBottom: `1px solid ${ink(0.08)}` },
      box({ height: 32, display: 'grid', placeItems: 'center', fontSize: 12.5, fontWeight: 700 }, P[at][1] === 'iCloud' ? P[at][1] : T(P[at][1])),
      box(rowC({ justifyContent: 'center', gap: 8 }), P.map(([g, n], k) => box({ height: 52, padding: '8px 9px 0', borderRadius: 12, display: 'flex', flexDirection: 'column', alignItems: 'center', gap: 6, fontSize: 10.5, fontWeight: 500, whiteSpace: 'nowrap', color: k === at ? 'var(--s-acc)' : 'var(--s-fg2)', background: k === at ? 'color-mix(in srgb, var(--s-acc) 12%, transparent)' : 'transparent', transition: 'background 250ms, color 250ms' }, gl(g, 18), n === 'iCloud' ? n : T(n))))),
    box({ position: 'absolute', left: 0, right: 0, top: 92, bottom: 0, overflow: 'hidden' },
      ce('div', { key: i, style: { padding: '22px 72px', animation: `${deeper ? 'nw-deeper' : 'ob-up'} 450ms cubic-bezier(.22,1,.36,1) both` } },
        deeper ? box(rowC({ gap: 10, fontSize: 16, fontWeight: 700, marginBottom: 14 }), gl('back', 16), T('Mes filtres')) : null,
        [3, 2].map(n => box({ borderRadius: 12, background: 'var(--s-card)', boxShadow: `0 0 0 1px ${ink(0.06)}`, marginBottom: 14, padding: '0 16px' }, Array.from({ length: deeper ? n - 1 : n }, (_, k) => box(rowC({ height: 46, justifyContent: 'space-between', borderTop: k ? `1px solid ${ink(0.06)}` : 'none' }), line(120 + (k * 37) % 70), n === 3 || k ? box({ width: 32, height: 18, borderRadius: 9, background: k === 1 ? ink(0.18) : '#34C759' }) : gl('chevron', 14, 'var(--s-fg3)'))))))));
}

// ---- The tutorials ---------------------------------------------------------------

function CommandDemo() {
  const i = useLoop([2600, 2600, 2600]);
  const W = [['not', [['notion.so', 'Notion'], ['docs.google.com', T('Carnet')]]], ['youtube', [['youtube.com', 'YouTube'], ['figma.com', 'Figma']]], [T('Capture').toLowerCase(), [['capture', T('Capturer la page')], ['plus', T('Nouvel onglet')]]]];
  return ce('div', { style: FRAME }, box({ position: 'absolute', inset: 0, opacity: 0.35 }, filler(COLORS[1], { padding: 26 })),
    ce('div', { key: i, style: Object.assign(abs('50%', 70, 460, 'auto', { marginLeft: -230 }), PANEL, { borderRadius: 18, padding: 10, animation: 'ob-pop 300ms ease both' }) },
      box(rowC({ height: 46, padding: '0 12px', gap: 12, fontSize: 17, fontWeight: 500 }), gl('search', 17, 'var(--s-fg3)'), ce(Typed, { text: W[i][0], ms: 110 })),
      ce('div', { style: { animation: 'ob-in 300ms ease 600ms both' } }, W[i][1].map(([d, n], k) => box(rowC({ height: 42, padding: '0 12px', gap: 12, borderRadius: 10, fontSize: 14, fontWeight: 500, background: k ? 'transparent' : ink(0.09) }), GLYPHS[d] ? gl(d, 16, 'var(--s-fg2)') : fav(d, 18), box({ flex: 1 }, n), k ? null : key('⏎'))))));
}

function PeekDemo() {
  const i = useLoop([1500, 1400, 1300, 1300]), on = i > 0;
  return bro({ side: side(spaceRow(T('Perso'), COLORS[0]), ...tabRows(1)), bar: pageBar('notion.so'), body: box({ position: 'absolute', inset: 0 }, filler(COLORS[0]), box({ position: 'absolute', left: 18, top: 168, color: 'var(--s-acc)', fontWeight: 600, background: 'var(--s-card)', paddingRight: 8 }, T('La tour de Belém'))) },
    on ? box({ position: 'absolute', inset: 0, background: 'rgba(6,9,28,0.4)' }) : null, ...(on ? floating(false, i, i - 1) : []),
    on ? null : box({ position: 'absolute', left: SB_W + 24, bottom: 26, display: 'flex' }, key('⇧', true)),
    ptr(on ? 550 : 270, on ? 66 + (i - 1) * 38 : 224, true, 500));
}

function LittleDemo() {
  const i = useLoop([1500, 3000]), on = i === 1;
  return ce('div', { style: FRAME }, box({ position: 'absolute', inset: 0, background: 'linear-gradient(150deg, #5BB4FF, #7C6CFF)', opacity: 0.16 }),
    box(Object.assign({ position: 'absolute', left: 44, top: 60, width: 280, height: 240, borderRadius: 14, padding: 18 }, PANEL), box(rowC({ gap: 10 }), fav('slack.com', 18), box({ fontWeight: 700 }, 'Slack')), box({ marginTop: 18, display: 'flex', flexDirection: 'column', gap: 12 }, line('80%'), line('60%'), box({ color: 'var(--s-acc)', fontWeight: 600, borderBottom: '1px solid currentColor', alignSelf: 'flex-start' }, 'wikipedia.org'), line('70%'), line('46%'))),
    on ? ce('div', { key: 'w', style: Object.assign(abs(230, 40, 400, 300), PANEL, { borderRadius: 14, overflow: 'hidden', animation: 'ob-pop 350ms ease both' }) },
      box(rowC({ height: 40, padding: '0 12px', justifyContent: 'space-between', borderBottom: `1px solid ${ink(0.06)}` }), box({ fontWeight: 600 }, 'wikipedia.org'), box(rowC({ gap: 7, height: 26, padding: '0 11px', borderRadius: 13, background: ink(0.08), fontSize: 12, fontWeight: 600 }), box({ width: 7, height: 7, borderRadius: '50%', background: COLORS[0] }), T('Perso'))), box({ position: 'relative', height: 260 }, filler(COLORS[3]))) : null,
    ptr(on ? 566 : 110, on ? 60 : 180, true, 700));
}

function CaptureDemo() {
  const i = useLoop([1100, 1600, 2600]), drawn = i >= 1;
  return bro({ side: side(spaceRow(T('Perso'), COLORS[0]), ...tabRows(2)), bar: pageBar('figma.com'), body: filler(COLORS[2]) },
    i < 2 ? box({ position: 'absolute', left: SB_W, right: 8, top: 42, bottom: 8, background: 'rgba(6,9,28,0.38)' }) : null,
    i < 2 ? box({ position: 'absolute', left: 250, top: 70, width: drawn ? 270 : 2, height: drawn ? 150 : 2, opacity: drawn ? 1 : 0, border: '2px solid #fff', borderRadius: 4, background: 'rgba(255,255,255,0.18)', transition: tr('width, height', 1200) }) : null,
    i === 2 ? ce('div', { key: 'c', style: Object.assign(abs(300, 'auto', 320, 78, { bottom: 24 }), PANEL, rowC({ gap: 14, padding: 12, borderRadius: 16, animation: 'ob-up 400ms ease both' })) }, box({ width: 84, height: 54, borderRadius: 8, background: COLORS[2], opacity: 0.6 }), box({ flex: 1, fontWeight: 700 }, T('Copiée')), box({ padding: '8px 14px', borderRadius: 9, background: '#0057FF', color: '#fff', fontWeight: 600 }, T('Enregistrer'))) : null,
    ptr(i === 0 ? 246 : i === 1 ? 518 : 566, i === 0 ? 66 : i === 1 ? 218 : 322, true, i === 1 ? 1200 : 600));
}

function PipDemo() {
  const i = useLoop([1900, 2600]), away = i === 1;
  return bro({ side: side(spaceRow(T('Perso'), COLORS[0]), ...tabRows(away ? 1 : 3)), bar: pageBar(away ? 'notion.so' : 'youtube.com'), body: ce('div', { key: i, style: { position: 'absolute', inset: 0, animation: 'ob-in 350ms ease both' } }, away ? filler(COLORS[1]) : box({ position: 'absolute', inset: 0, padding: 18 }, box({ height: 210 }), line('60%', { height: 10, marginTop: 14 }))) },
    box({ position: 'absolute', left: away ? 500 : SB_W + 18, top: away ? 226 : 60, width: away ? 196 : 480, height: away ? 120 : 210, borderRadius: 12, background: 'linear-gradient(150deg, #FF5F6D, #23153A)', display: 'grid', placeItems: 'center', color: '#fff', boxShadow: away ? 'var(--s-lift)' : 'none', transition: tr('left, top, width, height', 650), zIndex: 3 }, gl('play', away ? 26 : 40, '#fff')),
    ptr(90, away ? 100 : 164, true, 600));
}

function FocusDemo() {
  const i = useLoop([1500, 3200]), on = i === 1;
  return bro({ w: on ? 0 : SB_W, side: side(spaceRow(T('Travail'), COLORS[1]), ...tabRows(1)), bar: on ? null : pageBar('notion.so'), body: filler(COLORS[1]) },
    on ? ce('div', { key: 'p', style: Object.assign(rowC({ position: 'absolute', left: '50%', top: 20, marginLeft: -66, width: 132, justifyContent: 'center', gap: 9, height: 34, borderRadius: 17, fontWeight: 600, animation: 'ob-up 450ms ease 250ms both' }), PANEL) }, gl('target', 15, 'var(--s-acc)'), 'Focus · 24:59') : null);
}

function ReaderDemo() {
  const i = useLoop([1500, 3200]), on = i === 1;
  return bro({ side: side(spaceRow(T('Perso'), COLORS[0]), ...tabRows(-1)), bar: pageBar('lemonde.fr', { tools: [gl('book', 14, on ? 'var(--s-acc)' : 'currentColor')] }), body: on
    ? ce('div', { key: 'r', style: { position: 'absolute', inset: 0, padding: '30px 90px', background: 'var(--s-surf)', animation: 'ob-in 450ms ease both' } }, box({ fontFamily: 'Georgia, serif', fontSize: 25, fontWeight: 700 }, T('La tour de Belém')), box({ display: 'flex', flexDirection: 'column', gap: 14, marginTop: 24 }, ['96%', '90%', '98%', '84%', '94%', '88%', '52%'].map(w => line(w, { height: 8 }))))
    : box({ position: 'absolute', inset: 0, padding: 18, display: 'grid', gridTemplateColumns: '1fr 130px', gap: 16 }, box({ display: 'flex', flexDirection: 'column', gap: 11 }, box({ height: 46, borderRadius: 8, background: '#FF8A5B', opacity: 0.6 }), line('60%', { height: 11 }), line('90%'), line('82%'), box({ height: 60, borderRadius: 8, background: COLORS[2], opacity: 0.4 }), line('86%'), line('70%')), box({ display: 'flex', flexDirection: 'column', gap: 11 }, [60, 90, 50].map(hh => box({ height: hh, borderRadius: 8, background: ink(0.1) })))) },
    ptr(on ? 480 : 642, on ? 300 : 24, true, 700));
}

function LayoutsDemo() {
  const i = useLoop([2300, 2300]);
  const L = [[[0, 4, 4, 130, 150], [0, 140, 4, 96, 150], [1, 4, 4, 200, 120]], [[0, 4, 4, 232, 150], [1, 4, 4, 98, 120], [1, 108, 4, 96, 120]]][i];
  const screen = (l, t, w, hh, at) => box({ position: 'absolute', left: l, top: t, width: w, height: hh, borderRadius: 14, background: 'var(--s-card)', boxShadow: `0 0 0 1px ${ink(0.12)}` },
    L.map(([s, x, y, ww, h2], k) => s === at ? ce('div', { key: k, style: { position: 'absolute', left: x + 4, top: y + 4, width: ww, height: h2, borderRadius: 8, background: `linear-gradient(150deg, ${COLORS[k + i]}, ${COLORS[k + i + 1]})`, opacity: 0.6, transition: tr('left, top, width, height, background', 600) } }) : null));
  return ce('div', { style: FRAME }, screen(90, 60, 248, 166, 0), screen(368, 90, 216, 136, 1),
    box(rowC({ position: 'absolute', left: 0, right: 0, bottom: 50, justifyContent: 'center', gap: 12 }), ['Bureau', 'Maison'].map((n, k) => box(rowC({ height: 42, padding: '0 16px', gap: 12, borderRadius: 12, fontWeight: 600, background: k === i ? ink(0.12) : ink(0.04), transition: 'background 250ms' }), T(n), box(rowC({ gap: 4 }), key('⌃'), key('⇧'), key(String(k + 1)))))));
}

function TidyDemo() {
  const i = useLoop([1800, 3000]), tidy = i === 1;
  const tabs = [['youtube.com', 'Tarte aux pommes', 0], ['calendar.google.com', 'Vols', 1], ['docs.google.com', 'Pain maison', 0], ['drive.google.com', 'Hôtels', 1]];
  const y = k => tidy ? [28, 124, 60, 156][k] : k * 32;
  const head = (n, top) => ce('div', { style: { position: 'absolute', left: 8, top, height: 28, display: 'flex', alignItems: 'center', fontSize: 11.5, fontWeight: 700, color: 'var(--s-acc)', opacity: tidy ? 1 : 0, transition: 'opacity 350ms 250ms' } }, T(n));
  return bro({ side: side(spaceRow(T('Perso'), COLORS[0]), row('mail.google.com', 'Gmail', { background: ink(0.09) }), divider(),
    box(rowC({ justifyContent: 'space-between', padding: '0 8px', height: 26, fontSize: 11.5, color: 'var(--s-fg3)' }), T('Aujourd’hui'), box(rowC({ gap: 4, color: tidy ? 'var(--s-fg3)' : 'var(--s-acc)', fontWeight: 600 }), gl('sparkle', 12), T('Ranger'))),
    box({ position: 'relative', height: 200 }, head('Cuisine', 0), head('Lisbonne', 96), tabs.map(([d, n], k) => ce('div', { key: k, style: { position: 'absolute', left: 0, right: 0, top: y(k), transition: tr('top', 600) } }, row(d, T(n)))))), bar: pageBar('mail.google.com'), body: filler(COLORS[0]) },
    ptr(tidy ? 330 : 168, tidy ? 250 : 132, true, 700));
}

function HideDemo() {
  const i = useLoop([1600, 1800, 2200]), hidden = i > 0, back = i === 2;
  return bro({ w: hidden ? 0 : SB_W, side: side(spaceRow(T('Perso'), COLORS[0]), ...tabRows(2)), bar: pageBar('figma.com'), body: filler(COLORS[1]) },
    back ? ce('div', { key: 'f', style: Object.assign(abs(8, 8, SB_W - 10, 'auto', { bottom: 8 }), PANEL, { borderRadius: 12, padding: 10, animation: 'nw-side 350ms cubic-bezier(.22,1,.36,1) both' }) }, ...side(spaceRow(T('Perso'), COLORS[0]), ...tabRows(2))) : null,
    ptr(back ? 4 : 330, back ? 180 : 220, true, 500));
}

function PhoneDemo() {
  const i = useLoop([2300, 2300]), c = [COLORS[0], COLORS[1]][i], name = [T('Perso'), T('Travail')][i];
  const list = [ROWS(), [['slack.com', 'Slack'], ['linear.app', 'Linear'], ['figma.com', 'Figma'], ['notion.so', 'Notion']]][i];
  const body = big => ce('div', { key: i, style: { animation: 'ob-in 450ms ease both' } }, spaceRow(name, c), list.map(([d, n], k) => row(d, n, { height: big ? 38 : 32, background: k ? 'transparent' : ink(0.09) })));
  return ce('div', { style: FRAME }, box({ position: 'absolute', inset: 0, background: c, opacity: 0.1, transition: 'background 600ms' }),
    box(Object.assign({ position: 'absolute', left: 60, top: 52, width: 360, height: 250, borderRadius: 14, overflow: 'hidden' }, PANEL), box({ position: 'absolute', left: 0, top: 0, bottom: 0, width: 170, padding: 10 }, body(false)), box({ position: 'absolute', left: 170, right: 8, top: 8, bottom: 8, borderRadius: 10, background: 'var(--s-card)' }, filler(c, { padding: 12 }))),
    box({ position: 'absolute', left: 434, top: 160, color: 'var(--s-acc)' }, gl('reload', 26)),
    box(Object.assign({ position: 'absolute', left: 482, top: 26, width: 170, height: 326, borderRadius: 30, padding: '34px 12px 12px' }, PANEL), body(true), box(rowC({ position: 'absolute', left: 14, right: 14, bottom: 16, height: 36, justifyContent: 'center', borderRadius: 18, background: ink(0.08), fontSize: 12, color: 'var(--s-fg2)' }), list[0][0])));
}

// ---- The list ----------------------------------------------------------------------

// [name, icon, row's title, title, text, demo, keys, what "Essayer" does].
const NEWS = [
  ['address', 'search', 'La barre d’adresse', 'L’adresse, en haut de la page', 'Elle est au centre, avec les réglages du site à droite. Cliquez dessus pour la changer ou lancer une recherche. Vous préférez la barre latérale ? Les deux sont dans Réglages › Apparence.', AddressDemo, ['⌘', 'L'], 'address'],
  ['library', 'archive', 'La Bibliothèque', 'Tout ce que vous gardez, au même endroit', 'Le bouton en bas à gauche ouvre la Bibliothèque : vos fichiers, vos images et vidéos, les onglets archivés, vos Boosts et vos Spaces.', LibraryDemo, null, 'library'],
  ['stream', 'play', 'Films, séries et musique', 'Vos films, vos séries, votre musique', 'Les vidéos et la musique protégées marchent maintenant dans Bro : Netflix, Disney+, Prime Video, Spotify, Deezer, HBO Max, Canal+, Apple TV et d’autres. Rien à installer.', StreamDemo],
  ['gradient', 'brush', 'Les dégradés', 'Des dégradés pour vos Spaces', 'Déplacez les deux points sur le disque : toute la fenêtre prend leurs couleurs. C’est dans le menu « … » du Space, puis Couleur.', GradientDemo, null, 'gradient'],
  ['icons', 'grid', 'L’icône de Bro', 'Douze icônes au choix', 'Choisissez celle qui va avec votre Dock, dans Réglages › Apparence. Trois d’entre elles se débloquent quand une personne que vous invitez installe Bro.', IconsDemo, null, 'icon'],
  ['theme', 'moon', 'Le mode sombre', 'Clair, sombre, ou comme votre Mac', 'Bro peut rester sombre même si votre Mac est clair, et l’inverse. Les sites qui ont un mode sombre suivent.', ThemeDemo, null, 'appearance'],
  ['plus', 'plus', 'Le bouton « + »', 'Tout créer d’un seul bouton', 'En bas à droite de la barre latérale : un onglet, un Space, un dossier, un Little Bro, une fenêtre privée, une capture ou un split.', PlusDemo, null, 'plus'],
  ['eye', 'eye', 'Onglets ouverts', 'Tous les onglets, ou seulement les ouverts', 'Passez la souris sur le nom du Space, puis cliquez sur l’œil. Les onglets fermés se cachent ; un autre clic les ramène.', EyeDemo, null, 'eye'],
  ['drop', 'split', 'Dossier ou split', 'Glissez un onglet sur un autre', 'Bro montre ce qui va se passer : à gauche, un dossier ; à droite, les deux pages côte à côte.', DropDemo],
  ['folders', 'folder', 'Les dossiers', 'Des dossiers bien alignés', 'Les onglets d’un dossier s’alignent avec les autres, et l’icône du dossier s’ouvre et se ferme avec lui.', FoldersDemo],
  ['boosts', 'brush', 'Les Boosts', 'Un site à votre goût', 'Changez ses couleurs, sa police, la taille du texte, passez-le en sombre ou cachez ce qui vous gêne. Dans le menu du site, puis Boost.', BoostDemo],
  ['side', 'window', 'Little Bro et l’Aperçu', 'Fermer, garder ou mettre côte à côte', 'Trois grands boutons à côté de la petite fenêtre : la fermer, en faire un onglet, ou l’ouvrir à côté de la page.', SideDemo, null, 'little'],
  ['ask', 'sparkle', 'Questions à la page', 'Posez une question à la page', 'Tapez votre question dans la barre de commande : la réponse s’affiche avec le passage d’où elle vient. Avec Apple Intelligence, sans quitter votre Mac.', AskDemo, ['⌘', 'T'], 'command'],
  ['link', 'link', 'Aperçu d’un lien', 'Un lien en quelques phrases', 'Gardez ⇧ enfoncée sur un lien : son titre, son image et un court résumé s’affichent. À activer dans Réglages › Intelligence.', LinkDemo, null, 'intelligence'],
  ['watch', 'bell', 'Suivre une page', 'Prévenu quand une page change', 'Un prix, un produit de retour, une annonce : Bro regarde la page pour vous et vous prévient. Dans le menu du site, puis « Réglages de ce site ».', WatchDemo],
  ['agents', 'bot', 'Les assistants IA', 'Un assistant peut agir dans vos pages', 'Claude ou un autre peut cliquer, écrire et changer de page, seulement si vous l’acceptez. Le bouton « Arrêter » reste toujours visible.', AgentDemo, null, 'assistants'],
  ['import', 'import', 'Importer', 'Arrivez avec toutes vos affaires', 'Arc, Zen, Safari, Firefox, Chrome : vos Spaces, dossiers, favoris, historique et mots de passe.', ImportDemo, null, 'import'],
  ['keys', 'keyboard', 'Les raccourcis', 'Vos raccourcis, vos touches', 'Dans Réglages › Raccourcis, cliquez sur un raccourci et tapez le vôtre. Bro vous prévient s’il sert déjà.', KeysDemo, null, 'shortcuts'],
  ['ads', 'shield', 'Les publicités', 'Un bloqueur toujours à jour', 'Les listes se mettent à jour toutes seules. Et dans « Mes filtres », vous ajoutez ce que vous voulez cacher.', AdsDemo, null, 'filters'],
  ['memory', 'bars', 'La mémoire', 'Plus léger, même avec beaucoup d’onglets', 'Les onglets que vous n’utilisez plus se figent, puis s’endorment. Un clic les réveille, là où vous en étiez.', SleepDemo, null, 'resources'],
  ['dev', 'code', 'Pour les développeurs', 'Des outils sur vos pages locales', 'Sur localhost, la barre d’adresse montre l’adresse entière, et quatre boutons : copier, capturer, inspecter, outils de développement.', DevDemo],
  ['settings', 'sliders', 'Les Réglages', 'Des Réglages mieux rangés', 'Huit pages claires, et les détails un clic plus loin. Partout dans Bro, les passages d’un écran à l’autre sont plus doux.', SettingsDemo, ['⌘', ','], 'settings'],
];
const TUTORIALS = [
  ['spaces', 'target', 'Les Spaces', STEPS[0][1], STEPS[0][2], SpacesDemo],
  ['buttons', 'star', 'Vos sites en boutons', STEPS[1][1], STEPS[1][2], ButtonsDemo],
  ['group', 'group', 'Onglets regroupés', STEPS[2][1], STEPS[2][2], GroupDemo],
  ['split', 'split', 'Côte à côte', STEPS[3][1], STEPS[3][2], SplitDemo, ['⌥', '⌘', 'S'], 'split'],
  ['command', 'search', 'La barre de commande', 'Tout commence par ⌘T', 'Une adresse, une recherche, un onglet déjà ouvert ou une action de Bro : tapez quelques lettres, puis ⏎.', CommandDemo, ['⌘', 'T'], 'command'],
  ['peek', 'expand', 'L’Aperçu', 'Regardez un lien sans quitter la page', 'Cliquez sur un lien en tenant ⇧ : sa page s’ouvre par-dessus. Échap la ferme, ⌘⏎ la garde dans un onglet.', PeekDemo],
  ['little', 'window', 'Little Bro', 'Une petite fenêtre pour un lien', 'Les liens de vos autres apps s’ouvrent dans une petite fenêtre. Lisez, puis fermez ou gardez la page dans le bon Space.', LittleDemo, ['⌥', '⌘', 'N'], 'little'],
  ['capture', 'capture', 'La capture', 'Une zone, ou toute la page', 'Dessinez une zone, ou cliquez pour prendre toute la page. L’image est copiée, et vous pouvez l’enregistrer.', CaptureDemo, ['⇧', '⌘', '2'], 'capture'],
  ['pip', 'play', 'La vidéo qui vous suit', 'Changez d’onglet, la vidéo reste', 'Elle passe dans un petit lecteur au-dessus des autres pages, et revient à sa place avec son onglet.', PipDemo],
  ['focus', 'clock', 'Focus', 'Une page, et rien d’autre', 'La barre latérale s’efface, un minuteur démarre et les sites qui distraient attendent la pause.', FocusDemo, null, 'focus'],
  ['reader', 'book', 'Le mode lecture', 'L’article, sans le reste', 'Plus de publicités ni de menus. Choisissez la taille du texte, la police, ou écoutez l’article.', ReaderDemo, ['⌃', '⌘', 'R']],
  ['layouts', 'screens', 'Les dispositions', 'Vos fenêtres, remises en place', 'Enregistrez vos fenêtres comme elles sont, sur tous vos écrans, et retrouvez-les d’un raccourci.', LayoutsDemo, ['⌃', '⌘', 'L'], 'layouts'],
  ['tidy', 'clean', 'Ranger', 'Vos onglets du jour, par sujet', 'Cliquez sur « Ranger » dans la liste du jour : Bro regroupe les onglets par sujet. « Nettoyer » les ferme.', TidyDemo],
  ['hide', 'side', 'Cacher la barre latérale', 'Toute la place pour la page', 'Un raccourci cache la barre latérale. Approchez la souris du bord gauche pour la revoir.', HideDemo, ['⌘', 'S']],
  ['phone', 'phone', 'Sur votre iPhone', 'Les mêmes Spaces dans votre poche', 'Vos Spaces, vos onglets épinglés et vos favoris passent par votre iCloud, du Mac à l’iPhone.', PhoneDemo, null, 'icloud'],
];
const ALL = NEWS.concat(TUTORIALS);

// What is shown: -1 is the announcement. A flag "at=NAME" opens on one.
let shown = { at: ALL.findIndex(e => FLAGS.includes('at=' + e[0])), run: 0 };
function showAt(at) {
  shown = { at: Math.max(-1, Math.min(ALL.length - 1, at)), run: shown.run + 1 };
  schedule();
}

// The announcement's tiles: a still of each big piece of news.
const TILES = [
  ['address', 'La barre d’adresse', 'En haut de la page, au centre.', () => box({ position: 'absolute', left: 22, right: 22, top: 22, height: 100, borderRadius: '10px 10px 0 0', background: 'var(--s-card)', boxShadow: `0 0 0 1px ${ink(0.08)}`, overflow: 'hidden' }, pageBar('figma.com', { icon: fav('figma.com', 13), hot: true }), box({ margin: 14, height: 60, borderRadius: 8, background: COLORS[1], opacity: 0.35 }))],
  ['library', 'La Bibliothèque', 'Vos fichiers, images et archives.', () => box({ position: 'absolute', inset: '20px 22px 0', display: 'flex', gap: 12 }, box({ display: 'flex', flexDirection: 'column', gap: 6, color: 'var(--s-fg2)' }, ['file', 'image', 'archive'].map((g, k) => box({ width: 32, height: 28, borderRadius: 8, display: 'grid', placeItems: 'center', background: k === 1 ? ink(0.1) : 'transparent' }, gl(g, 15)))), box({ flex: 1, display: 'grid', gridTemplateColumns: '1fr 1fr 1fr', gap: 7, alignContent: 'start' }, [0, 3, 4, 2, 5, 1].map(c => box({ height: 46, borderRadius: 8, background: `linear-gradient(160deg, ${COLORS[c]}, ${COLORS[(c + 2) % 6]})`, opacity: 0.8 }))))],
  ['stream', 'Films, séries et musique', 'Netflix, Spotify et les autres.', () => box({ position: 'absolute', inset: '24px 20px 0', display: 'grid', gridTemplateColumns: '1fr 1fr 1fr', gap: 8, alignContent: 'start' }, SERVICES.slice(0, 6).map(([n, c]) => box({ height: 36, borderRadius: 9, background: c, color: '#fff', fontSize: 11, fontWeight: 700, display: 'grid', placeItems: 'center' }, n)))],
  ['gradient', 'Les dégradés', 'Deux couleurs pour chaque Space.', () => box(rowC({ position: 'absolute', inset: '14px 0 0', justifyContent: 'center', gap: 18 }), PAIRS.slice(0, 3).map(([a, b]) => box({ width: 62, height: 62, borderRadius: '50%', background: `linear-gradient(135deg, ${a}, ${b})` })))],
  ['icons', 'L’icône de Bro', 'Douze, à choisir.', () => box(rowC({ position: 'absolute', inset: '14px 0 0', justifyContent: 'center', gap: 14 }), ['nuit', 'app', 'verre', 'couchant'].map(n => appIcon(n, 58)))],
  ['theme', 'Le mode sombre', 'Clair, sombre ou automatique.', () => box({ position: 'absolute', left: 34, right: 34, top: 22, height: 100, borderRadius: '10px 10px 0 0', overflow: 'hidden', display: 'flex', boxShadow: `0 0 0 1px ${ink(0.1)}` }, [LIGHT, DARK].map(t => box(Object.assign({ flex: 1, padding: 16, display: 'flex', flexDirection: 'column', gap: 10, background: 'var(--s-surf)' }, t), line('50%', { height: 9 }), line('90%'), line('74%'), line('84%'))))],
];

function Announcement() {
  return ce('div', { key: 'home', style: { position: 'absolute', inset: 0, display: 'flex', flexDirection: 'column', alignItems: 'center', paddingTop: 50, animation: 'ob-in 350ms ease both' } },
    ce('img', { src: '{{GLYPH}}', alt: '', style: { width: 44, height: 47, animation: UP(600) } }),
    ce('div', { style: { marginTop: 16, fontSize: 36, fontWeight: 700, letterSpacing: '-0.025em', animation: UP(600, 60) } }, T('Quoi de neuf dans Bro')),
    ce('div', { style: { marginTop: 10, fontSize: 15, color: 'var(--s-fg2)', animation: UP(600, 120) } }, T('Une nouvelle barre d’adresse, une Bibliothèque, vos films et votre musique, et beaucoup d’autres choses.')),
    box({ marginTop: 24, display: 'grid', gridTemplateColumns: 'repeat(3, 296px)', gap: 16 }, TILES.map(([id, title, sub, art], k) => ce('div', { key: id, className: 'tile', role: 'button', 'aria-label': T(title), onClick: () => showAt(ALL.findIndex(e => e[0] === id)), style: { position: 'relative', height: 186, borderRadius: 18, overflow: 'hidden', background: 'var(--s-surf)', animation: UP(650, 180 + k * 50) } },
      box({ position: 'absolute', left: 0, right: 0, top: 0, height: 122, overflow: 'hidden' }, art()),
      box({ position: 'absolute', left: 0, right: 0, bottom: 0, height: 64, padding: '12px 18px', background: 'var(--s-surf)' }, box({ fontSize: 14.5, fontWeight: 700 }, T(title)), box({ marginTop: 5, fontSize: 12.5, color: 'var(--s-fg2)' }, T(sub)))))),
    ce('div', { style: { marginTop: 20, display: 'flex', gap: 10, animation: UP(600, 520) } },
      button('ghost', { height: 44, padding: '0 22px', borderRadius: 999, display: 'flex', alignItems: 'center', fontSize: 14, fontWeight: 600 }, T('Plus tard'), () => send('close')),
      button('primary', { height: 44, padding: '0 26px', borderRadius: 999, display: 'flex', alignItems: 'center', fontSize: 14, fontWeight: 600 }, T('Tout voir en détail'), () => showAt(0))),
    ce('div', { style: { marginTop: 10, fontSize: 12, color: 'var(--s-fg3)', animation: UP(600, 560) } }, T('Les nouveautés restent dans le menu Aide et dans les Réglages.')));
}

function Detail() {
  const at = shown.at, [id, , , title, text, Demo, keys, action] = ALL[at];
  const heading = n => box({ padding: '0 12px', margin: '18px 0 6px', fontSize: 11.5, fontWeight: 600, color: 'var(--s-fg3)' }, n);
  const item = (e, k) => ce('div', { key: e[0], className: 'item', role: 'button', 'aria-label': T(e[2]), 'aria-current': k === at ? 'true' : null, 'data-at': k === at ? '' : null, onClick: () => showAt(k), style: rowC({ height: 32, padding: '0 12px', gap: 10, borderRadius: 9, fontSize: 13, fontWeight: k === at ? 600 : 500, color: k === at ? 'var(--s-ink)' : 'var(--s-fg2)', background: k === at ? ink(0.1) : null, whiteSpace: 'nowrap' }) }, gl(e[1], 15), T(e[2]));
  // The chosen row stays in view.
  useEffect(() => { const e = document.querySelector('[data-at]'); if (e) e.scrollIntoView({ block: 'nearest' }); }, [at]);
  const arrow = (g, name, to) => ce('div', { className: to < 0 || to >= ALL.length ? '' : 'ghost', role: 'button', 'aria-label': T(name), title: T(name), onClick: () => showAt(to), style: { width: 40, height: 40, borderRadius: '50%', display: 'grid', placeItems: 'center', opacity: to < 0 || to >= ALL.length ? 0.3 : 1, pointerEvents: to < 0 || to >= ALL.length ? 'none' : '' } }, gl(g, 17));
  return ce('div', { key: 'detail', style: { position: 'absolute', inset: 0, animation: 'ob-in 350ms ease both' } },
    box({ position: 'absolute', left: 0, top: 0, bottom: 0, width: 262, background: ink(0.03), borderRight: `1px solid ${ink(0.06)}` },
      ce('div', { className: 'list', style: { position: 'absolute', left: 10, right: 4, top: 48, bottom: 0, overflowY: 'auto', padding: '0 6px 18px 0' } },
        ce('div', { className: 'item', role: 'button', onClick: () => showAt(-1), style: rowC({ height: 32, padding: '0 12px', gap: 10, borderRadius: 9, fontSize: 13, fontWeight: 500, color: 'var(--s-fg2)' }) }, gl('back', 15), T('Accueil')),
        heading(T('Nouveautés')), NEWS.map((e, k) => item(e, k)),
        heading(T('Mini tutos')), TUTORIALS.map((e, k) => item(e, k + NEWS.length)))),
    box({ position: 'absolute', left: 302, right: 40, top: 56 },
      ce('div', { key: 'demo' + shown.run, style: { animation: 'ob-in 400ms ease both' } }, ce(Demo, null)),
      ce('div', { key: 'text' + shown.run, style: { marginTop: 28, animation: UP(500) } },
        box({ fontSize: 26, fontWeight: 700, letterSpacing: '-0.02em' }, T(title)),
        box({ marginTop: 10, maxWidth: 660, fontSize: 14.5, lineHeight: 1.6, color: 'var(--s-fg2)', textWrap: 'pretty' }, T(text).replace(/ › /g, '\u00a0›\u00a0')))),
    box(rowC({ position: 'absolute', left: 302, right: 40, bottom: 30, gap: 8 }),
      action ? button('primary', { height: 40, padding: '0 22px', borderRadius: 999, display: 'flex', alignItems: 'center', fontSize: 13.5, fontWeight: 600, marginRight: 8 }, T('Essayer'), () => send('try:' + action)) : null,
      keys ? box(rowC({ gap: 5, fontSize: 12.5, color: 'var(--s-fg3)' }), ce('span', { style: { marginRight: 5 } }, T('Raccourci')), keys.map(k => key(k))) : null,
      box({ flex: 1 }), box({ fontSize: 12.5, color: 'var(--s-fg3)', marginRight: 6, fontVariantNumeric: 'tabular-nums' }, `${at + 1} / ${ALL.length}`),
      arrow('back', 'Précédent', at - 1), arrow('forward', 'Suivant', at + 1)));
}

function News() {
  const [size, setSize] = useState({ w: innerWidth, h: innerHeight });
  useEffect(() => {
    const onResize = () => setSize({ w: innerWidth, h: innerHeight });
    addEventListener('resize', onResize);
    return () => removeEventListener('resize', onResize);
  }, []);
  const framed = size.w <= 1120 && size.h <= 740;
  const sc = Math.max(0.2, Math.min(size.w / 1080, size.h / 700, 4));
  return ce('div', { style: { position: 'fixed', inset: 0, display: 'grid', placeItems: 'center', background: 'var(--bg)' } },
    ce('div', { style: { width: 1080 * sc, height: 700 * sc, position: 'relative' } },
      ce('div', { style: { position: 'absolute', left: 0, top: 0, width: 1080, height: 700, transform: `scale(${sc})`, transformOrigin: '0 0', overflow: 'hidden', background: 'var(--bg-grad)' } },
        shown.at < 0 ? ce(Announcement, { key: 'a' }) : ce(Detail, { key: 'd' }),
        framed ? ce(Lights, { key: 'lights' }) : null)));
}

function newsKey(e) {
  if (e.key === 'ArrowRight' || e.key === 'ArrowDown') { showAt(shown.at + 1); e.preventDefault(); }
  if (e.key === 'ArrowLeft' || e.key === 'ArrowUp') { showAt(shown.at - 1); e.preventDefault(); }
  if (e.key === 'Enter' && shown.at < 0) showAt(0);
}
