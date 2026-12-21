// Bro's scriptlets: small functions run in a page's main world before its
// own scripts, on the sites the filter rules name (`site##+js(name, args)`).
// Written for Bro; names and arguments follow uBlock Origin's so that the
// filter lists' rules work unchanged.
//
// Bro's page agent appends the calls: (function (calls) {...})([["name",
// "arg"], ...]). Nothing here may throw into the page.
(function (calls) {
  'use strict';

  // Wrapped natives keep their exact native toString(): pages that check
  // for tampering still see `function parse() { [native code] }`.
  const originals = new WeakMap();
  const toString = Function.prototype.toString;
  const maskedToString = new Proxy(toString, {
    apply: (target, self, args) =>
      Reflect.apply(toString, originals.get(self) || self, args),
  });
  originals.set(maskedToString, toString);
  Function.prototype.toString = maskedToString;

  const wrap = (owner, name, makeApply) => {
    const original = owner[name];
    if (typeof original !== 'function') {
      return;
    }
    const wrapper = new Proxy(original, {apply: makeApply(original)});
    originals.set(wrapper, original);
    owner[name] = wrapper;
  };

  const constants = {
    'undefined': undefined, 'null': null, 'true': true, 'false': false,
    '': '', 'emptyStr': '', 'emptyArr': [], 'emptyObj': {},
    'noopFunc': function () {}, 'trueFunc': () => true,
    'falseFunc': () => false, 'zero': 0, 'one': 1,
  };
  const constantOf = (raw) => {
    if (Object.prototype.hasOwnProperty.call(constants, raw)) {
      return constants[raw];
    }
    return /^-?\d+$/.test(raw) ? Number(raw) : undefined;
  };

  // Calls `onLast(owner, property)` on the object that holds the last
  // property of `chain` ("a.b.c"), now or once the path exists.
  const onChain = (chain, onLast) => {
    const parts = chain.split('.');
    const step = (owner, index) => {
      const property = parts[index];
      if (index === parts.length - 1) {
        onLast(owner, property);
        return;
      }
      let current = owner[property];
      if (current instanceof Object) {
        step(current, index + 1);
        return;
      }
      try {
        Object.defineProperty(owner, property, {
          configurable: true,
          get: () => current,
          set: (value) => {
            current = value;
            if (value instanceof Object) {
              step(value, index + 1);
            }
          },
        });
      } catch (e) {}
    };
    step(window, 0);
  };

  const abortError = () => new ReferenceError('');

  // Deletes the space-separated `paths` ("a.b c") from parsed JSON, when the
  // `required` paths are all present.
  const makePruner = (paths, required) => {
    const toPrune = paths.split(/\s+/).filter(Boolean).map((p) => p.split('.'));
    const needs = (required || '').split(/\s+/).filter(Boolean)
        .map((p) => p.split('.'));
    const has = (object, path) => {
      for (const key of path) {
        if (!(object instanceof Object) || !(key in object)) {
          return false;
        }
        object = object[key];
      }
      return true;
    };
    return (object) => {
      if (!(object instanceof Object) ||
          !needs.every((path) => has(object, path))) {
        return object;
      }
      for (const path of toPrune) {
        let owner = object;
        for (const key of path.slice(0, -1)) {
          owner = owner instanceof Object ? owner[key] : undefined;
        }
        if (owner instanceof Object) {
          delete owner[path[path.length - 1]];
        }
      }
      return object;
    };
  };

  const pruneJson = (prune) => {
    wrap(JSON, 'parse', (original) => (target, self, args) =>
      prune(Reflect.apply(original, self, args)));
    wrap(Response.prototype, 'json', (original) => (target, self, args) =>
      Reflect.apply(original, self, args).then(prune));
  };

  const scriptlets = {
    'set-constant': (chain, raw) => {
      const value = constantOf(raw);
      onChain(chain, (owner, property) => {
        try {
          Object.defineProperty(owner, property, {
            configurable: false, get: () => value, set: () => {},
          });
        } catch (e) {}
      });
    },

    'abort-on-property-read': (chain) => {
      onChain(chain, (owner, property) => {
        try {
          Object.defineProperty(owner, property, {
            configurable: false,
            get: () => { throw abortError(); },
            set: () => {},
          });
        } catch (e) {}
      });
    },

    'abort-on-property-write': (chain) => {
      onChain(chain, (owner, property) => {
        try {
          Object.defineProperty(owner, property, {
            configurable: false, set: () => { throw abortError(); },
          });
        } catch (e) {}
      });
    },

    'json-prune': (paths, required) => {
      pruneJson(makePruner(paths, required));
    },

    // YouTube sends its video ads with the player's data (adPlacements,
    // playerAds...), in the page (ytInitialPlayerResponse) and in its API
    // responses: remove them there. Ads that still start are skipped to
    // their end.
    'bro-youtube': () => {
      const adKeys = 'adPlacements adSlots playerAds adBreakHeartbeatParams';
      const prune = makePruner(
          adKeys + ' ' + adKeys.split(' ').map((k) => 'playerResponse.' + k)
              .join(' '));
      pruneJson(prune);
      for (const name of ['ytInitialPlayerResponse']) {
        let current = prune(window[name]);
        try {
          Object.defineProperty(window, name, {
            configurable: true,
            get: () => current,
            set: (value) => { current = prune(value); },
          });
        } catch (e) {}
      }

      // An ad that still starts: muted, sent to its end and played, so that
      // it ends at once and the video follows. Media events do not bubble
      // but reach the document while capturing: no polling.
      const skip = (event) => {
        const video = event.target;
        if (!(video instanceof HTMLVideoElement) ||
            !video.closest('.html5-video-player.ad-showing')) {
          return;
        }
        video.muted = true;
        if (Number.isFinite(video.duration) && video.duration > 0 &&
            video.currentTime < video.duration - 0.1) {
          video.currentTime = video.duration;
        }
        if (video.paused) {
          video.play().catch(() => {});
        }
        for (const button of document.querySelectorAll(
                 '.ytp-skip-ad-button, .ytp-ad-skip-button, ' +
                 '.ytp-ad-skip-button-modern')) {
          button.click();
        }
      };
      for (const type of ['loadedmetadata', 'durationchange', 'play',
                          'timeupdate']) {
        document.addEventListener(type, skip, true);
      }
    },

    // Cookie banners: Bro answers "refuse" for the user, as soon as one
    // shows (every page where the ad blocker works; the shield's switch
    // turns it off for a site). Known consent managers by their own refuse
    // button, the others by a button that says so inside a cookie dialog.
    // Never "accept": a banner without a way to refuse ("pay or accept")
    // stays for the user.
    'bro-cookies': () => {
      const KNOWN = [
        '#onetrust-reject-all-handler',
        '#didomi-notice-disagree-button',
        '.didomi-continue-without-agreeing',
        '#CybotCookiebotDialogBodyButtonDecline',
        '#CybotCookiebotDialogBodyLevelButtonLevelOptinDeclineAll',
        '#axeptio_btn_dismiss',
        '.fc-cta-do-not-consent',
        '.cky-btn-reject',
        '.cmplz-btn.cmplz-deny',
        '.iubenda-cs-reject-btn',
        '.osano-cm-denyAll',
        '.cm-btn-decline',
        '[data-tid="banner-decline"]',
        '[data-testid="uc-deny-all-button"]',
        '#truste-consent-required',
        '.sp_choice_type_REJECT_ALL',
        '#tarteaucitronAllDenied2',
        '.moove-gdpr-infobar-reject-btn',
        '#cookie_action_close_header_reject',
      ].join(',');
      // Consent managers that draw in a shadow root.
      const HOSTS = ['#usercentrics-root', '#usercentrics-cmp-ui',
                     '#cmpwrapper', 'efilli-layout-dynamic'];
      const REFUSE = new RegExp(
          '^(tout refuser|refuser tout|tout rejeter|rejeter tout|refuser|' +
          'je refuse|rejeter|continuer sans accepter|refuser et fermer|' +
          'non merci|reject all|reject|decline all|decline|deny all|deny|' +
          'refuse all|only necessary|necessary only|essential only|' +
          'only essential|use necessary cookies only|reject non-essential|' +
          'alle ablehnen|ablehnen|nur notwendige|rechazar todo|rechazar|' +
          'rifiuta tutto|rifiuta|alles weigeren|weigeren|recusar tudo|' +
          'recusar)( (les |tous les |all |optional )?cookies)?$');
      const ABOUT = /cookie|consent|traceur|tracker|datenschutz|privacy|confidentialit|rgpd|gdpr/i;
      const text = (element) => (element.innerText || element.value || '')
          .replace(/\s+/g, ' ').trim().toLowerCase()
          .replace(/[\u00a0.!:×✕→>]+$/, '').trim();
      const visible = (element) => {
        if (!element.getClientRects().length) {
          return false;
        }
        const style = getComputedStyle(element);
        return style.visibility !== 'hidden' && style.opacity !== '0';
      };
      // A dialog over the page (or a consent page, or a manager's frame).
      const standalone = window.top !== window ||
          /^(consent|cmp|privacy|cookies?)\./.test(location.hostname);
      const inBanner = (element) => {
        let about = false;
        let over = standalone;
        for (let node = element, depth = 0; node && depth < 12;
             node = node.parentElement || node.getRootNode().host, depth++) {
          if (!(node instanceof Element)) {
            break;
          }
          if (!about && ABOUT.test((node.id || '') + ' ' +
                                   (node.className?.toString?.() || '') + ' ' +
                                   (node.getAttribute('aria-label') || ''))) {
            about = true;
          }
          if (!over) {
            const style = getComputedStyle(node);
            over = style.position === 'fixed' || style.position === 'sticky' ||
                   node.getAttribute('role') === 'dialog' ||
                   node.getAttribute('aria-modal') === 'true';
          }
          if (!about && depth > 1 && node.innerText &&
              node.innerText.length < 4000 && ABOUT.test(node.innerText)) {
            about = true;
          }
          if (about && over) {
            return true;
          }
        }
        return false;
      };
      const roots = () => {
        const list = [document];
        for (const host of document.querySelectorAll(HOSTS.join(','))) {
          if (host.shadowRoot) {
            list.push(host.shadowRoot);
          }
        }
        return list;
      };
      const clicked = new WeakSet();
      let done = false;
      const press = (element) => {
        clicked.add(element);
        element.click();
        done = true;
      };
      const look = () => {
        if (done) {
          return;
        }
        for (const root of roots()) {
          for (const button of root.querySelectorAll(KNOWN)) {
            if (!clicked.has(button) && visible(button)) {
              press(button);
              return;
            }
          }
          for (const button of root.querySelectorAll(
                   'button, [role="button"], a, input[type="button"], ' +
                   'input[type="submit"]')) {
            if (clicked.has(button) || !REFUSE.test(text(button)) ||
                !visible(button) || !inBanner(button)) {
              continue;
            }
            press(button);
            return;
          }
        }
      };
      // While the page builds its banner (a consent manager loads late):
      // on DOM changes, at most every 400 ms, for 20 s.
      const start = () => {
        const until = Date.now() + 20000;
        let pending = false;
        const observer = new MutationObserver(() => {
          if (done || Date.now() > until) {
            observer.disconnect();
            return;
          }
          if (!pending) {
            pending = true;
            setTimeout(() => {
              pending = false;
              look();
            }, 400);
          }
        });
        observer.observe(document.documentElement,
                         {childList: true, subtree: true});
        look();
        setTimeout(look, 1500);
      };
      if (document.readyState === 'loading') {
        document.addEventListener('DOMContentLoaded', start, {once: true});
      } else {
        start();
      }
    },
  };
  scriptlets['set'] = scriptlets['set-constant'];

  for (const [name, ...args] of calls) {
    try {
      const scriptlet = scriptlets[name];
      if (scriptlet) {
        scriptlet(...args);
      }
    } catch (e) {}
  }
});
