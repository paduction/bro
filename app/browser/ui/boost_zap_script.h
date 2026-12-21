#ifndef BRO_BROWSER_UI_BOOST_ZAP_SCRIPT_H_
#define BRO_BROWSER_UI_BOOST_ZAP_SCRIPT_H_

// "Masquer des éléments" (site_boost.h): the element under the pointer is
// outlined, a click hides it, Esc ends. Run in Chrome's internal world, whose
// `broZap` the page does not see; what it says goes back by the promise of
// next(), which the page cannot fake, and the browser hides the elements.
// Only the user's own clicks and keys count (isTrusted).
//
// While it runs, a transparent popover lies over the page: the page gets no
// click meant for it. Nothing of it stays afterwards.
//
// A function of the interface's words; gives the first promise.
namespace bro {

inline constexpr char kBoostZapScript[] = R"js((function(words) {
  if (self.broZap) self.broZap.stop();

  // MARK: The selector. Short, made of what the site's authors name, not of
  // what their tools generate, and of this element alone.

  const states = new Set(['active', 'open', 'opened', 'closed', 'hover',
    'focus', 'focused', 'selected', 'visible', 'hidden', 'show', 'shown',
    'loaded', 'loading', 'current', 'disabled', 'enabled', 'collapsed',
    'expanded', 'animated', 'first', 'last', 'even', 'odd']);
  // Utility classes say what it looks like (Tailwind, Bootstrap).
  const utility = new RegExp('^(flex|grid|block|inline|table|contents|' +
    'relative|absolute|fixed|sticky|static|container|row|col|order|float|' +
    'clear|overflow|object|inset|top|right|bottom|left|[pm][xytrblse]?|' +
    'w|h|min|max|size|gap|space|divide|text|font|leading|tracking|' +
    'align|bg|border|rounded|shadow|ring|opacity|z|justify|items|self|' +
    'place|content|transition|duration|ease|transform|translate|rotate|' +
    'scale|cursor|select|pointer|sr|is|has|js|css|sc|jsx|jss|svelte|' +
    'emotion|styled|d|g|no|not)(-|$)');
  const isWord = (piece) =>
    piece.split(/(?=[A-Z])/).every((part) => {
      const p = part.toLowerCase();
      return /^[a-z]{2,16}$/.test(p) &&
          (/[aeiouy]/.test(p) ? p.length > 2 || piece === p
                              : p.length < 5 && piece === p);
    });
  // A name someone chose: words, with at most a short number.
  const isName = (name) => {
    if (name.length < 3 || name.length > 40 || !/^[A-Za-z]/.test(name)) {
      return false;
    }
    const pieces = name.split(/[-_]+/).filter(Boolean);
    return pieces.some((p) => p.length > 2 && isWord(p)) &&
        pieces.every((p) => isWord(p) || /^\d{1,2}$/.test(p));
  };
  const isClass = (name) => isName(name) && !utility.test(name) &&
      !states.has(name.toLowerCase());
  // A value that can go between quotes, and looks lasting.
  const isValue = (value) => !!value && value.length <= 60 &&
      !/["\\{}<>;@\u0000-\u001f]/.test(value) && !/\d{3}/.test(value);

  const attributes = ['data-testid', 'data-test-id', 'data-test', 'data-qa',
    'data-component', 'data-section', 'itemprop', 'name', 'aria-label',
    'title', 'alt'];
  const landmarks = new Set(['header', 'footer', 'nav', 'aside', 'main',
    'dialog', 'form', 'search']);

  // What `el` can be told by, the most lasting first.
  const names = (el) => {
    const tag = el.localName;
    if (!/^[a-z][a-z0-9-]*$/.test(tag)) return [];
    const list = [];
    const id = el.getAttribute('id') || '';
    if (isName(id)) {
      list.push('#' + id);
    } else {
      // "div-gpt-ad-1699-0": the words before the number.
      const words = /^([A-Za-z][A-Za-z_-]{5,30}?)[-_]?\d/.exec(id);
      if (words && isName(words[1])) list.push(`${tag}[id^="${words[1]}"]`);
    }
    if (tag.includes('-')) list.push(tag);
    for (const name of attributes) {
      const value = el.getAttribute(name);
      if (isValue(value)) list.push(`${tag}[${name}="${value}"]`);
    }
    const role = el.getAttribute('role');
    if (role && /^[a-z]{3,20}$/.test(role)) list.push(`${tag}[role="${role}"]`);
    if (landmarks.has(tag)) list.push(tag);
    const classes = [...el.classList].filter(isClass).slice(0, 4);
    for (const name of classes) list.push(`${tag}.${name}`);
    if (classes.length > 1) list.push(`${tag}.${classes.join('.')}`);
    const href = tag === 'a' ? el.getAttribute('href') : null;
    if (href && href !== '#' && !href.includes('?') && isValue(href)) {
      list.push(`a[href="${href}"]`);
    }
    return list;
  };
  const isOnly = (selector, el) => {
    try {
      const found = document.querySelectorAll(selector);
      return found.length === 1 && found[0] === el;
    } catch (e) {
      return false;
    }
  };
  // Its place among its parent's children of the same kind.
  const step = (el) => {
    const tag = el.localName;
    const same = [...el.parentElement.children]
        .filter((other) => other.localName === tag);
    return same.length === 1 ? tag
                             : `${tag}:nth-of-type(${same.indexOf(el) + 1})`;
  };
  const selectorOf = (el) => {
    const own = names(el);
    for (const name of own) if (isOnly(name, el)) return name;
    // Within the nearest ancestor that has a name of its own.
    let path = '';
    let child = el;
    for (let up = el.parentElement; up; up = up.parentElement) {
      if (!/^[a-z][a-z0-9-]*$/.test(child.localName)) return '';
      path = step(child) + (path && ' > ' + path);
      child = up;
      const anchor = up === document.body
          ? 'body' : names(up).find((name) => isOnly(name, up));
      if (!anchor) continue;
      for (const name of own) {
        const selector = `${anchor} ${name}`;
        if (selector.length <= 512 && isOnly(selector, el)) return selector;
      }
      const selector = `${anchor} > ${path}`;
      return selector.length <= 512 && isOnly(selector, el) ? selector : '';
    }
    return '';
  };

  // The words it is listed by: its own, else what it is.
  const labelOf = (el) => {
    const inner = (e) => (e.innerText || e.textContent || '');
    const heading = el.querySelector('h1,h2,h3,h4');
    for (const text of [el.getAttribute('aria-label'), el.getAttribute('alt'),
                        el.getAttribute('title'), heading && inner(heading),
                        inner(el)]) {
      const line = (text || '').replace(/\s+/g, ' ').trim();
      if (line) return line.slice(0, 80);
    }
    const tag = el.localName;
    if (tag === 'iframe') return words.frame;
    if (tag === 'video' || el.querySelector('video')) return words.video;
    if (['img', 'picture', 'svg', 'canvas'].includes(tag) ||
        el.querySelector('img,picture,svg')) return words.image;
    return words.element;
  };

  // MARK: What it shows, in a closed shadow tree.

  const sheet = new CSSStyleSheet();
  sheet.replaceSync(`
    * { box-sizing: border-box; }
    .frame { position: fixed; display: none; border-radius: 6px;
      border: 2px solid #0057ff; background: rgb(0 87 255 / .14);
      box-shadow: 0 0 0 1px rgb(255 255 255 / .7);
      transition: all 90ms cubic-bezier(.2, 0, 0, 1); }
    .bar { position: fixed; left: 50%; bottom: 24px; cursor: default;
      transform: translateX(-50%); display: flex; align-items: center;
      gap: 6px; padding: 6px 6px 6px 16px; border-radius: 22px;
      max-width: calc(100vw - 24px); white-space: nowrap; user-select: none;
      font: 13px/18px system-ui, sans-serif; color: #edeef0;
      background: rgb(37 39 41 / .97);
      box-shadow: 0 0 0 .5px rgb(255 255 255 / .12),
                  0 12px 36px rgb(0 0 0 / .4); }
    .text { flex: 1; overflow: hidden; text-overflow: ellipsis;
      margin-right: 8px; }
    button { all: unset; box-sizing: border-box; height: 30px; flex: none;
      padding: 0 14px; border-radius: 15px; line-height: 30px;
      color: #edeef0; background: rgb(255 255 255 / .1); }
    button:hover { background: rgb(255 255 255 / .18); }
    button:focus-visible { box-shadow: 0 0 0 2px #7aa7ff; }
    button:disabled { color: #8e9095; background: rgb(255 255 255 / .05); }
    .done, .done:hover { color: #fff; background: #0057ff; }
    .done:hover { background: #0047d6; }
    @media (prefers-reduced-motion: reduce) { .frame { transition: none; } }
  `);
  const host = document.createElement('div');
  const look = {
    all: 'initial', position: 'fixed', inset: '0', width: '100vw',
    height: '100vh', display: 'block', background: 'transparent',
    'z-index': '2147483647', cursor: 'crosshair', 'pointer-events': 'auto',
  };
  for (const [name, value] of Object.entries(look)) {
    host.style.setProperty(name, value, 'important');
  }
  const shadow = host.attachShadow({mode: 'closed'});
  shadow.adoptedStyleSheets = [sheet];
  const make = (tag, name, text, parent) => {
    const e = document.createElement(tag);
    e.className = name;
    e.textContent = text;
    return parent.appendChild(e);
  };
  const frame = make('div', 'frame', '', shadow);
  const bar = make('div', 'bar', '', shadow);
  bar.setAttribute('role', 'toolbar');
  const text = make('span', 'text', words.hint, bar);
  text.setAttribute('aria-live', 'polite');
  const undo = make('button', 'undo', words.undo, bar);
  const done = make('button', 'done', words.done, bar);
  undo.disabled = true;

  // MARK: What the user does.

  const said = [];
  let listener = null;
  const say = (what) => {
    const json = JSON.stringify(what);
    if (listener) {
      listener(json);
      listener = null;
    } else {
      said.push(json);
    }
  };
  const next = () => said.length
      ? Promise.resolve(said.shift())
      : new Promise((resolve) => { listener = resolve; });

  let base = null;     // Under the pointer.
  let current = null;  // It, or what it is in (the arrow keys).
  let pointer = null;
  let count = 0;

  const canHide = (el) => el && el !== document.body &&
      el !== document.documentElement && el !== host && !el.contains(host);
  const draw = () => {
    const box = current && current.isConnected
        ? current.getBoundingClientRect() : null;
    if (!box || !box.width || !box.height) {
      frame.style.display = 'none';
      return;
    }
    const left = Math.max(0, box.left - 2);
    const top = Math.max(0, box.top - 2);
    frame.style.display = 'block';
    frame.style.left = left + 'px';
    frame.style.top = top + 'px';
    frame.style.width = Math.min(innerWidth, box.right + 2) - left + 'px';
    frame.style.height = Math.min(innerHeight, box.bottom + 2) - top + 'px';
  };
  const find = () => {
    let el = pointer && document.elementsFromPoint(pointer.x, pointer.y)
        .find((e) => e !== host);
    // A drawing is hidden whole.
    while (el && el.ownerSVGElement) el = el.ownerSVGElement;
    if (!canHide(el)) el = null;
    if (el !== base) base = current = el;
    draw();
  };
  const hide = () => {
    const el = current;
    if (!canHide(el)) return;
    const selector = selectorOf(el);
    if (!selector) {
      text.textContent = words.cannot;
      return;
    }
    say({event: 'hide', selector, label: labelOf(el)});
    base = current = null;
    draw();
  };

  const controller = new AbortController();
  const on = (target, types, run, options) => {
    for (const type of types) {
      target.addEventListener(type, run,
                              {signal: controller.signal, ...options});
    }
  };
  const stop = () => {
    controller.abort();
    host.remove();
    delete self.broZap;
  };
  const finish = () => {
    stop();
    say({event: 'done'});
  };

  // Outside of the closed shadow tree, an event does not say where in it it
  // comes from: the bar, which gets it first, notes it.
  const presses = ['pointerdown', 'pointerup', 'mousedown', 'mouseup', 'click',
    'auxclick', 'dblclick', 'contextmenu', 'touchstart', 'touchend'];
  let bars = null;
  const inBar = (e) => e === bars;
  on(bar, [...presses, 'pointermove'], (e) => { bars = e; });
  // Kept from the page, which would close its menus, or follow a link.
  on(host, presses, (e) => {
    e.stopPropagation();
    if (!inBar(e) && e.type !== 'touchstart') e.preventDefault();
    if (e.isTrusted && e.type === 'click' && !inBar(e)) {
      // What is there now: the page may have moved under the pointer.
      pointer = {x: e.clientX, y: e.clientY};
      find();
      hide();
    }
  });
  on(bar, ['click'], (e) => {
    if (!e.isTrusted) return;
    const path = e.composedPath();
    if (path.includes(done)) finish();
    if (path.includes(undo) && !undo.disabled) say({event: 'undo'});
  });
  on(host, ['pointermove'], (e) => {
    e.stopPropagation();
    pointer = inBar(e) ? null : {x: e.clientX, y: e.clientY};
    find();
  });
  on(host, ['pointerleave'], () => { pointer = null; find(); });
  // The page scrolls by itself under the popover, not the lists in it.
  on(host, ['wheel'], (e) => {
    const root = document.scrollingElement;
    for (let el = base; el && el !== root; el = el.parentElement) {
      const style = getComputedStyle(el);
      if (/auto|scroll/.test(style.overflowY) &&
          el.scrollHeight > el.clientHeight) {
        el.scrollBy(e.deltaX, e.deltaY);
        break;
      }
    }
  }, {passive: true});
  on(window, ['scroll', 'resize'], find, {capture: true, passive: true});
  on(window, ['keydown'], (e) => {
    if (!e.isTrusted) return;
    if (e.key === 'Escape') {
      finish();
    } else if (e.key === 'z' && e.metaKey && !e.shiftKey) {
      if (!undo.disabled) say({event: 'undo'});
    } else if (e.key === 'ArrowUp' && current) {
      if (canHide(current.parentElement)) current = current.parentElement;
      draw();
    } else if (e.key === 'ArrowDown' && current) {
      // Back toward the pointer.
      let el = base;
      while (el && el !== current && el.parentElement !== current) {
        el = el.parentElement;
      }
      current = el || current;
      draw();
    } else {
      return;
    }
    e.preventDefault();
    e.stopImmediatePropagation();
  }, {capture: true});

  // In the dialog that blocks the rest of the page, if one does.
  const dialogs = document.querySelectorAll('dialog:modal');
  (dialogs[dialogs.length - 1] || document.documentElement).append(host);
  host.popover = 'manual';
  host.showPopover();
  // Its buttons stay in place when its words change.
  bar.style.minWidth = bar.offsetWidth + 'px';

  self.broZap = {
    next,
    stop,
    // The browser's answer: how many it hid since the start.
    hidden(hiddenCount, message) {
      count = hiddenCount;
      undo.disabled = !count;
      text.textContent = message;
      // The page moved into the place left.
      requestAnimationFrame(() => requestAnimationFrame(find));
    },
    selectorOf,
  };
  return next();
}))js";

}  // namespace bro

#endif  // BRO_BROWSER_UI_BOOST_ZAP_SCRIPT_H_
