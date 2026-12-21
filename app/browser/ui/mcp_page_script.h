#ifndef BRO_BROWSER_UI_MCP_PAGE_SCRIPT_H_
#define BRO_BROWSER_UI_MCP_PAGE_SCRIPT_H_

// The only script Bro runs in a page an assistant drives (mcp_page.cc), in a
// world of its own: the page's scripts neither see nor change it. A function
// of an operation's name and its argument, `this` being the element it is
// about, if any. The assistant chooses neither: the operations are these.
namespace bro::mcp {

inline constexpr char kPageScript[] = R"js(function(op, arg) {
  const el = this && this.nodeType
      ? (this.nodeType === 1 ? this : this.parentElement) : null;
  const win = el ? el.ownerDocument.defaultView : window;
  const doc = win ? win.document : null;

  // A field as bro::mcp::FieldInfo wants it.
  const describe = (e) => {
    const attr = (name) => e.getAttribute(name) || '';
    const tag = e.tagName.toUpperCase();
    const root = e.getRootNode();
    const texts = [];
    for (const label of e.labels || []) texts.push(label.textContent);
    for (const id of attr('aria-labelledby').split(/\s+/)) {
      const label = id && root.getElementById && root.getElementById(id);
      if (label) texts.push(label.textContent);
    }
    texts.push(attr('aria-label'), attr('placeholder'), attr('title'));
    return {
      tag,
      type: tag === 'INPUT' || tag === 'SELECT' ? e.type : attr('type'),
      autocomplete: attr('autocomplete'),
      name: attr('name'),
      id: attr('id'),
      label: texts.join(' ').replace(/\s+/g, ' ').trim().slice(0, 400),
    };
  };
  // What can be done with it.
  const kind = (e) => {
    const tag = e.tagName.toUpperCase();
    if (tag === 'SELECT') return 'select';
    if (tag === 'OPTION') return 'option';
    if (tag === 'TEXTAREA') return 'text';
    if (tag === 'INPUT') {
      if (e.type === 'file') return 'file';
      if (['checkbox', 'radio', 'button', 'submit', 'reset', 'image',
           'hidden'].includes(e.type)) return 'button';
      return ['date', 'time', 'month', 'week', 'datetime-local', 'color',
              'range'].includes(e.type) ? 'value' : 'text';
    }
    return e.isContentEditable ? 'rich' : 'none';
  };
  const up = (e) => e.assignedSlot || e.parentElement ||
      (e.getRootNode().host || null);
  const inside = (e, ancestor) => {
    for (; e; e = up(e)) if (e === ancestor) return true;
    return false;
  };
  // The deepest element at a point of `w`, through open shadow roots.
  const at = (w, x, y) => {
    let hit = w.document.elementFromPoint(x, y);
    while (hit && hit.shadowRoot) {
      const inner = hit.shadowRoot.elementFromPoint(x, y);
      if (!inner || inner === hit) break;
      hit = inner;
    }
    return hit;
  };
  const isFrame = (e) =>
      ['IFRAME', 'FRAME', 'OBJECT', 'EMBED'].includes(e.tagName.toUpperCase());
  const fieldsOf = (root, found) => {
    for (const e of root.querySelectorAll('*')) {
      if (e.matches('input, textarea, select, [contenteditable]')) {
        found.push(e);
      }
      if (e.shadowRoot) fieldsOf(e.shadowRoot, found);
    }
    return found;
  };

  switch (op) {
    case 'size':
      return {width: innerWidth, height: innerHeight};

    // The element's description.
    case 'field':
      if (!el || !el.isConnected) return {error: 'gone'};
      return {...describe(el), kind: kind(el),
              disabled: el.matches(':disabled'),
              readonly: !!el.readOnly};

    // Where to click the element, in the page's viewport.
    case 'point': {
      if (!el || !el.isConnected) return {error: 'gone'};
      // A box of its own, or its label's (a styled checkbox hides its input).
      const place = (e) => {
        e.scrollIntoViewIfNeeded(true);
        for (const r of e.getClientRects()) {
          const left = Math.max(r.left, 0), top = Math.max(r.top, 0);
          const right = Math.min(r.right, win.innerWidth);
          const bottom = Math.min(r.bottom, win.innerHeight);
          if (right - left < 2 || bottom - top < 2) continue;
          const x = (left + right) / 2, y = (top + bottom) / 2;
          const hit = at(win, x, y);
          if (hit && (inside(hit, e) ||
                      [...(e.labels || [])].some((l) => inside(hit, l)))) {
            return {x, y};
          }
        }
        return null;
      };
      let point = place(el);
      if (!point) {
        // A bar stuck at the page's edge may have covered it.
        el.scrollIntoView({block: 'center', inline: 'center',
                           behavior: 'instant'});
        point = place(el);
      }
      for (const label of point ? [] : el.labels || []) {
        point = point || place(label);
      }
      if (!point) {
        const r = el.getBoundingClientRect();
        const hit = r.width && r.height
            ? at(win, r.left + r.width / 2, r.top + r.height / 2) : null;
        return {error: r.width && r.height ? 'covered' : 'hidden',
                by: hit ? hit.tagName.toLowerCase() : ''};
      }
      // Out of the frames around it, to the page's own viewport.
      for (let w = win; w.parent !== w;) {
        const frame = w.frameElement;
        if (!frame) return {error: 'frame'};
        const box = frame.getBoundingClientRect();
        point.x = box.left + (frame.clientLeft + point.x) *
            (box.width / (frame.offsetWidth || box.width || 1));
        point.y = box.top + (frame.clientTop + point.y) *
            (box.height / (frame.offsetHeight || box.height || 1));
        w = w.parent;
        const hit = at(w, point.x, point.y);
        if (!hit || !inside(hit, frame)) {
          return {error: 'covered', by: hit ? hit.tagName.toLowerCase() : ''};
        }
      }
      return {x: point.x, y: point.y, kind: kind(el), frame: isFrame(el),
              disabled: el.matches(':disabled')};
    }

    // What is at a point of the page's viewport.
    case 'at': {
      let w = window, [x, y] = arg;
      if (x < 0 || y < 0 || x >= innerWidth || y >= innerHeight) {
        return {error: 'outside'};
      }
      for (;;) {
        const hit = at(w, x, y);
        if (!hit) return {error: 'outside'};
        let inner = null;
        try {
          inner = isFrame(hit) && hit.contentDocument
              ? hit.contentWindow : null;
        } catch (e) {
        }
        if (!inner) {
          return {x: arg[0], y: arg[1], kind: kind(hit), frame: isFrame(hit)};
        }
        const box = hit.getBoundingClientRect();
        x = x - box.left - hit.clientLeft;
        y = y - box.top - hit.clientTop;
        w = inner;
      }
    }

    // Gives it the focus, its text selected ('all') or the caret at its end.
    case 'focus': {
      if (!el || !el.isConnected) return {error: 'gone'};
      el.scrollIntoViewIfNeeded(true);
      el.focus({preventScroll: true});
      if (!el.matches(':focus') && !el.closest(':focus')) {
        return {error: 'focus'};
      }
      if (kind(el) === 'rich') {
        const range = doc.createRange();
        range.selectNodeContents(el);
        if (arg !== 'all') range.collapse(false);
        const selection = win.getSelection();
        selection.removeAllRanges();
        selection.addRange(range);
      } else if (el.select) {
        el.select();
        // Not every type has a caret one can move (numbers, emails).
        if (arg !== 'all') {
          try {
            el.setSelectionRange(el.value.length, el.value.length);
          } catch (e) {
          }
        }
      }
      return {empty: !(kind(el) === 'rich' ? el.textContent : el.value)};
    }

    // What it holds now.
    case 'value':
      if (!el || !el.isConnected) return {error: 'gone'};
      return {value: kind(el) === 'rich' ? el.innerText : el.value};

    // A date, a color, a range…: fields one doesn't type text into.
    case 'set': {
      if (!el || !el.isConnected) return {error: 'gone'};
      const before = el.value;
      el.value = arg;
      if (el.type === 'range' ? Number(el.value) !== Number(arg)
                              : el.value.toLowerCase() !== arg.toLowerCase()) {
        el.value = before;
        return {error: 'format', type: el.type, before};
      }
      for (const type of ['input', 'change']) {
        el.dispatchEvent(new win.Event(type, {bubbles: true, composed: true}));
      }
      return {value: el.value};
    }

    // Chooses options of a list, by value or text.
    case 'select': {
      if (!el || !el.isConnected) return {error: 'gone'};
      const clean = (text) => text.replace(/\s+/g, ' ').trim();
      const all = [...el.options];
      const chosen = [];
      for (const wanted of arg) {
        const name = clean(wanted).toLowerCase();
        const option = all.find((o) => o.value === wanted) ||
            all.find((o) => clean(o.label || o.text).toLowerCase() === name);
        if (!option || option.matches(':disabled')) {
          return {error: 'option',
                  options: all.slice(0, 60).map((o) => clean(o.label || o.text)
                      .slice(0, 80))};
        }
        chosen.push(option);
      }
      if (!el.multiple && chosen.length !== 1) return {error: 'one'};
      for (const option of all) option.selected = chosen.includes(option);
      for (const type of ['input', 'change']) {
        el.dispatchEvent(new win.Event(type, {bubbles: true, composed: true}));
      }
      return {chosen: chosen.map((o) => clean(o.label || o.text))};
    }

    // Scrolls what scrolls around the element (the page's middle without
    // one): arg is {x, y} in screens, or in pixels with `pixels`.
    case 'scroll': {
      const page = doc.scrollingElement || doc.documentElement;
      const axis = arg.y ? 'y' : 'x';
      const step = arg.y || arg.x;
      const room = (e) => {
        const [pos, size, view] = axis === 'y'
            ? [e.scrollTop, e.scrollHeight, e.clientHeight]
            : [e.scrollLeft, e.scrollWidth, e.clientWidth];
        return step > 0 ? size - view - pos > 1 : pos > 0;
      };
      const scrolls = (e) => {
        if (e === page) return room(e);
        const style = win.getComputedStyle(e);
        return /auto|scroll|overlay/.test(
            axis === 'y' ? style.overflowY : style.overflowX) && room(e);
      };
      let target = el || at(win, win.innerWidth / 2, win.innerHeight / 2);
      while (target && !scrolls(target)) target = up(target);
      target = target || page;
      const before = [target.scrollLeft, target.scrollTop];
      const unit = arg.pixels ? 1
          : 0.85 * (axis === 'y' ? target.clientHeight : target.clientWidth);
      target.scrollBy({left: axis === 'x' ? step * unit : 0,
                       top: axis === 'y' ? step * unit : 0,
                       behavior: 'instant'});
      return {
        moved: before[0] !== target.scrollLeft ||
            before[1] !== target.scrollTop,
        page: target === page,
        position: Math.round(axis === 'y' ? target.scrollTop
                                          : target.scrollLeft),
        size: axis === 'y' ? target.scrollHeight : target.scrollWidth,
        view: axis === 'y' ? target.clientHeight : target.clientWidth,
      };
    }
    case 'show':
      if (!el || !el.isConnected) return {error: 'gone'};
      el.scrollIntoView({block: 'center', inline: 'nearest',
                         behavior: 'instant'});
      return {moved: true};

    // What has the focus in this frame.
    case 'focused': {
      let active = document.activeElement;
      while (active && active.shadowRoot && active.shadowRoot.activeElement) {
        active = active.shadowRoot.activeElement;
      }
      if (!active) return {kind: 'none'};
      return {...describe(active), kind: kind(active), frame: isFrame(active),
              readonly: !!active.readOnly,
              // A closed shadow root: what is in it can't be told.
              opaque: active.tagName.includes('-') && !active.shadowRoot &&
                  !active.isContentEditable};
    }

    // For a picture: this frame's fields, then the ones to hide, then back.
    case 'fields': {
      const list = fieldsOf(document, []);
      globalThis.broFields = list;
      return {
        width: innerWidth,
        fields: list.map((e) => ({
          ...describe(e),
          // Only what may be a card's number is looked at.
          digits: /^[\d\s-]{13,30}$/.test(e.value || '') ? e.value : '',
        })),
      };
    }
    case 'mask': {
      const properties = ['-webkit-text-fill-color', 'color', 'text-shadow',
                          'background-image', 'transition'];
      const values = ['transparent', 'transparent', 'none', 'none', 'none'];
      globalThis.broMasked = [];
      let hidden = 0;
      for (const index of arg) {
        const e = (globalThis.broFields || [])[index];
        if (!e) continue;
        globalThis.broMasked.push([e, properties.map((name) =>
            [name, e.style.getPropertyValue(name),
             e.style.getPropertyPriority(name)])]);
        properties.forEach((name, i) =>
            e.style.setProperty(name, values[i], 'important'));
        if (getComputedStyle(e).webkitTextFillColor === 'rgba(0, 0, 0, 0)') {
          ++hidden;
        }
      }
      return {hidden};
    }
    case 'unmask':
      for (const [e, properties] of globalThis.broMasked || []) {
        for (const [name, value, priority] of properties) {
          if (value) {
            e.style.setProperty(name, value, priority);
          } else {
            e.style.removeProperty(name);
          }
        }
      }
      globalThis.broMasked = [];
      globalThis.broFields = [];
      return {};
  }
  return {error: 'unknown'};
})js";

}  // namespace bro::mcp

#endif  // BRO_BROWSER_UI_MCP_PAGE_SCRIPT_H_
