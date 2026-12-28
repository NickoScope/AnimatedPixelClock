/* The two languages of every page. A page is written in one; this shows it in the reader's: what stands in the page, what its script
   writes later, what the panel answers. The pairs come from src/web/lang/*.tsv. How it is used: tools/lang/lang.py, src/web/lang/README.md */
(function () {
  const PAIRS = `%PAIRS%`;
  const CYR = /[А-Яа-яЁё]/, LAT = /[A-Za-z]/, LETTER = /[A-Za-zА-Яа-яЁё]/;
  const root = document.documentElement, home = root.lang === 'ru' ? 'ru' : 'en';
  let want = null;
  try { want = localStorage.getItem('lang'); } catch (e) {}
  if (want !== 'ru' && want !== 'en') want = /^(ru|be|uk|kk)/i.test(navigator.language || '') ? 'ru' : 'en';
  const whole = new Map(), parts = new Map(), left = window.langLeft = new Set();
  const flat = s => s.replace(/\s+/g, ' ').trim();
  for (const l of PAIRS.split('\n')) {
    const t = l.indexOf('\t'); if (t < 0) continue;
    const a = l.slice(0, t), b = l.slice(t + 1), k = want === 'ru' ? a : b, v = want === 'ru' ? b : a;
    if (!whole.has(k)) whole.set(k, v);
    const h = k.slice(0, 3); (parts.get(h) || parts.set(h, []).get(h)).push(k);
  }
  for (const l of parts.values()) l.sort((a, b) => b.length - a.length);
  const foreign = want === 'ru' ? LAT : CYR;              // letters that still wait for a translation

  // A text put together by a script: its known pieces, the longest first, between whole words.
  // Names stand in the dictionary as their own pair. In a text already in the reader's language only an answer of several words is
  // exchanged, no single word: "PIN" is good Russian.
  const joined = (s, i) => /[-.]/.test(s[i] || '') && LETTER.test(s[i + 1] || '');
  function piecemeal(s, mixed) {
    let out = '', i = 0, done = 0, all = 0;
    while (i < s.length) {
      if (i === 0 || !LETTER.test(s[i - 1]) || !LETTER.test(s[i])) {
        const fits = k => s.startsWith(k, i) && (!LETTER.test(k[k.length - 1]) || !LETTER.test(s[i + k.length] || ' ')) &&
          (!mixed || WORDS.test(k)) && (whole.get(k) === k || !(joined(s, i + k.length) && LETTER.test(k[k.length - 1])));
        let k; for (let n = 3; n && !k; n--) k = (parts.get(s.slice(i, i + n)) || []).find(fits);
        if (k) { const v = whole.get(k); if (foreign.test(k)) { done += k.length; all += k.length; } out += v; i += k.length; continue; }
      }
      if (foreign.test(s[i])) all++;
      out += s[i++];
    }
    if (!done || done < all * .3) return null;
    return / [,.;:]/.test(s) ? out : out.replace(/ ([,.;:])/g, '$1');        // mostly somebody's own words: left as they are
  }
  const known = new Map(), WORDS = /[a-z] [a-z]/i;
  function tr(s) {
    if (typeof s !== 'string' || !foreign.test(s)) return s;
    const k = flat(s); let v = known.get(k);
    if (v === undefined) {
      v = whole.get(k);
      if (v === undefined) v = piecemeal(k, want === 'ru' ? CYR.test(k) : home === 'en' && !CYR.test(k));
      if (v == null) { v = k; if (want === 'en' || home === 'en') left.add(k); }
      if (known.size > 4000) known.clear();
      known.set(k, v);
    }
    if (v === k) return s;
    if (want === 'en') v = v.replace(/«/g, '“').replace(/»/g, '”');
    return s.match(/^\s*/)[0] + v + s.match(/\s*$/)[0];
  }
  window.T = tr; window.LANG = want;

  const HINTS = ['placeholder', 'title', 'aria-label', 'alt', 'data-tip', 'data-hint'];
  const OWN = 'script,style,textarea,pre,code,[data-own],[contenteditable]';      // somebody's words, or a machine's
  const mine = new WeakMap();                             // what was put there, so that it is not read back as new
  function text(n) {
    if (mine.get(n) === n.data || !foreign.test(n.data)) return;
    const p = n.parentElement; if (!p || p.closest(OWN)) return;
    if (p.tagName === 'OPTION' && !p.hasAttribute('value')) p.setAttribute('value', flat(p.textContent));      // its text was its value
    const v = tr(n.data); mine.set(n, v); if (v !== n.data) n.data = v;
  }
  function hints(e) {
    if (e.closest('[data-own]')) return;
    for (const h of HINTS) { const s = e.getAttribute(h); if (s) { const v = tr(s); if (v !== s) e.setAttribute(h, v); } }
  }
  function all(n) {
    if (n.nodeType === 3) return text(n);
    if (n.nodeType !== 1 || n.matches('script,style')) return;
    hints(n); for (const e of n.querySelectorAll(HINTS.map(h => '[' + h + ']').join())) hints(e);
    const w = document.createTreeWalker(n, 4); let t; while ((t = w.nextNode())) text(t);
  }
  new MutationObserver(l => {
    for (const m of l) {
      if (m.type === 'childList') m.addedNodes.forEach(all);
      else if (m.type === 'characterData') text(m.target);
      else hints(m.target);
    }
  }).observe(root, { subtree: true, childList: true, characterData: true, attributes: true, attributeFilter: HINTS });
  all(root); root.lang = want;
  for (const f of ['alert', 'confirm', 'prompt']) { const was = window[f].bind(window); window[f] = (s, ...a) => was(tr(String(s)), ...a); }
  // Dates and numbers in the reader's way: the pages ask for 'ru' or 'en'.
  const at = want === 'ru' ? 'ru' : 'en-GB';
  for (const f of ['toLocaleString', 'toLocaleDateString', 'toLocaleTimeString']) { const was = Date.prototype[f]; Date.prototype[f] = function (l, o) { return was.call(this, l === 'ru' || l === 'en' ? at : l, o); }; }
  const num = Number.prototype.toLocaleString; Number.prototype.toLocaleString = function (l, o) { return num.call(this, l === 'ru' || l === 'en' ? at : l, o); };

  // The switch: beside the pages' names, or in the portal's bar.
  function button() {
    if (document.getElementById('langBtn')) return;
    const bar = document.querySelector('.tb-right') || document.querySelector('nav[aria-label]') || document.body, b = document.createElement('button');
    b.id = 'langBtn'; b.type = 'button'; b.setAttribute('data-own', ''); b.textContent = want === 'ru' ? 'EN' : 'RU'; b.lang = want === 'ru' ? 'en' : 'ru';
    b.setAttribute('aria-label', want === 'ru' ? 'Switch to English' : 'Переключить на русский'); b.title = b.getAttribute('aria-label');
    b.style.cssText = 'font:600 13px/1 system-ui,sans-serif;letter-spacing:.04em;min-width:44px;min-height:34px;padding:0 10px;margin:auto 0 auto auto;border:1px solid currentColor;border-radius:9px;background:none;color:inherit;opacity:.85;cursor:pointer;flex:none';
    b.onclick = () => { try { localStorage.setItem('lang', want === 'ru' ? 'en' : 'ru'); } catch (e) {} location.reload(); };
    if (bar.tagName === 'NAV') b.style.cssText += ';position:sticky;right:0;opacity:1;background:#0d0920;color:#d9d3ee';      // the tabs scroll under it
    if (bar === document.body) b.style.cssText += ';position:fixed;right:10px;top:10px;z-index:99';
    bar.append(b);
  }
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', button); else button();
})();
