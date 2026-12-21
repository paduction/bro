#ifndef BRO_BROWSER_WEBKIT_WEBKIT_MEDIA_SCRIPT_H_
#define BRO_BROWSER_WEBKIT_WEBKIT_MEDIA_SCRIPT_H_

// What a WebKit page plays, told to Bro and commanded by it (webkit_page.mm),
// in two scripts put in each frame before the page's own.

namespace bro::webkit {

// Among the page's scripts: the only place that sees the players the page
// never puts in its document (Spotify, Deezer) and what it does on "next".
inline constexpr char kMediaPageScript[] = R"JS((() => {
  const doc = document;
  const fire = EventTarget.prototype.dispatchEvent;
  const Submit = self.SubmitEvent, Custom = self.CustomEvent;
  const media = HTMLMediaElement.prototype;
  media.play = new Proxy(media.play, {
    apply(play, element, args) {
      const result = Reflect.apply(play, element, args);
      // An event that carries an element as it is, from one world to another.
      try {
        fire.call(doc, new Submit('bro-media-element', {submitter: element}));
      } catch {}
      return result;
    }
  });
  const session = self.MediaSession?.prototype;
  if (!session) return;
  const handlers = new Map();
  session.setActionHandler = new Proxy(session.setActionHandler, {
    apply(set, self, args) {
      const result = Reflect.apply(set, self, args);
      if (typeof args[1] === 'function') {
        handlers.set(String(args[0]), args[1]);
      } else {
        handlers.delete(String(args[0]));
      }
      fire.call(doc, new Custom('bro-media-actions',
                                {detail: [...handlers.keys()].join(' ')}));
      return result;
    }
  });
  doc.addEventListener('bro-media-do', event => {
    const [action, time] = String(event.detail).split(' ');
    if (action === 'netflix-seek') {
      // Its player fails when its video is moved without it.
      const players =
          self.netflix?.appContext?.state?.playerApp?.getAPI?.().videoPlayer;
      const id = players?.getAllPlayerSessionIds?.().find(
          id => id.startsWith('watch'));
      if (id) players.getVideoPlayerBySessionId(id).seek(time * 1000);
      return;
    }
    const details = {action};
    if (time !== undefined) details.seekTime = Number(time);
    handlers.get(action)?.(details);
  });
})())JS";

// In WebKit's world apart from the page's: `broMedia`, and a message to
// "broMedia" when something changes.
inline constexpr char kMediaScript[] = R"JS((() => {
  if (self.broMedia) return;
  const frame = Math.random().toString(36).slice(2);
  const known = new Set();  // WeakRef, for the players out of the document.
  const seen = new WeakSet();
  let actions = new Set();
  let current = null;
  let sent = '{}', sentTime = 0, sentAt = 0, rate = 0;
  let checked = 0;

  const area = e => (e.videoWidth || 0) * (e.videoHeight || 0);
  const plays = e => !e.paused && !e.ended && e.readyState > 2;
  const audible = e => !e.muted && e.volume > 0;
  const all = () => {
    const found = new Set(document.querySelectorAll('video,audio'));
    for (const ref of known) {
      const element = ref.deref();
      if (element) found.add(element); else known.delete(ref);
    }
    return [...found];
  };
  const pick = () => {
    const playing = all().filter(plays);
    playing.sort((a, b) => audible(b) - audible(a) ||
                           (b === current) - (a === current) ||
                           area(b) - area(a));
    if (playing[0] && (audible(playing[0]) || !current)) return playing[0];
    return current && current.readyState > 0 ? current : playing[0] ?? null;
  };
  const artwork = images => {
    let best = null;
    for (const {src, sizes} of images ?? []) {
      if (!/^(https?|data):/.test(src)) continue;
      const size = parseInt(sizes) || 1;
      // The smallest that is sharp, else the largest.
      const good = size >= 256;
      if (!best || (good ? !best.good || size < best.size
                         : !best.good && size > best.size)) {
        best = {src, size, good};
      }
    }
    return best?.src ?? '';
  };

  const tell = () => {
    current = pick();
    if (pip) layOut();
    const now = performance.now();
    checked = now;
    const e = current;
    const data = navigator.mediaSession?.metadata;
    const state = e ? {
      playing: plays(e),
      muted: !audible(e),
      next: actions.has('nexttrack'),
      title: data?.title ?? '',
      artist: data?.artist || data?.album || '',
      artwork: artwork(data?.artwork),
      duration: Number.isFinite(e.duration) ? e.duration : 0,
      rate: e.playbackRate,
      width: e.isConnected ? e.videoWidth || 0 : 0,
      height: e.isConnected ? e.videoHeight || 0 : 0,
      ended: e.ended,
    } : {};
    const text = JSON.stringify(state);
    const time = e?.currentTime ?? 0;
    const expected = sentTime + rate * (now - sentAt) / 1000;
    if (text === sent && Math.abs(time - expected) < 1.5) return;
    sent = text;
    sentTime = time;
    sentAt = now;
    rate = state.playing ? state.rate : 0;
    webkit.messageHandlers.broMedia.postMessage({...state, time, frame});
  };
  const add = element => {
    if (!(element instanceof HTMLMediaElement) || seen.has(element)) return;
    seen.add(element);
    if (!element.isConnected || element.getRootNode() !== document) {
      known.add(new WeakRef(element));
    }
    for (const type of ['play', 'playing', 'pause', 'ended', 'volumechange',
                        'seeked', 'durationchange', 'loadeddata', 'emptied',
                        'resize', 'ratechange']) {
      element.addEventListener(type, tell);
    }
    // The page changes its title and picture without a word.
    element.addEventListener('timeupdate', () => {
      if (performance.now() - checked > 900) tell();
    });
    tell();
  };
  document.addEventListener('bro-media-element', event => {
    event.stopImmediatePropagation();
    add(event.submitter);
  }, true);
  document.addEventListener('bro-media-actions', event => {
    actions = new Set(String(event.detail).split(' '));
    if (current) tell();
  }, true);
  for (const type of ['play', 'playing']) {
    document.addEventListener(type, event => add(event.target), true);
  }

  // The video alone, over the whole view: the rest of the page stays as it
  // is, unseen.
  const sheet = new CSSStyleSheet();
  sheet.replaceSync(`
    :root, body { background: #000 !important; overflow: hidden !important; }
    * { visibility: hidden !important; cursor: default !important; }
    [data-bro-pip="up"] {
      transform: none !important; translate: none !important;
      rotate: none !important; scale: none !important;
      filter: none !important; backdrop-filter: none !important;
      perspective: none !important; contain: none !important;
      container-type: normal !important; will-change: auto !important;
      content-visibility: visible !important; clip-path: none !important;
      clip: auto !important; mask: none !important; opacity: 1 !important;
      animation: none !important; transition: none !important;
    }
    [data-bro-pip="video"] {
      visibility: visible !important; display: block !important;
      position: fixed !important; inset: 0 !important;
      width: 100vw !important; height: 100vh !important;
      min-width: 0 !important; min-height: 0 !important;
      max-width: none !important; max-height: none !important;
      margin: 0 !important; padding: 0 !important; border: 0 !important;
      border-radius: 0 !important; object-fit: contain !important;
      transform: none !important; translate: none !important;
      rotate: none !important; scale: none !important;
      clip-path: none !important; opacity: 1 !important;
      filter: none !important; background: #000 !important;
      z-index: 2147483647 !important; transition: none !important;
    }`);
  let pip = false;
  let marked = [], roots = [];
  let scroll = null;
  const restore = () => {
    for (const element of marked) element.removeAttribute('data-bro-pip');
    for (const root of roots) {
      root.adoptedStyleSheets =
          [...root.adoptedStyleSheets].filter(s => s !== sheet);
    }
    marked = [];
    roots = [];
  };
  // Again at each change: the page may move its video, or take another.
  const layOut = () => {
    if (!current?.isConnected || !area(current)) return false;
    const line = [current], trees = [];
    for (let node = current; node;) {
      node = node.assignedSlot ?? node.parentNode;
      if (node && !(node instanceof Element)) {
        trees.push(node);
        node = node.host;
      }
      if (node) line.push(node);
    }
    if (line.length === marked.length && line.every((e, i) => e === marked[i]))
      return true;
    restore();
    marked = line;
    roots = trees;
    marked.forEach((element, i) =>
        element.setAttribute('data-bro-pip', i ? 'up' : 'video'));
    for (const root of roots) {
      root.adoptedStyleSheets = [...root.adoptedStyleSheets, sheet];
    }
    return true;
  };

  self.broMedia = {
    run(name, value) {
      const act = (action, time) => document.dispatchEvent(new CustomEvent(
          'bro-media-do',
          {detail: time === undefined ? action : action + ' ' + time}));
      if (name === 'next') return act('nexttrack');
      if (!current) return;
      if (name === 'play' || name === 'pause') {
        if (actions.has(name)) act(name); else current[name]();
      } else if (name === 'mute') {
        current.muted = value;
        if (!value && !current.volume) current.volume = 1;
      } else if (name === 'seek') {
        if (actions.has('seekto')) act('seekto', value);
        else if (/(^|\.)netflix\.com$/.test(location.hostname))
          act('netflix-seek', value);
        else current.currentTime = value;
      } else if (name === 'fullscreen') {
        return current.requestFullscreen();
      }
    },
    pip(on) {
      if (on === pip) return on;
      if (on) scroll = [scrollX, scrollY];
      pip = on;
      if (on) return pip = layOut();
      restore();
      // Once the view has its size back.
      const [x, y] = scroll;
      setTimeout(() => scrollTo(x, y), 100);
    },
    // A player that nothing announced, in an open shadow tree.
    scan() {
      if (current) return;
      const walk = root => {
        for (const element of root.querySelectorAll('*')) {
          add(element);
          if (element.shadowRoot) walk(element.shadowRoot);
        }
      };
      walk(document);
    },
  };
})())JS";

}  // namespace bro::webkit

#endif  // BRO_BROWSER_WEBKIT_WEBKIT_MEDIA_SCRIPT_H_
