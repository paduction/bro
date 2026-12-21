// Bro's reading mode (//bro/browser/ui:reader_mode): the page's article,
// found by Readability, over the page in a shadow root, with its text size,
// font, theme, reading aloud and progress.
//
// Runs in Chrome's internal isolated world, after Readability.js: the page's
// scripts don't see this world's globals. Everything is built with DOM calls
// and constructed style sheets, which the page's CSP and Trusted Types don't
// block. Settings changes and closing go back to Bro as console messages
// ("bro-reader:" and JSON), read by the browser.
(() => {
  if (self.broReader) {
    return;
  }

  // Text sizes (px), 0 to 6; 2 by default.
  const SIZES = [15, 17, 19, 21, 23, 26, 30];
  const THEMES = ['auto', 'light', 'sepia', 'dark'];
  const SVG = 'http://www.w3.org/2000/svg';
  // Removed from the article: what runs, asks or embeds.
  const DROP = 'script, style, link, meta, noscript, form, input, button, ' +
      'select, textarea, object, embed, applet, frame, frameset, dialog, ' +
      'template, portal';
  const VIDEO_FRAMES =
      /^https:\/\/(www\.)?(youtube(-nocookie)?\.com|player\.vimeo\.com|(www\.)?dailymotion\.com)\//;
  // Read aloud, one at a time (the topmost of nested ones).
  const SPOKEN = 'p, h1, h2, h3, h4, h5, h6, li, blockquote, figcaption, dt, dd, pre';

  const STYLES = `
:host {
  all: initial !important;
  position: fixed !important;
  inset: 0 !important;
  width: auto !important;
  height: auto !important;
  max-width: none !important;
  max-height: none !important;
  margin: 0 !important;
  padding: 0 !important;
  border: 0 !important;
  display: block !important;
  z-index: 2147483647 !important;
  background: transparent !important;
  overflow: hidden !important;
}
.root {
  --bg: #fefdfc; --text: #191b1d; --secondary: #505357; --tertiary: #696c71;
  --hair: rgba(31, 34, 39, .1); --field: rgba(31, 34, 39, .06);
  --bar: rgba(254, 253, 252, .86); --shadow: 0 6px 24px rgba(0, 0, 0, .1), 0 0 0 .5px rgba(0, 0, 0, .1);
  position: absolute; inset: 0; overflow-y: auto; overflow-x: hidden;
  background: var(--bg); color: var(--text);
  font: 16px/1.5 -apple-system, system-ui, "Helvetica Neue", sans-serif;
  -webkit-font-smoothing: antialiased;
  outline: none; scroll-behavior: auto;
  animation: in .18s ease-out;
  color-scheme: light;
}
.root.sepia {
  --bg: #f7f0e4; --text: #3a3024; --secondary: #6b5c48; --tertiary: #857560;
  --hair: rgba(90, 64, 30, .14); --field: rgba(90, 64, 30, .08);
  --bar: rgba(247, 240, 228, .88);
}
.root.dark {
  --bg: #131416; --text: #edeef0; --secondary: #afb1b5; --tertiary: #8e9095;
  --hair: rgba(255, 255, 255, .1); --field: rgba(255, 255, 255, .08);
  --bar: rgba(36, 37, 40, .86); --shadow: 0 6px 24px rgba(0, 0, 0, .4), 0 0 0 .5px rgba(255, 255, 255, .12);
  color-scheme: dark;
}
.root.closing { animation: out .14s ease-in forwards; }
@keyframes in { from { opacity: 0; transform: translateY(6px); } }
@keyframes out { to { opacity: 0; } }

.progress { position: fixed; top: 0; left: 0; right: 0; height: 3px; z-index: 2; }
.progress > div { height: 100%; width: 0; background: var(--accent); border-radius: 0 2px 2px 0; }

.bar {
  position: fixed; top: 14px; right: 16px; z-index: 3;
  display: flex; align-items: center; gap: 2px; padding: 4px;
  background: var(--bar); border-radius: 12px; box-shadow: var(--shadow);
  -webkit-backdrop-filter: blur(20px) saturate(1.6); backdrop-filter: blur(20px) saturate(1.6);
  transition: opacity .2s, transform .2s;
}
.bar.hidden { opacity: 0; transform: translateY(-8px); pointer-events: none; }
.bar button {
  all: unset; box-sizing: border-box; height: 28px; min-width: 28px; padding: 0 7px;
  display: inline-flex; align-items: center; justify-content: center; gap: 6px;
  border-radius: 7px; color: var(--secondary); cursor: default;
  font: 500 13px/1 -apple-system, system-ui, sans-serif;
}
.bar button:hover { background: var(--field); color: var(--text); }
.bar button:focus-visible { box-shadow: 0 0 0 2px var(--accent); }
.bar button.on { color: var(--accent); }
.bar button:disabled { opacity: .35; background: none; }
.bar svg { width: 16px; height: 16px; fill: none; stroke: currentColor; stroke-width: 1.4;
  stroke-linecap: round; stroke-linejoin: round; }
.bar svg .fill { fill: currentColor; stroke: none; }
.bar .sep { width: 1px; height: 16px; background: var(--hair); margin: 0 4px; }
.bar .small { font-size: 11px; }
.bar .big { font-size: 16px; }
.bar .face { font-size: 15px; width: 34px; }
.bar .face.serif { font-family: ui-serif, "New York", Georgia, serif; }
.bar .swatch { padding: 0; width: 24px; min-width: 24px; }
.bar .swatch span {
  width: 16px; height: 16px; border-radius: 50%; box-sizing: border-box;
  border: 1px solid rgba(0, 0, 0, .18);
}
.root.dark .bar .swatch span { border-color: rgba(255, 255, 255, .25); }
.bar .swatch.selected span { box-shadow: 0 0 0 2px var(--bar), 0 0 0 3.5px var(--accent); }
.bar .swatch.auto span { background: linear-gradient(135deg, #fefdfc 50%, #131416 50%); }
.bar .swatch.light span { background: #fefdfc; }
.bar .swatch.sepia span { background: #f2e7d3; }
.bar .swatch.dark span { background: #131416; }

.page {
  box-sizing: border-box; max-width: calc(34em + 48px); margin: 0 auto;
  padding: 76px 24px 140px;
  font-family: ui-serif, "New York", Georgia, "Times New Roman", serif;
  font-size: var(--size); line-height: 1.62; color: var(--text);
  overflow-wrap: break-word; hyphens: auto; text-align: start;
}
.root.sans .page { font-family: -apple-system, system-ui, "Helvetica Neue", sans-serif; line-height: 1.58; }
.site {
  font: 600 12px/1.3 -apple-system, system-ui, sans-serif; letter-spacing: .06em;
  text-transform: uppercase; color: var(--accent); margin-bottom: 14px;
}
h1.title {
  font-size: 1.85em; line-height: 1.18; font-weight: 700; margin: 0 0 14px;
  letter-spacing: -.012em; hyphens: manual;
}
.meta {
  font: 14px/1.4 -apple-system, system-ui, sans-serif; color: var(--tertiary);
  padding-bottom: 28px; margin-bottom: 30px; border-bottom: 1px solid var(--hair);
}
.content p { margin: 0 0 1.05em; }
.content h1, .content h2, .content h3, .content h4, .content h5, .content h6 {
  line-height: 1.25; margin: 1.6em 0 .55em; font-weight: 700; hyphens: manual;
}
.content h1 { font-size: 1.45em; } .content h2 { font-size: 1.3em; }
.content h3 { font-size: 1.14em; } .content h4, .content h5, .content h6 { font-size: 1em; }
.content a { color: var(--accent); text-decoration: underline; text-decoration-thickness: 1px;
  text-underline-offset: .15em; text-decoration-color: color-mix(in srgb, var(--accent) 45%, transparent); }
.content img, .content video, .content picture, .content svg { max-width: 100%; height: auto; }
.content img { border-radius: 8px; display: block; margin: 0 auto; width: auto; max-height: 75vh; object-fit: contain; }
.content figure { margin: 1.6em 0; }
.content figcaption { font: 13px/1.45 -apple-system, system-ui, sans-serif; color: var(--tertiary);
  margin-top: 8px; text-align: center; }
.content blockquote { margin: 1.3em 0; padding: 0 0 0 1em; border-left: 3px solid var(--accent);
  color: var(--secondary); font-style: italic; }
.content ul, .content ol { padding-left: 1.4em; margin: 0 0 1.05em; }
.content li { margin: .3em 0; }
.content pre, .content code { font-family: ui-monospace, "SF Mono", Menlo, monospace; font-size: .82em; }
.content pre { background: var(--field); border-radius: 8px; padding: 12px 14px; overflow-x: auto;
  line-height: 1.5; hyphens: none; white-space: pre; }
.content :not(pre) > code { background: var(--field); border-radius: 4px; padding: .1em .3em; }
.content table { border-collapse: collapse; font-size: .85em; margin: 1.3em 0; display: block;
  overflow-x: auto; max-width: 100%; }
.content th, .content td { border: 1px solid var(--hair); padding: 6px 9px; text-align: start; }
.content hr { border: 0; border-top: 1px solid var(--hair); margin: 2em 0; }
.content iframe { width: 100%; aspect-ratio: 16 / 9; height: auto; border: 0; border-radius: 8px; }
.content .speaking { background: color-mix(in srgb, var(--accent) 16%, transparent);
  border-radius: 6px; box-shadow: 0 0 0 4px color-mix(in srgb, var(--accent) 16%, transparent); }

.toast {
  position: fixed; left: 50%; bottom: 28px; transform: translateX(-50%);
  padding: 10px 16px; border-radius: 12px; background: rgba(30, 31, 34, .92); color: #fff;
  font: 500 13px/1.3 -apple-system, system-ui, sans-serif; white-space: nowrap;
  box-shadow: 0 6px 24px rgba(0, 0, 0, .2); animation: in .18s ease-out;
}
@media (prefers-reduced-motion: reduce) {
  .root, .toast { animation: none; }
  .bar { transition: none; }
}
`;

  let sheet = null;
  function styles() {
    if (!sheet) {
      sheet = new CSSStyleSheet();
      sheet.replaceSync(STYLES);
    }
    return [sheet];
  }

  function el(tag, cls, text) {
    const e = document.createElement(tag);
    if (cls) {
      e.className = cls;
    }
    if (text) {
      e.textContent = text;
    }
    return e;
  }

  // The mockup's line icons (bro_icons.cc), 16 × 16.
  function icon(paths, fills) {
    const svg = document.createElementNS(SVG, 'svg');
    svg.setAttribute('viewBox', '0 0 16 16');
    svg.setAttribute('aria-hidden', 'true');
    for (const d of paths) {
      const p = document.createElementNS(SVG, 'path');
      p.setAttribute('d', d);
      svg.append(p);
    }
    for (const d of fills || []) {
      const p = document.createElementNS(SVG, 'path');
      p.setAttribute('d', d);
      p.setAttribute('class', 'fill');
      svg.append(p);
    }
    return svg;
  }
  const ICON_PLAY = [[], ['M5 3.2v9.6c0 .4.4.6.7.4l7.2-4.8c.3-.2.3-.6 0-.8L5.7 2.8c-.3-.2-.7 0-.7.4z']];
  const ICON_PAUSE = [[], ['M4.4 3h1.8a.4.4 0 0 1 .4.4v9.2a.4.4 0 0 1-.4.4H4.4a.4.4 0 0 1-.4-.4V3.4a.4.4 0 0 1 .4-.4zM9.8 3h1.8a.4.4 0 0 1 .4.4v9.2a.4.4 0 0 1-.4.4H9.8a.4.4 0 0 1-.4-.4V3.4a.4.4 0 0 1 .4-.4z']];
  const ICON_X = [['M4 4l8 8M12 4l-8 8']];

  function tell(message) {
    console.debug('bro-reader:' + JSON.stringify(message));
  }

  // The article, cleaned: nothing that runs or asks, links that open safely.
  function sanitize(root) {
    for (const e of root.querySelectorAll(DROP)) {
      e.remove();
    }
    for (const e of root.querySelectorAll('iframe')) {
      if (!VIDEO_FRAMES.test(e.getAttribute('src') || '')) {
        e.remove();
      }
    }
    for (const e of [root, ...root.querySelectorAll('*')]) {
      for (const a of [...e.attributes]) {
        const name = a.name.toLowerCase();
        if (name.startsWith('on') || name === 'style' || name === 'class' || name === 'width' && e.tagName !== 'IMG' ||
            name === 'height' && e.tagName !== 'IMG' ||
            /^(href|src|xlink:href|action|formaction|srcdoc|data)$/.test(name) &&
                /^\s*(javascript|data:text\/html|vbscript):/i.test(a.value)) {
          e.removeAttribute(a.name);
        }
      }
      if (e.tagName === 'A') {
        e.setAttribute('rel', 'noopener noreferrer');
      }
      if (e.tagName === 'IMG') {
        // Shown when reached, not all at once.
        e.setAttribute('loading', 'lazy');
        e.setAttribute('decoding', 'async');
      }
    }
  }

  // Minutes of reading at 230 words a minute (about 500 characters for
  // scripts without spaces).
  function minutes(text) {
    const words = (text.match(/\S+/g) || []).length;
    const cjk = (text.match(/[぀-ヿ㐀-鿿가-힯]/g) || []).length;
    return Math.max(1, Math.round(words / 230 + cjk / 500));
  }

  function parse() {
    if (typeof Readability !== 'function') {
      return null;
    }
    let article = null;
    try {
      const copy = document.cloneNode(true);
      article = new Readability(copy, {serializer: e => e}).parse();
    } catch (e) {
      return null;
    }
    if (!article || !article.content ||
        (article.textContent || '').trim().length < 250) {
      return null;
    }
    return article;
  }

  // Reading aloud: speechSynthesis (the Mac's voices, nothing leaves it),
  // block by block, the current one highlighted and kept in view.
  class Speaker {
    constructor(reader) {
      this.reader = reader;
      this.blocks = [];
      this.index = -1;
      this.state = 'idle';  // 'idle' | 'speaking' | 'paused'
    }

    collect() {
      const content = this.reader.content;
      const all = [...content.querySelectorAll(SPOKEN)];
      this.blocks = [this.reader.title,
                     ...all.filter(e => !e.parentElement.closest(SPOKEN) &&
                                        e.textContent.trim())];
    }

    toggle() {
      if (this.state === 'speaking') {
        speechSynthesis.pause();
        this.state = 'paused';
      } else if (this.state === 'paused') {
        speechSynthesis.resume();
        this.state = 'speaking';
      } else {
        this.collect();
        // From the first block in view.
        const top = this.reader.root.getBoundingClientRect().top + 60;
        const first = this.blocks.findIndex(b => b.getBoundingClientRect().bottom > top);
        this.state = 'speaking';
        this.speak(Math.max(0, first));
      }
      this.reader.updateListen();
    }

    speak(index) {
      this.mark(null);
      if (index >= this.blocks.length || !this.reader.root.isConnected) {
        this.stop();
        return;
      }
      this.index = index;
      const block = this.blocks[index];
      this.mark(block);
      const utterance = new SpeechSynthesisUtterance(block.textContent.replace(/\s+/g, ' ').trim());
      utterance.lang = this.reader.lang;
      utterance.onend = () => {
        if (this.state !== 'idle' && this.index === index) {
          this.speak(index + 1);
        }
      };
      utterance.onerror = utterance.onend;
      speechSynthesis.speak(utterance);
    }

    mark(block) {
      for (const e of this.reader.page.querySelectorAll('.speaking')) {
        e.classList.remove('speaking');
      }
      if (!block) {
        return;
      }
      block.classList.add('speaking');
      const box = block.getBoundingClientRect();
      const view = this.reader.root.getBoundingClientRect();
      if (box.top < view.top + 70 || box.bottom > view.bottom - 40) {
        this.reader.root.scrollBy({top: box.top - view.top - view.height / 3, behavior: 'smooth'});
      }
    }

    stop() {
      this.state = 'idle';
      this.index = -1;
      speechSynthesis.cancel();
      this.mark(null);
      this.reader.updateListen();
    }
  }

  class Reader {
    constructor(options, article) {
      this.options = options;
      this.strings = options.strings || {};
      this.prefs = {
        size: Math.min(6, Math.max(0, options.prefs?.size ?? 2)),
        font: options.prefs?.font === 'sans' ? 'sans' : 'serif',
        theme: THEMES.includes(options.prefs?.theme) ? options.prefs.theme : 'auto',
      };
      this.lang = article.lang || document.documentElement.lang || options.lang || '';
      this.speaker = new Speaker(this);
      this.build(article);
    }

    t(key, fallback) {
      return this.strings[key] || fallback;
    }

    build(article) {
      this.host = document.createElement('bro-reader');
      this.host.setAttribute('popover', 'manual');
      const shadow = this.host.attachShadow({mode: 'open'});
      shadow.adoptedStyleSheets = styles();

      const root = this.root = el('div', 'root');
      root.tabIndex = -1;
      root.style.setProperty('--accent', this.options.accent || '#8f6ce0');
      root.setAttribute('role', 'document');

      const progress = el('div', 'progress');
      this.progress = progress.appendChild(el('div'));
      root.append(progress, this.buildBar());

      const page = this.page = el('article', 'page');
      if (article.dir) {
        page.dir = article.dir;
      }
      if (this.lang) {
        page.lang = this.lang;
      }
      const site = article.siteName || location.hostname.replace(/^www\./, '');
      page.append(el('div', 'site', site));
      this.title = page.appendChild(
          el('h1', 'title', (article.title || document.title || '').trim()));
      const meta = [];
      const byline = (article.byline || '').trim().replace(/\s+/g, ' ');
      if (byline && byline.length < 90 && byline !== site) {
        meta.push(byline);
      }
      meta.push(this.t('minutes', '$1 min de lecture')
                    .replace('$1', minutes(article.textContent || '')));
      page.append(el('div', 'meta', meta.join(' · ')));

      const content = this.content = el('div', 'content');
      const body = document.adoptNode(article.content);
      sanitize(body);
      content.append(body);
      page.append(content);
      root.append(page);
      shadow.append(root);

      // Links within the article (notes): scrolled to here, the page's
      // address unchanged.
      content.addEventListener('click', e => {
        const a = e.target.closest('a[href]');
        if (!a || e.metaKey || e.ctrlKey || e.shiftKey) {
          return;
        }
        let url;
        try {
          url = new URL(a.getAttribute('href'), document.baseURI);
        } catch (error) {
          return;
        }
        const here = new URL(location.href);
        if (!url.hash || url.origin + url.pathname + url.search !==
                             here.origin + here.pathname + here.search) {
          return;
        }
        e.preventDefault();
        const id = decodeURIComponent(url.hash.slice(1));
        const target = shadow.getElementById(id) ||
                       content.querySelector(`[name="${CSS.escape(id)}"]`);
        if (target) {
          target.scrollIntoView({behavior: 'smooth', block: 'start'});
        }
      });
      root.addEventListener('scroll', () => this.onScroll(), {passive: true});
      root.addEventListener('mousemove', e => {
        if (e.clientY < 90) {
          this.bar.classList.remove('hidden');
        }
      }, {passive: true});
      this.onKey = e => {
        if (e.key === 'Escape' && !e.metaKey && !e.ctrlKey && !e.altKey) {
          e.preventDefault();
          e.stopImmediatePropagation();
          this.close();
        }
      };
      this.dark = matchMedia('(prefers-color-scheme: dark)');
      this.onScheme = () => this.apply();
    }

    button(cls, label, child, action) {
      const b = el('button', cls);
      b.type = 'button';
      b.title = label;
      b.setAttribute('aria-label', label);
      if (typeof child === 'string') {
        b.textContent = child;
      } else if (child) {
        b.append(child);
      }
      b.addEventListener('click', e => {
        e.stopPropagation();
        action();
      });
      return b;
    }

    buildBar() {
      const bar = this.bar = el('div', 'bar');
      bar.setAttribute('role', 'toolbar');
      this.smaller = this.button('small', this.t('smaller', 'Texte plus petit'), 'A',
                                 () => this.change({size: this.prefs.size - 1}));
      this.bigger = this.button('big', this.t('bigger', 'Texte plus grand'), 'A',
                                () => this.change({size: this.prefs.size + 1}));
      this.face = this.button('face', '', 'Aa',
                              () => this.change({font: this.prefs.font === 'serif' ? 'sans' : 'serif'}));
      bar.append(this.smaller, this.bigger, el('div', 'sep'), this.face, el('div', 'sep'));
      this.swatches = {};
      const names = {
        auto: this.t('auto', 'Comme le Mac'),
        light: this.t('light', 'Clair'),
        sepia: this.t('sepia', 'Sépia'),
        dark: this.t('dark', 'Sombre'),
      };
      for (const theme of THEMES) {
        const b = this.button('swatch ' + theme, names[theme], el('span'),
                              () => this.change({theme}));
        this.swatches[theme] = b;
        bar.append(b);
      }
      bar.append(el('div', 'sep'));
      this.listen = this.button('listen', '', null, () => this.speaker.toggle());
      bar.append(this.listen);
      if (typeof speechSynthesis === 'undefined') {
        this.listen.hidden = true;
      }
      bar.append(this.button('close', this.t('close', 'Quitter le mode lecture (Échap)'),
                             icon(...ICON_X), () => this.close()));
      return bar;
    }

    updateListen() {
      const state = this.speaker.state;
      const [paths, fills] = state === 'speaking' ? ICON_PAUSE : ICON_PLAY;
      const label = state === 'speaking' ? this.t('pause', 'Pause')
                  : state === 'paused' ? this.t('resume', 'Reprendre')
                  : this.t('listen', 'Écouter');
      this.listen.replaceChildren(icon(paths, fills), document.createTextNode(label));
      this.listen.title = state === 'idle' ? this.t('listenHint', 'Lire l’article à voix haute') : label;
      this.listen.classList.toggle('on', state !== 'idle');
    }

    change(prefs) {
      Object.assign(this.prefs, prefs);
      this.prefs.size = Math.min(6, Math.max(0, this.prefs.size));
      this.apply();
      tell({event: 'prefs', prefs: this.prefs});
    }

    apply() {
      const theme = this.prefs.theme === 'auto'
          ? (this.dark.matches ? 'dark' : 'light') : this.prefs.theme;
      this.root.classList.toggle('dark', theme === 'dark');
      this.root.classList.toggle('sepia', theme === 'sepia');
      this.root.classList.toggle('sans', this.prefs.font === 'sans');
      this.root.style.setProperty('--size', SIZES[this.prefs.size] + 'px');
      this.smaller.disabled = this.prefs.size === 0;
      this.bigger.disabled = this.prefs.size === SIZES.length - 1;
      this.face.classList.toggle('serif', this.prefs.font === 'sans');
      const face = this.prefs.font === 'serif'
          ? this.t('toSans', 'Police sans empattements')
          : this.t('toSerif', 'Police à empattements');
      this.face.title = face;
      this.face.setAttribute('aria-label', face);
      for (const [name, b] of Object.entries(this.swatches)) {
        b.classList.toggle('selected', name === this.prefs.theme);
        b.setAttribute('aria-pressed', name === this.prefs.theme);
      }
    }

    onScroll() {
      const root = this.root;
      const max = root.scrollHeight - root.clientHeight;
      this.progress.style.width = (max > 0 ? Math.min(1, root.scrollTop / max) * 100 : 100) + '%';
      const top = root.scrollTop;
      if (top > (this.lastTop ?? 0) + 6 && top > 120) {
        this.bar.classList.add('hidden');
      } else if (top < (this.lastTop ?? 0) - 6 || top < 60) {
        this.bar.classList.remove('hidden');
      }
      this.lastTop = top;
    }

    open() {
      this.apply();
      this.updateListen();
      const html = document.documentElement;
      this.overflow = html.style.getPropertyValue('overflow');
      this.overflowPriority = html.style.getPropertyPriority('overflow');
      html.style.setProperty('overflow', 'hidden', 'important');
      html.append(this.host);
      try {
        this.host.showPopover();
      } catch (e) {
        // Without the top layer: the highest z-index (:host).
      }
      addEventListener('keydown', this.onKey, true);
      this.dark.addEventListener('change', this.onScheme);
      this.root.focus({preventScroll: true});
      this.onScroll();
    }

    close(silent) {
      if (this.closed) {
        return;
      }
      this.closed = true;
      this.speaker.stop();
      removeEventListener('keydown', this.onKey, true);
      this.dark.removeEventListener('change', this.onScheme);
      const html = document.documentElement;
      if (this.overflow) {
        html.style.setProperty('overflow', this.overflow, this.overflowPriority);
      } else {
        html.style.removeProperty('overflow');
      }
      const remove = () => this.host.remove();
      if (silent || matchMedia('(prefers-reduced-motion: reduce)').matches) {
        remove();
      } else {
        this.root.classList.add('closing');
        setTimeout(remove, 150);
      }
      if (current === this) {
        current = null;
      }
      if (!silent) {
        tell({event: 'closed'});
      }
    }
  }

  let current = null;

  function toast(text) {
    const host = document.createElement('bro-reader');
    host.setAttribute('popover', 'manual');
    const shadow = host.attachShadow({mode: 'open'});
    shadow.adoptedStyleSheets = styles();
    shadow.append(el('div', 'toast', text));
    document.documentElement.append(host);
    try {
      host.showPopover();
    } catch (e) {
    }
    setTimeout(() => host.remove(), 2400);
  }

  self.broReader = {
    // Shows the article: "opened", or "none" (a note says there is none).
    open(options) {
      if (current && current.host.isConnected) {
        return 'opened';
      }
      const article = parse();
      if (!article) {
        toast((options.strings || {}).none || 'Pas d’article à lire sur cette page');
        return 'none';
      }
      current = new Reader(options, article);
      current.open();
      return 'opened';
    },
    close() {
      if (current) {
        current.close(/*silent=*/true);
      }
      return 'closed';
    },
    isOpen() {
      return !!current && current.host.isConnected;
    },
  };
})();
