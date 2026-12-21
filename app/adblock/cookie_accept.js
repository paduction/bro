// "Accepter les cookies automatiquement" (Bro's cookie_consent.h): finds
// the cookie banners that leave no way to refuse (cookie walls: "Accepter et
// continuer" or a subscription), and clicks their "Accept" button when the
// user allowed it. Banners that can be refused are left alone: Bro's ad
// blocker refuses them (scriptlets.js, bro-cookies).
//
// Run by the browser in Chrome's internal world (the page's scripts don't
// see it) of the main frame and of consent managers' frames, as
// (function (mode) {...})('accept' | 'ask'). With 'ask', it only tells the
// browser that a wall shows; the browser asks the user and runs it again
// with 'accept' if they agree. It talks to the browser with console.debug()
// lines starting with "bro-consent:". Nothing here may throw into the page.
(function (mode) {
  'use strict';

  // Already watching this document: the new mode applies.
  if (self.broConsent) {
    self.broConsent.setMode(mode);
    return;
  }

  // Consent managers' own "accept all" buttons.
  const ACCEPT_KNOWN = [
    '#onetrust-accept-btn-handler',
    '#accept-recommended-btn-handler',
    '#didomi-notice-agree-button',
    '#unify-accept-finally',
    '#CybotCookiebotDialogBodyLevelButtonLevelOptinAllowAll',
    '#CybotCookiebotDialogBodyButtonAccept',
    '#axeptio_btn_acceptAll',
    '.fc-cta-consent',
    '.cky-btn-accept',
    '.cmplz-btn.cmplz-accept',
    '.iubenda-cs-accept-btn',
    '.osano-cm-acceptAll',
    '[data-testid="uc-accept-all-button"]',
    '#tarteaucitronPersonalize2',
    '.sp_choice_type_11',
    '.button__acceptAll',
    '.gdpr-lmd-button--main',
  ].join(',');
  // And their refuse buttons, as Bro's refusal knows them (scriptlets.js,
  // bro-cookies: keep in step): the banner will be refused.
  const REFUSE_KNOWN = [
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
  const HOSTS = ['#usercentrics-root', '#usercentrics-cmp-ui', '#cmpwrapper',
                 'efilli-layout-dynamic'];
  const ACCEPT = new RegExp(
      '^(tout accepter|accepter tout|tout autoriser|autoriser tout|' +
      'accepter|j\'accepte|j\'accepte tout|oui, j\'accepte|ok pour moi|' +
      'accept all|accept|allow all|allow|i accept|i agree|agree|' +
      'agree and close|got it|alle akzeptieren|akzeptieren|' +
      'alle zulassen|zustimmen|aceptar todo|aceptar|accetta tutto|' +
      'accetta|alles accepteren|accepteren|aceitar tudo|aceitar)' +
      '( (les |tous les |all |the )?cookies)?' +
      '( et (continuer|fermer)| and (continue|close))?$');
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
  const BUTTONS = 'button, [role="button"], a, input[type="button"], ' +
                  'input[type="submit"]';

  const text = (element) =>
      (element.innerText || element.value || '')
          .replace(/\s+/g, ' ').trim().toLowerCase()
          .replace(/[’`]/g, '\'')
          .replace(/[ .!:×✕→>]+$/, '').trim();
  // Cheap first look, without layout.
  const short = (element) => {
    const raw = element.textContent || element.value || '';
    return raw.length > 0 && raw.length < 80;
  };
  const visible = (element) => {
    if (!element.getClientRects().length) {
      return false;
    }
    const style = getComputedStyle(element);
    return style.visibility !== 'hidden' && style.opacity !== '0';
  };
  // Up through shadow roots and the page's own frames.
  const parentOf = (node) => {
    if (node.parentElement) {
      return node.parentElement;
    }
    const root = node.getRootNode && node.getRootNode();
    if (root && root.host) {
      return root.host;
    }
    try {
      return node.ownerDocument.defaultView.frameElement;
    } catch (e) {
      return null;
    }
  };

  // A consent manager's own frame (or a consent page) is the banner.
  const standalone = window.top !== window ||
      /^(consent|cmp|privacy|cookies?)\./.test(location.hostname);

  // The banner around `button`: its closest ancestor over the page (fixed,
  // sticky, a dialog) or the frame's body, if it is about cookies.
  const bannerOf = (button) => {
    let about = false;
    let banner = null;
    let node = button;
    for (let depth = 0; node && depth < 14; node = parentOf(node), depth++) {
      if (node.nodeType !== Node.ELEMENT_NODE) {
        break;  // (Elements of a frame are not this window's Elements.)
      }
      if (!about && ABOUT.test((node.id || '') + ' ' +
                               (node.className?.toString?.() || '') + ' ' +
                               (node.getAttribute('aria-label') || ''))) {
        about = true;
      }
      if (!banner) {
        const style = getComputedStyle(node);
        if (style.position === 'fixed' || style.position === 'sticky' ||
            node.getAttribute('role') === 'dialog' ||
            node.getAttribute('aria-modal') === 'true') {
          banner = node;
        }
      }
      if (!about && depth > 1 && node.innerText &&
          node.innerText.length < 5000 && ABOUT.test(node.innerText)) {
        about = true;
      }
      if (about && banner) {
        return banner;
      }
    }
    if (about && standalone) {
      return button.ownerDocument.body;
    }
    return null;
  };

  // Whether `banner` offers a refuse button (then Bro's ad blocker refuses).
  const refusable = (banner) => {
    // The page's own frame over it: what it shows.
    if (banner.tagName === 'IFRAME') {
      try {
        banner = banner.contentDocument;
      } catch (e) {}
      if (!banner) {
        return false;
      }
    }
    for (const button of banner.querySelectorAll(REFUSE_KNOWN)) {
      if (visible(button)) {
        return true;
      }
    }
    for (const button of banner.querySelectorAll(BUTTONS)) {
      if (short(button) && REFUSE.test(text(button)) && visible(button)) {
        return true;
      }
    }
    return false;
  };

  // Where banners are: the document, consent managers' shadow roots, and
  // the frames written by the page itself (about:blank, same origin).
  const roots = () => {
    const list = [document];
    for (const host of document.querySelectorAll(HOSTS.join(','))) {
      if (host.shadowRoot) {
        list.push(host.shadowRoot);
      }
    }
    for (const frame of document.querySelectorAll('iframe')) {
      try {
        const inner = frame.contentDocument;
        if (inner && inner.body && frame.getClientRects().length) {
          list.push(inner);
        }
      } catch (e) {}
    }
    return list;
  };

  // The "accept" button of a banner that cannot be refused, if one shows.
  const findWall = () => {
    for (const root of roots()) {
      // Bro's refusal doesn't look into the page's frames: a banner there
      // stays (Le Figaro's "Continuer sans accepter" there is a paywall).
      const inFrame = root.nodeType === Node.DOCUMENT_NODE && root !== document;
      const candidates = [...root.querySelectorAll(ACCEPT_KNOWN)];
      for (const button of root.querySelectorAll(BUTTONS)) {
        if (short(button) && ACCEPT.test(text(button))) {
          candidates.push(button);
        }
      }
      for (const button of candidates) {
        if (!visible(button)) {
          continue;
        }
        const banner = bannerOf(button);
        if (banner && (inFrame || !refusable(banner))) {
          return button;
        }
      }
    }
    return null;
  };

  const tell = (event) => {
    try {
      console.debug('bro-consent:' + JSON.stringify({event}));
    } catch (e) {}
  };

  let told = false;
  let accepted = 0;
  const look = () => {
    if (accepted >= 3) {
      return;  // A banner that comes back: left to the user.
    }
    const button = findWall();
    if (!button) {
      return;
    }
    if (mode === 'accept') {
      accepted++;
      button.click();
      tell('accepted');
    } else if (!told) {
      told = true;
      tell('wall');
    }
  };
  const safeLook = () => {
    try {
      look();
    } catch (e) {}
  };

  self.broConsent = {
    setMode: (newMode) => {
      mode = newMode;
      safeLook();
    },
  };

  // While the page builds its banner (a consent manager loads late, and a
  // wall can follow a refusal): on DOM changes, at most every 500 ms, and a
  // few times more (frames the observer doesn't see), for 30 s.
  const until = Date.now() + 30000;
  let pending = false;
  const observer = new MutationObserver(() => {
    if (Date.now() > until) {
      observer.disconnect();
      return;
    }
    if (!pending) {
      pending = true;
      setTimeout(() => {
        pending = false;
        safeLook();
      }, 500);
    }
  });
  try {
    observer.observe(document.documentElement,
                     {childList: true, subtree: true});
  } catch (e) {}
  for (const delay of [0, 1500, 3000, 6000, 10000, 16000, 24000]) {
    setTimeout(safeLook, delay);
  }
});
