// Die Welt, in der das JavaScript einer Webseite auf der Uhr läuft: Dokument, Ereignisse, Zeit, Netz.
// Kein Layout und keine Farben: Am Ende macht __page() aus dem Dokument einfaches HTML, das web.cpp in Absätze legt.
// Läuft im Browser-Task (webjs.cpp). Danach tools/make_webdom.py starten, das packt diese Datei in webdom.h.
(function (g, H) {        // der Wert dieses Skripts ist die Funktion, webjs.cpp ruft sie auf
'use strict';
const def = (o, k, v) => Object.defineProperty(o, k, { value: v, writable: true, configurable: true });
const get = (o, k, get, set) => Object.defineProperty(o, k, { get, set, configurable: true, enumerable: true });
const lower = s => String(s).toLowerCase();
const VOID = new Set('area base br col embed hr img input link meta source track wbr'.split(' '));
const RAW = new Set('script style noscript iframe'.split(' '));
const SVG = 'http://www.w3.org/2000/svg', HTML = 'http://www.w3.org/1999/xhtml';
let version = 0;                                  // zählt Änderungen am Dokument
let doc, observers = [], records = false;
const guard = f => { try { return f(); } catch (e) { report(e); } };
function report(e) {
    H.log(e && e.stack ? e + '\n' + e.stack : String(e));
    if (report.busy) return;
    report.busy = true;
    try { g.dispatchEvent(new g.ErrorEvent('error', { error: e, message: String(e && e.message || e), cancelable: true })); } catch (x) { } finally { report.busy = false; }
}

// ---------- Ereignisse ----------
class Event {
    constructor(type, o) {
        this.type = String(type); o = o || {};
        this.bubbles = !!o.bubbles; this.cancelable = !!o.cancelable; this.composed = !!o.composed;
        this.defaultPrevented = false; this.target = this.currentTarget = null; this.eventPhase = 0;
        this.timeStamp = g.performance.now(); this.isTrusted = false; this._stop = 0; this._path = [];
    }
    preventDefault() { if (this.cancelable) this.defaultPrevented = true; }
    stopPropagation() { this._stop |= 1; }
    stopImmediatePropagation() { this._stop |= 3; }
    composedPath() { return this._path.slice(); }
    initEvent(t, b, c) { this.type = t; this.bubbles = !!b; this.cancelable = !!c; }
    get srcElement() { return this.target; }
    get returnValue() { return !this.defaultPrevented; }
    set returnValue(v) { if (!v) this.preventDefault(); }
    get cancelBubble() { return !!(this._stop & 1); }
    set cancelBubble(v) { if (v) this._stop |= 1; }
}
Object.assign(Event, { NONE: 0, CAPTURING_PHASE: 1, AT_TARGET: 2, BUBBLING_PHASE: 3 });
const eventClass = (name, parent, fields) => {
    const c = { [name]: class extends parent { constructor(t, o) { super(t, o); for (const k in fields) this[k] = o && o[k] !== undefined ? o[k] : fields[k]; } } }[name];
    def(g, name, c);
    return c;
};
def(g, 'Event', Event);
const UIEvent = eventClass('UIEvent', Event, { detail: 0, view: null });
const mouse = { clientX: 0, clientY: 0, pageX: 0, pageY: 0, screenX: 0, screenY: 0, offsetX: 0, offsetY: 0, button: 0, buttons: 0, ctrlKey: false, shiftKey: false, altKey: false, metaKey: false, relatedTarget: null };
const MouseEvent = eventClass('MouseEvent', UIEvent, mouse);
MouseEvent.prototype.getModifierState = () => false;
const PointerEvent = eventClass('PointerEvent', MouseEvent, { pointerId: 1, pointerType: 'touch', isPrimary: true, width: 1, height: 1, pressure: 0 });
eventClass('WheelEvent', MouseEvent, { deltaX: 0, deltaY: 0 });
const KeyboardEvent = eventClass('KeyboardEvent', UIEvent, { key: '', code: '', keyCode: 0, which: 0, charCode: 0, repeat: false, isComposing: false, ctrlKey: false, shiftKey: false, altKey: false, metaKey: false });
KeyboardEvent.prototype.getModifierState = () => false;
const InputEvent = eventClass('InputEvent', UIEvent, { data: null, inputType: '', isComposing: false });
const FocusEvent = eventClass('FocusEvent', UIEvent, { relatedTarget: null });
eventClass('TouchEvent', UIEvent, { touches: [], targetTouches: [], changedTouches: [] });
eventClass('CompositionEvent', UIEvent, { data: '' });
eventClass('CustomEvent', Event, { detail: null }).prototype.initCustomEvent = function (t, b, c, d) { this.initEvent(t, b, c); this.detail = d; };
eventClass('ErrorEvent', Event, { message: '', error: null, filename: '', lineno: 0, colno: 0 });
eventClass('PromiseRejectionEvent', Event, { promise: null, reason: undefined });
eventClass('MessageEvent', Event, { data: null, origin: '', source: null, ports: [], lastEventId: '' });
eventClass('PopStateEvent', Event, { state: null });
eventClass('HashChangeEvent', Event, { oldURL: '', newURL: '' });
eventClass('ProgressEvent', Event, { lengthComputable: false, loaded: 0, total: 0 });
eventClass('SubmitEvent', Event, { submitter: null });
eventClass('StorageEvent', Event, { key: null, oldValue: null, newValue: null });
eventClass('PageTransitionEvent', Event, { persisted: false });
eventClass('TransitionEvent', Event, { propertyName: '' });
eventClass('AnimationEvent', Event, { animationName: '' });

class EventTarget {
    addEventListener(type, f, o) {
        if (!f) return;
        const capture = !!(o && (o === true || o.capture)), all = this._l || (def(this, '_l', Object.create(null)), this._l), list = all[type] || (all[type] = []);
        if (list.some(l => l.f === f && l.capture === capture)) return;
        const l = { f, capture, once: !!(o && o.once) };
        list.push(l);
        if (o && o.signal) { if (o.signal.aborted) list.pop(); else o.signal.addEventListener('abort', () => this.removeEventListener(type, f, o)); }
    }
    removeEventListener(type, f, o) {
        const list = this._l && this._l[type], capture = !!(o && (o === true || o.capture));
        if (list) this._l[type] = list.filter(l => l.f !== f || l.capture !== capture);
    }
    dispatchEvent(e) {
        const path = [];
        let shadowHost = null;
        for (let n = this; n; ) { path.push(n); n = n._parent ? n._parent() : null; }
        e.target = this; e._path = path; e._stop &= ~3;
        const old = g.event;
        g.event = e;
        const call = (n, phase) => {
            if (n.host && n._shadow === undefined && n instanceof ShadowRoot) shadowHost = n;
            e.currentTarget = n; e.eventPhase = n === this ? 2 : phase;
            const list = n._l && n._l[e.type];
            if (list) for (const l of list.slice()) {
                if (e._stop & 2) break;
                if (l.capture !== (phase === 1) ) continue;
                if (l.once) n.removeEventListener(e.type, l.f, l.capture);
                try { typeof l.f === 'function' ? l.f.call(n, e) : l.f.handleEvent && l.f.handleEvent(e); } catch (x) { report(x); }
            }
            if (phase !== 1 && !(e._stop & 2)) {
                const f = handler(n, e.type);
                if (f) try { if (f.call(n, e) === false) e.preventDefault(); } catch (x) { report(x); }
            }
        };
        for (let i = path.length - 1; i >= 0 && !(e._stop & 1); i--) call(path[i], 1);
        for (let i = 0; i < path.length && !(e._stop & 1); i++) {
            if (i && !e.bubbles) break;
            if (i && path[i - 1] instanceof ShadowRoot) { if (!e.composed) break; e.target = path[i]; }       // draussen sieht man nur den Träger
            call(path[i], 3);
        }
        e.currentTarget = null; e.eventPhase = 0; g.event = old;
        return !e.defaultPrevented;
    }
}
function handler(n, type) {                       // onclick als Eigenschaft oder Attribut
    if (n._on && type in n._on) return n._on[type];
    const code = n._a && attr(n, 'on' + type);
    if (!code) return null;
    let f = null;
    try { f = new Function('event', code); } catch (x) { report(x); }
    (n._on || (def(n, '_on', Object.create(null)), n._on))[type] = f;
    return f;
}
const ON = 'click dblclick mousedown mouseup mousemove mouseover mouseout mouseenter mouseleave pointerdown pointerup pointermove pointercancel touchstart touchend touchmove touchcancel keydown keyup keypress input change submit reset focus blur focusin focusout load error scroll resize wheel contextmenu select toggle invalid beforeinput paste copy cut drag dragstart dragend dragover drop animationend transitionend message popstate hashchange beforeunload unload pagehide pageshow online offline unhandledrejection abort readystatechange progress loadend loadstart timeout'.split(' ');
const handlers = proto => ON.forEach(t => get(proto, 'on' + t, function () { return handler(this, t); }, function (f) { (this._on || (def(this, '_on', Object.create(null)), this._on))[t] = typeof f === 'function' ? f : null; }));
def(g, 'EventTarget', EventTarget);

// ---------- Baum ----------
class NodeList extends Array { item(i) { return this[i] || null; } namedItem(n) { return this.find(e => e.id === n || e.name === n) || null; } static get [Symbol.species]() { return Array; } }
const list = a => { const l = new NodeList(); for (const x of a) l.push(x); return l; };
const attr = (e, k) => { const a = e._a; for (let i = 0; i < a.length; i += 2) if (a[i] === k) return a[i + 1]; return null; };
class Node extends EventTarget {
    constructor() { super(); this._p = this._f = this._z = this._n = this._b = null; }      // Eltern, erstes, letztes, nächstes, voriges
    _parent() { return this._p; }
    get parentNode() { return this._p; }
    get parentElement() { return this._p && this._p.nodeType === 1 ? this._p : null; }
    get firstChild() { return this._f; }
    get lastChild() { return this._z; }
    get nextSibling() { return this._n; }
    get previousSibling() { return this._b; }
    get childNodes() { const l = new NodeList(); for (let c = this._f; c; c = c._n) l.push(c); return l; }
    hasChildNodes() { return !!this._f; }
    get ownerDocument() { return this === doc ? null : doc; }
    get baseURI() { return doc.baseURI; }
    get isConnected() { let n = this; for (;;) { if (n === doc) return true; if (n._p) n = n._p; else if (n instanceof ShadowRoot) n = n.host; else return false; } }
    getRootNode(o) { let n = this; for (;;) { if (n._p) n = n._p; else if (o && o.composed && n instanceof ShadowRoot) n = n.host; else return n; } }
    get nodeValue() { return null; }
    set nodeValue(v) { }
    contains(n) { for (; n; n = n._p) if (n === this) return true; return false; }
    compareDocumentPosition(o) {
        if (o === this) return 0;
        const up = n => { const r = []; for (; n; n = n._p) r.unshift(n); return r; }, a = up(this), b = up(o);
        if (a[0] !== b[0]) return 37;
        let i = 0;
        while (a[i] && a[i] === b[i]) i++;
        if (!a[i]) return 20;
        if (!b[i]) return 10;
        for (let n = a[i]; n; n = n._n) if (n === b[i]) return 4;
        return 2;
    }
    isSameNode(n) { return n === this; }
    isEqualNode(n) { return !!n && (n === this || (n.nodeType === this.nodeType && (n.outerHTML || n.data) === (this.outerHTML || this.data))); }
    insertBefore(n, before) {
        if (!(n instanceof Node)) throw new TypeError('kein Node');
        if (before === n) before = n._n;
        if (before && before._p !== this) throw new g.DOMException('The node before which the new node is to be inserted is not a child of this node.', 'NotFoundError');
        if (n.contains(this)) throw new g.DOMException('The new child element contains the parent.', 'HierarchyRequestError');
        const all = n.nodeType === 11 ? Array.from(n.childNodes) : [n];
        for (const c of all) {
            if (c._p) detach(c);
            link(this, c, before || null);
        }
        if (all.length) { version++; note({ type: 'childList', target: this, addedNodes: list(all), removedNodes: list([]), previousSibling: all[0]._b, nextSibling: before || null }); if (this.isConnected) for (const c of all) entered(c); if (this._changed) this._changed(); }
        return n;
    }
    appendChild(n) { return this.insertBefore(n, null); }
    removeChild(n) {
        if (!n || n._p !== this) throw new g.DOMException('The node to be removed is not a child of this node.', 'NotFoundError');
        detach(n);
        return n;
    }
    replaceChild(n, old) { const next = old._n === n ? n._n : old._n; this.removeChild(old); this.insertBefore(n, next); return old; }
    normalize() { for (let c = this._f; c; ) { const next = c._n; if (c.nodeType === 3) { if (!c.data) this.removeChild(c); else if (next && next.nodeType === 3) { c.data += next.data; this.removeChild(next); continue; } } else c.normalize(); c = next; } }
    cloneNode(deep) {
        const c = this._copy();
        if (deep) for (let n = this._f; n; n = n._n) link(c, n.cloneNode(true), null);
        return c;
    }
    get textContent() { let s = ''; for (let c = this._f; c; c = c._n) if (c.nodeType !== 8) s += c.textContent; return s; }
    set textContent(v) { empty(this); if (v !== null && v !== undefined && v !== '') this.appendChild(new Text(v)); }
}
[['ELEMENT_NODE', 1], ['ATTRIBUTE_NODE', 2], ['TEXT_NODE', 3], ['COMMENT_NODE', 8], ['DOCUMENT_NODE', 9], ['DOCUMENT_TYPE_NODE', 10], ['DOCUMENT_FRAGMENT_NODE', 11], ['DOCUMENT_POSITION_DISCONNECTED', 1], ['DOCUMENT_POSITION_PRECEDING', 2],
 ['DOCUMENT_POSITION_FOLLOWING', 4], ['DOCUMENT_POSITION_CONTAINS', 8], ['DOCUMENT_POSITION_CONTAINED_BY', 16]].forEach(([k, v]) => { def(Node, k, v); def(Node.prototype, k, v); });
function link(p, c, before) {
    c._p = p; c._n = before; c._b = before ? before._b : p._z;
    if (c._b) c._b._n = c; else p._f = c;
    if (before) before._b = c; else p._z = c;
}
function detach(c) {
    const p = c._p, was = (customs || records) && c.isConnected, next = c._n, prev = c._b;
    if (prev) prev._n = next; else p._f = next;
    if (next) next._b = prev; else p._z = prev;
    c._p = c._n = c._b = null;
    version++;
    note({ type: 'childList', target: p, addedNodes: list([]), removedNodes: list([c]), previousSibling: prev, nextSibling: next });
    if (was && customs) each(c, e => { if (e._ce && e.disconnectedCallback) guard(() => e.disconnectedCallback()); });
    if (p._changed) p._changed();
}
function empty(p) {
    if (!p._f) return;
    const old = p.childNodes;
    if (customs) { for (const c of old) detach(c); return; }
    for (const c of old) c._p = c._n = c._b = null;
    p._f = p._z = null;
    version++;
    note({ type: 'childList', target: p, addedNodes: list([]), removedNodes: old, previousSibling: null, nextSibling: null });
}
function each(n, f) {                             // alle Elemente ab n, auch in Schattenbäumen
    if (n.nodeType === 1) { f(n); if (n._shadow) each(n._shadow, f); }
    for (let c = n._f; c; ) { const next = c._n; if (c.nodeType === 1) each(c, f); c = next; }
}
let customs = 0;
function entered(n) {                             // frisch im Dokument: Skripte starten, eigene Elemente wecken
    if (n.nodeType !== 1 && n.nodeType !== 11) return;
    each(n, e => {
        if (e._tag === 'script') startScript(e);
        else if (customs && e._tag.includes('-')) { upgrade(e); if (e._ce && e.connectedCallback) guard(() => e.connectedCallback()); }
        else if (e._tag === 'link' || e._tag === 'img') { if (e._l && e._l.load || e._on && e._on.load) setTimeout(() => e.dispatchEvent(new Event('load')), 0); }
    });
}
function note(r) {                                // für MutationObserver
    if (!records) return;
    for (const o of observers) {
        for (const w of o._w) {
            if (r.target !== w.node && !(w.o.subtree && w.node.contains(r.target))) continue;
            if (r.type === 'childList' ? !w.o.childList : r.type === 'attributes' ? !(w.o.attributes || (w.o.attributes === undefined && (w.o.attributeFilter || w.o.attributeOldValue))) || (w.o.attributeFilter && !w.o.attributeFilter.includes(r.attributeName))
                : !(w.o.characterData || w.o.characterDataOldValue)) continue;
            o._r.push(r);
            if (!o._soon) { o._soon = true; queueMicrotask(() => { o._soon = false; const all = o.takeRecords(); if (all.length) guard(() => o._f.call(o, all, o)); }); }
            break;
        }
    }
}
class MutationObserver {
    constructor(f) { this._f = f; this._w = []; this._r = []; this._soon = false; }
    observe(node, o) { this._w = this._w.filter(w => w.node !== node); this._w.push({ node, o: o || {} }); if (!observers.includes(this)) observers.push(this); records = true; }
    disconnect() { this._w = []; this._r = []; observers = observers.filter(o => o !== this); records = !!observers.length; }
    takeRecords() { const r = this._r; this._r = []; return r; }
}
class CharacterData extends Node {
    constructor(v) { super(); this._d = v === undefined ? '' : String(v); }
    get data() { return this._d; }
    set data(v) { v = v === null ? '' : String(v); const old = this._d; if (old === v) return; this._d = v; version++; note({ type: 'characterData', target: this, oldValue: old, addedNodes: [], removedNodes: [] }); }
    get nodeValue() { return this._d; }
    set nodeValue(v) { this.data = v; }
    get textContent() { return this._d; }
    set textContent(v) { this.data = v; }
    get length() { return this._d.length; }
    appendData(s) { this.data += s; }
    insertData(i, s) { this.data = this._d.slice(0, i) + s + this._d.slice(i); }
    deleteData(i, n) { this.data = this._d.slice(0, i) + this._d.slice(i + n); }
    replaceData(i, n, s) { this.data = this._d.slice(0, i) + s + this._d.slice(i + n); }
    substringData(i, n) { return this._d.substr(i, n); }
    _copy() { return new this.constructor(this._d); }
}
class Text extends CharacterData {
    get wholeText() { return this._d; }
    splitText(i) { const t = new Text(this._d.slice(i)); this.data = this._d.slice(0, i); if (this._p) this._p.insertBefore(t, this._n); return t; }
}
class Comment extends CharacterData { }
def(Text.prototype, 'nodeType', 3); def(Text.prototype, 'nodeName', '#text');
def(Comment.prototype, 'nodeType', 8); def(Comment.prototype, 'nodeName', '#comment');

const ParentNode = C => class extends C {
    get children() { const l = new NodeList(); for (let c = this._f; c; c = c._n) if (c.nodeType === 1) l.push(c); return l; }
    get childElementCount() { return this.children.length; }
    get firstElementChild() { let c = this._f; while (c && c.nodeType !== 1) c = c._n; return c; }
    get lastElementChild() { let c = this._z; while (c && c.nodeType !== 1) c = c._b; return c; }
    querySelector(s) { return select(this, s, true)[0] || null; }
    querySelectorAll(s) { return select(this, s, false); }
    getElementsByTagName(t) { t = lower(t); const l = new NodeList(); walk(this, e => { if (t === '*' || e._tag === t) l.push(e); }); return l; }
    getElementsByTagNameNS(ns, t) { return this.getElementsByTagName(t); }
    getElementsByClassName(c) { return select(this, String(c).trim().split(/\s+/).map(x => '.' + g.CSS.escape(x)).join(''), false); }
    append(...a) { for (const x of a) this.appendChild(x instanceof Node ? x : new Text(x)); }
    prepend(...a) { const f = this._f; for (const x of a) this.insertBefore(x instanceof Node ? x : new Text(x), f); }
    replaceChildren(...a) { empty(this); this.append(...a); }
};
const ChildNode = {
    remove() { if (this._p) this._p.removeChild(this); },
    before(...a) { for (const x of a) this._p && this._p.insertBefore(x instanceof Node ? x : new Text(x), this); },
    after(...a) { const n = this._n, p = this._p; if (p) for (const x of a) p.insertBefore(x instanceof Node ? x : new Text(x), n && n._p === p ? n : null); },
    replaceWith(...a) { const p = this._p, n = this._n; if (!p) return; p.removeChild(this); for (const x of a) p.insertBefore(x instanceof Node ? x : new Text(x), n); }
};
for (const k in ChildNode) def(CharacterData.prototype, k, ChildNode[k]);
function walk(n, f) { for (let c = n._f; c; c = c._n) if (c.nodeType === 1) { if (f(c) === true) return true; if (walk(c, f)) return true; } return false; }
class DocumentFragment extends ParentNode(Node) { _copy() { return new DocumentFragment(); } getElementById(id) { return byId(this, id); } }
def(DocumentFragment.prototype, 'nodeType', 11); def(DocumentFragment.prototype, 'nodeName', '#document-fragment');
class ShadowRoot extends DocumentFragment {
    constructor(host, mode) { super(); this.host = host; this.mode = mode; }
    _parent() { return this.host; }
    get innerHTML() { return inner(this); }
    set innerHTML(s) { empty(this); fill(this, s); }
    get activeElement() { return null; }
    get adoptedStyleSheets() { return this._s || []; }
    set adoptedStyleSheets(v) { def(this, '_s', v); }
}
const byId = (n, id) => { let r = null; id = String(id); walk(n, e => { if (attr(e, 'id') === id) { r = e; return true; } }); return r; };

// ---------- Auswahl wie in CSS ----------
const selectors = new Map();
function compile(text) {
    let c = selectors.get(text);
    if (c) return c;
    let i = 0;
    const s = String(text), bad = () => { throw new g.DOMException("'" + s + "' is not a valid selector.", 'SyntaxError'); };
    const name = () => { let r = ''; for (; i < s.length; i++) { const ch = s[i]; if (ch === '\\') { const m = /^\\([0-9a-f]{1,6})\s?/i.exec(s.slice(i, i + 9)); if (m) { r += String.fromCodePoint(parseInt(m[1], 16)); i += m[0].length - 1; } else r += s[++i]; } else if (/[\w\-\u0080-\uffff]/.test(ch)) r += ch; else break; } if (!r) bad(); return r; };
    const space = () => { const from = i; while (/\s/.test(s[i])) i++; return i > from; };
    const inside = () => { let depth = 1, from = i; for (; i < s.length; i++) { if (s[i] === '(') depth++; else if (s[i] === ')' && !--depth) return s.slice(from, i++).trim(); } bad(); };
    const nth = a => { a = a.toLowerCase().replace(/\s+/g, '').replace(/of.*/, ''); if (a === 'odd') return [2, 1]; if (a === 'even') return [2, 0]; const m = /^(?:([+-]?\d*)n)?([+-]?\d+)?$/.exec(a); if (!m) bad(); return [m[1] === undefined ? 0 : m[1] === '' || m[1] === '+' ? 1 : m[1] === '-' ? -1 : +m[1], +(m[2] || 0)]; };
    const position = (e, back, same) => { let k = 1; for (let n = back ? e._n : e._b; n; n = back ? n._n : n._b) if (n.nodeType === 1 && (!same || n._tag === e._tag)) k++; return k; };
    const isNth = ([a, b], k) => a ? (k - b) / a >= 0 && (k - b) % a === 0 : k === b;
    let weight;
    const simple = () => {
        const ch = s[i];
        if (ch === '*') { i++; return () => true; }
        if (ch === '#') { i++; weight += 10000; const v = name(); return e => attr(e, 'id') === v; }
        if (ch === '.') { i++; weight += 100; const v = name(); return e => { const c = attr(e, 'class'); return c !== null && c.includes(v) && c.split(/\s+/).includes(v); }; }
        if (ch === '[') {
            i++; weight += 100; space();
            let k = name(); if (s[i] === '|' && s[i + 1] !== '=') { i++; k = name(); } k = k.toLowerCase(); space();
            if (s[i] === ']') { i++; return e => attr(e, k) !== null; }
            let op = '='; if (s[i] !== '=') op = s[i++]; if (s[i++] !== '=') bad(); space();
            let v = ''; if (s[i] === '"' || s[i] === "'") { const q = s[i++]; while (i < s.length && s[i] !== q) { if (s[i] === '\\') i++; v += s[i++]; } i++; } else v = name();
            space(); let fold = false; if (/[is]/i.test(s[i])) { fold = /i/i.test(s[i]); i++; space(); } if (s[i++] !== ']') bad();
            if (fold) v = v.toLowerCase();
            return e => { let x = attr(e, k); if (x === null) return false; if (fold) x = x.toLowerCase();
                return op === '=' ? x === v : op === '~' ? x.split(/\s+/).includes(v) : op === '|' ? x === v || x.startsWith(v + '-') : !v ? false : op === '^' ? x.startsWith(v) : op === '$' ? x.endsWith(v) : op === '*' ? x.includes(v) : false; };
        }
        if (ch === ':') {
            i++; if (s[i] === ':') { i++; name(); if (s[i] === '(') { i++; inside(); } return () => false; }
            const n = name().toLowerCase(); let a = null; if (s[i] === '(') { i++; a = inside(); }
            if (n !== 'where') weight += 100;
            switch (n) {
            case 'not': { const c = compile(a); return e => !c.match(e); }
            case 'is': case 'where': case 'matches': case '-webkit-any': { const c = compile(a); return (e, r) => c.match(e, r); }
            case 'has': { const direct = a[0] === '>', c = compile(direct ? a.slice(1) : a); return e => { let r = false; walk(e, x => (r = (!direct || x._p === e) && c.match(x)) === true); return r; }; }
            case 'first-child': return e => position(e) === 1;
            case 'last-child': return e => position(e, true) === 1;
            case 'only-child': return e => position(e) === 1 && position(e, true) === 1;
            case 'first-of-type': return e => position(e, false, true) === 1;
            case 'last-of-type': return e => position(e, true, true) === 1;
            case 'nth-child': { const p = nth(a); return e => isNth(p, position(e)); }
            case 'nth-last-child': { const p = nth(a); return e => isNth(p, position(e, true)); }
            case 'nth-of-type': { const p = nth(a); return e => isNth(p, position(e, false, true)); }
            case 'empty': return e => !e._f;
            case 'root': return e => e === doc.documentElement;
            case 'scope': return (e, r) => e === (r === doc ? doc.documentElement : r);
            case 'checked': return e => e._tag === 'option' ? e.selected : !!e.checked;
            case 'disabled': return e => attr(e, 'disabled') !== null;
            case 'enabled': return e => /^(input|button|select|textarea)$/.test(e._tag) && attr(e, 'disabled') === null;
            case 'required': return e => attr(e, 'required') !== null;
            case 'link': case 'any-link': return e => e._tag === 'a' && attr(e, 'href') !== null;
            case 'host': return e => !!e._shadow;
            case 'defined': return e => !e._tag.includes('-') || !!e._ce;
            case 'focus': case 'focus-within': return e => e === doc.activeElement;
            case 'lang': case 'dir': case 'visited': case 'target': case 'hover': case 'active': case 'focus-visible': case 'invalid': case 'valid': case 'open': case 'autofill': case '-webkit-autofill': case 'placeholder-shown': case 'fullscreen': case 'modal': case 'popover-open': case 'indeterminate': case 'read-only': case 'read-write': case 'optional': return () => false;
            }
            bad();
        }
        weight++; let t = name(); if (s[i] === '|') { i++; t = name(); } t = t.toLowerCase();
        return e => e._tag === t;
    };
    const groups = [];
    space();
    for (;;) {
        weight = 0;
        const chain = [];
        let how = ' ';
        if (/[>+~]/.test(s[i])) { how = s[i++]; space(); chain.push({ how: '', all: [(e, r) => e === r] }); }
        for (;;) {
            const all = [];
            while (i < s.length && !/[\s>+~,)]/.test(s[i])) all.push(simple());
            if (!all.length) bad();
            chain.push({ how: chain.length ? how : '', all });
            const gap = space();
            if (i >= s.length || s[i] === ',') break;
            if (/[>+~]/.test(s[i])) { how = s[i++]; space(); } else if (gap) how = ' '; else bad();
        }
        groups.push({ chain, weight });
        if (s[i] !== ',') break;
        i++; space();
    }
    if (i < s.length) bad();
    const fits = (chain, k, e, r) => {
        for (const f of chain[k].all) if (!f(e, r)) return false;
        const how = chain[k].how;
        if (!how) return true;
        k--;
        if (how === ' ') { for (let p = e._p; p && p.nodeType === 1; p = p._p) if (fits(chain, k, p, r)) return true; return false; }
        if (how === '>') return !!e._p && e._p.nodeType === 1 && fits(chain, k, e._p, r);
        for (let p = e._b; p; p = p._b) if (p.nodeType === 1) { if (fits(chain, k, p, r)) return true; if (how === '+') return false; }
        return false;
    };
    c = { groups, fits, match: (e, r) => groups.some(x => fits(x.chain, x.chain.length - 1, e, r)) };
    if (selectors.size > 500) selectors.clear();
    selectors.set(text, c);
    return c;
}
function select(n, s, one) {
    const l = new NodeList(), m = /^#([\w-]+)$/.exec(s);
    if (m) { if (one) { const e = byId(n, m[1]); if (e) l.push(e); return l; } }
    const c = compile(s);
    walk(n, e => { if (c.match(e, n)) { l.push(e); return one; } });
    return l;
}

// ---------- HTML lesen und schreiben ----------
const escape = s => String(s).replace(/[&<>\u00a0]/g, c => c === '&' ? '&amp;' : c === '<' ? '&lt;' : c === '>' ? '&gt;' : '&nbsp;');
const quote = s => String(s).replace(/[&"\u00a0]/g, c => c === '&' ? '&amp;' : c === '"' ? '&quot;' : '&nbsp;');
function outer(n) {
    if (n.nodeType === 3) return n._p && RAW.has(n._p._tag) ? n._d : escape(n._d);
    if (n.nodeType === 8) return '<!--' + n._d + '-->';
    if (n.nodeType === 10) return '<!DOCTYPE html>';
    let s = '<' + n._tag;
    for (let i = 0; i < n._a.length; i += 2) s += ' ' + n._a[i] + '="' + quote(n._a[i + 1]) + '"';
    return VOID.has(n._tag) ? s + '>' : s + '>' + inner(n) + '</' + n._tag + '>';
}
function inner(n) { let s = ''; for (let c = (n._content || n)._f; c; c = c._n) s += outer(c); return s; }
const BLOCK = new Set('address article aside blockquote details dialog dd div dl dt fieldset figcaption figure footer form h1 h2 h3 h4 h5 h6 header hr li main menu nav ol p pre section table ul'.split(' '));
const CLOSES = { li: ['li', 'ul ol menu'], dt: ['dt dd', 'dl'], dd: ['dt dd', 'dl'], option: ['option', 'select'], optgroup: ['option optgroup', 'select'], tr: ['tr td th', 'table'], td: ['td th', 'tr table'], th: ['td th', 'tr table'],
    tbody: ['thead tbody tfoot tr td th', 'table'], thead: ['tbody thead tr td th', 'table'], tfoot: ['tbody thead tr td th', 'table'] };
for (const k in CLOSES) CLOSES[k] = CLOSES[k].map(x => new Set(x.split(' ')));
const HEAD = new Set('title meta link script style base noscript template'.split(' '));
function build(root, tokens, whole) {             // tokens: Art, Name oder Text, Attribute
    let at = root._content || root, head = null, body = null;
    const top = at, stack = [];
    if (whole) { const h = make('html'); link(root, h, null); link(h, head = make('head'), null); link(h, body = make('body'), null); at = head; }
    const toBody = () => { if (whole && at === head) at = body; };
    const closeUpTo = (names, stop) => { for (let n = at, hit = null; n && n !== top && n !== body && n !== head; n = n._p || (stack.length && stack[stack.length - 1].in === n ? null : null)) { if (stop.has(n._tag)) break; if (names.has(n._tag)) hit = n; if (hit === n) { at = n._p; } } };
    for (let i = 0; i < tokens.length; i += 3) {
        const kind = tokens[i], name = tokens[i + 1], a = tokens[i + 2];
        if (kind === 0) {                         // Text
            if (whole && at === head) { if (!name.trim()) continue; toBody(); }
            if (at._z && at._z.nodeType === 3) at._z._d += name; else link(at, new Text(name), null);
        } else if (kind === 1 || kind === 2) {    // Anfang; 2 = schliesst sich selbst
            if (whole && (name === 'html' || name === 'head' || name === 'body')) {
                const e = name === 'html' ? root._z : name === 'head' ? head : body;
                for (let k = 0; k < a.length; k += 2) if (attr(e, a[k]) === null) e._a.push(a[k], a[k + 1]);
                if (name === 'body' && at === head) at = body;
                continue;
            }
            if (whole && at === head && !HEAD.has(name)) toBody();
            if (BLOCK.has(name)) { for (let n = at; n && n !== top && n !== body; n = n._p) { if (n._tag === 'p') { at = n._p; break; } if (n._tag === 'button' || n._tag === 'td' || BLOCK.has(n._tag)) break; } }
            const c = CLOSES[name];
            if (c) closeUpTo(c[0], c[1]);
            const e = make(name, a, at._svg && name !== 'foreignobject' ? 1 : name === 'svg' ? 1 : 0);
            e._parsed = true;
            link(at, e, null);
            if (VOID.has(name) || (kind === 2 && e._svg)) continue;
            if (e._content) { stack.push({ e, at }); at = e._content; continue; }
            at = e;
        } else if (kind === 3) {                  // Ende
            if (name === 'head') { if (whole && at === head) at = body; continue; }
            if (name === 'body' || name === 'html') continue;
            if (name === 'template' && stack.length) { const s = stack.pop(); at = s.at; continue; }
            if (name === 'p') { let n = at; while (n && n !== top && n !== body && n._tag !== 'p' && !BLOCK.has(n._tag)) n = n._p; if (!n || n._tag !== 'p') { link(at, make('p'), null); continue; } }
            for (let n = at; n && n !== top && n !== body && n !== head; n = n._p) if (n._tag === name) { at = n._p; break; }
        } else link(at, new Comment(name), null);
    }
}
function fill(p, s) {
    const f = new DocumentFragment();
    build(f, H.tokens(String(s)), false);
    each(f, e => { if (e._tag === 'script') e._started = true; });        // so eingesetzte Skripte laufen auch im echten Browser nicht
    if (f._f) (p._content || p).appendChild(f);
}

// ---------- Elemente ----------
const camel = s => s.replace(/-([a-z])/g, (m, c) => c.toUpperCase()), dash = s => s.replace(/[A-Z]/g, c => '-' + c.toLowerCase());
const parseStyle = s => { const o = Object.create(null); if (s) for (const d of s.split(/;(?![^(]*\))/)) { const i = d.indexOf(':'); if (i > 0) o[d.slice(0, i).trim().replace(/^(?!--).*/, lower)] = d.slice(i + 1).trim(); } return o; };
class CSSStyleDeclaration { }
function styleOf(e) {
    if (e._style) return e._style;
    const read = () => parseStyle(attr(e, 'style'));
    const write = o => { let s = ''; for (const k in o) s += (s ? ' ' : '') + k + ': ' + o[k] + ';'; setAttr(e, 'style', s); };
    const set = (k, v) => { const o = read(); if (v === null || v === undefined || v === '') delete o[k]; else o[k] = String(v); write(o); };
    const own = {
        setProperty: (k, v, p) => set(k, v ? v + (p ? ' !' + p : '') : ''), removeProperty: k => { const o = read(), v = o[k] || ''; if (k in o) { delete o[k]; write(o); } return v; },
        getPropertyValue: k => (read()[k] || '').replace(/\s*!important$/, ''), getPropertyPriority: k => /!important$/.test(read()[k] || '') ? 'important' : '', item: i => Object.keys(read())[i] || ''
    };
    const p = new Proxy(new CSSStyleDeclaration(), {
        get: (t, k) => typeof k !== 'string' ? t[k] : k in own ? own[k] : k === 'cssText' ? attr(e, 'style') || '' : k === 'length' ? Object.keys(read()).length : k === 'constructor' ? CSSStyleDeclaration : read()[k === 'cssFloat' ? 'float' : k.startsWith('--') ? k : dash(k).replace(/^(webkit|moz|ms)-/, '-$1-')] || '',
        set: (t, k, v) => { if (k === 'cssText') setAttr(e, 'style', String(v)); else set(k === 'cssFloat' ? 'float' : k.startsWith('--') ? k : dash(k).replace(/^(webkit|moz|ms)-/, '-$1-'), v); return true; },
        has: (t, k) => typeof k === 'string' && !/^(webkit|moz|ms|o)[A-Z]/i.test(k)
    });
    def(e, '_style', p);
    return p;
}
class DOMTokenList {
    constructor(e, k) { def(this, '_e', e); def(this, '_k', k); }
    _all() { return (attr(this._e, this._k) || '').split(/\s+/).filter(Boolean); }
    _put(a) { this._e.setAttribute(this._k, a.join(' ')); }
    contains(c) { return this._all().includes(c); }
    add(...c) { const a = this._all(), n = a.length; for (const x of c) if (!a.includes(String(x))) a.push(String(x)); if (a.length !== n) this._put(a); }
    remove(...c) { const a = this._all(), b = a.filter(x => !c.includes(x)); if (a.length !== b.length) this._put(b); }
    toggle(c, on) { const has = this.contains(c); if (on === undefined ? has : !on) { if (has) this.remove(c); return false; } if (!has) this.add(c); return true; }
    replace(a, b) { const l = this._all(), i = l.indexOf(a); if (i < 0) return false; l[i] = b; this._put(l); return true; }
    supports() { return false; }
    item(i) { return this._all()[i] || null; }
    forEach(f) { this._all().forEach(f); }
    [Symbol.iterator]() { return this._all()[Symbol.iterator](); }
    get length() { return this._all().length; }
    get value() { return attr(this._e, this._k) || ''; }
    set value(v) { this._e.setAttribute(this._k, v); }
    toString() { return this.value; }
}
class Attr { constructor(e, name, value) { this.ownerElement = e; this.name = this.localName = this.nodeName = name; this._v = value; this.specified = true; this.namespaceURI = null; } get value() { return this.ownerElement ? attr(this.ownerElement, this.name) || '' : this._v; } set value(v) { this._v = v; if (this.ownerElement) this.ownerElement.setAttribute(this.name, v); } }
def(Attr.prototype, 'nodeType', 2);
// Elemente mit id sind auch globale Variablen: <p id=ausgabe> gibt es als ausgabe
const names = Object.create(EventTarget.prototype, { constructor: { value: EventTarget } });
function named(id) { if (!(id in g) && /^[\w$-]+$/.test(id)) get(names, id, () => byId(doc, id) || undefined, v => { Object.defineProperty(g, id, { value: v, writable: true, configurable: true, enumerable: true }); }); }
// Felder eines Formulars gibt es auch als formular.name
function fieldNamed(id) { const P = TAGS.form.prototype; if (!(id in P)) get(P, id, function () { return this.elements.find(e => attr(e, 'name') === id || attr(e, 'id') === id); }, function (v) { Object.defineProperty(this, id, { value: v, writable: true, configurable: true, enumerable: true }); }); }
const FIELD = /^(input|select|textarea|button)$/;
function setAttr(e, k, v) {
    if (k === 'id' && v) named(v);
    if ((k === 'id' || k === 'name') && v && FIELD.test(e._tag)) fieldNamed(v);
    const a = e._a;
    let i = 0;
    while (i < a.length && a[i] !== k) i += 2;
    const old = i < a.length ? a[i + 1] : null;
    if (old === v && !records && !e._ce) return;
    if (i < a.length) a[i + 1] = v; else a.push(k, v);
    if (old !== v) version++;
    changed(e, k, old, v);
}
function changed(e, k, old, v) {
    if (k[0] === 'o' && k[1] === 'n' && e._on) delete e._on[k.slice(2)];
    note({ type: 'attributes', target: e, attributeName: k, attributeNamespace: null, oldValue: old, addedNodes: [], removedNodes: [] });
    if (e._ce && e.attributeChangedCallback) { const w = e.constructor._watch; if (w && w.includes(k)) guard(() => e.attributeChangedCallback(k, old, v, null)); }
}
const RECT = e => { const on = e.isConnected; return { x: 0, y: 0, left: 0, top: 0, right: on ? 358 : 0, bottom: on ? 24 : 0, width: on ? 358 : 0, height: on ? 24 : 0, toJSON() { return this; } }; };
let making = null;
class Element extends ParentNode(Node) {
    constructor() {
        super();
        if (making) { this._tag = making; this._a = []; making = null; }
        else { const t = registry.names.get(new.target); if (!t) throw new TypeError('Illegal constructor'); this._tag = t; this._a = []; def(this, '_ce', true); }
    }
    get tagName() { return this._svg ? this._tag : this._tag.toUpperCase(); }
    get nodeName() { return this.tagName; }
    get localName() { return this._tag; }
    get namespaceURI() { return this._svg ? SVG : HTML; }
    get prefix() { return null; }
    getAttribute(k) { return attr(this, lower(k)); }
    getAttributeNS(ns, k) { return attr(this, lower(k)); }
    setAttribute(k, v) { setAttr(this, lower(k), String(v)); }
    setAttributeNS(ns, k, v) { this.setAttribute(k, v); }
    hasAttribute(k) { return attr(this, lower(k)) !== null; }
    hasAttributeNS(ns, k) { return this.hasAttribute(k); }
    hasAttributes() { return !!this._a.length; }
    removeAttribute(k) { k = lower(k); const a = this._a; for (let i = 0; i < a.length; i += 2) if (a[i] === k) { const old = a[i + 1]; a.splice(i, 2); version++; changed(this, k, old, null); return; } }
    removeAttributeNS(ns, k) { this.removeAttribute(k); }
    toggleAttribute(k, on) { const has = this.hasAttribute(k); if (on === undefined ? !has : on) { if (!has) this.setAttribute(k, ''); return true; } this.removeAttribute(k); return false; }
    getAttributeNames() { return this._a.filter((x, i) => !(i & 1)); }
    getAttributeNode(k) { k = lower(k); return attr(this, k) === null ? null : new Attr(this, k); }
    setAttributeNode(n) { this.setAttribute(n.name, n._v !== undefined ? n._v : n.value); n.ownerElement = this; return null; }
    removeAttributeNode(n) { this.removeAttribute(n.name); return n; }
    get attributes() { const l = new NodeList(); for (let i = 0; i < this._a.length; i += 2) { const a = new Attr(this, this._a[i]); l.push(a); if (isNaN(a.name) && !(a.name in l)) def(l, a.name, a); } def(l, 'getNamedItem', k => this.getAttributeNode(k)); return l; }
    get classList() { return this._cl || (def(this, '_cl', new DOMTokenList(this, 'class')), this._cl); }
    set classList(v) { this.className = v; }
    get style() { return styleOf(this); }
    set style(v) { this.setAttribute('style', v); }
    get dataset() {
        return new Proxy({}, { get: (t, k) => { if (typeof k !== 'string') return undefined; const v = attr(this, 'data-' + dash(k)); return v === null ? undefined : v; }, set: (t, k, v) => { this.setAttribute('data-' + dash(k), v); return true; }, has: (t, k) => typeof k === 'string' && attr(this, 'data-' + dash(k)) !== null,
            deleteProperty: (t, k) => { this.removeAttribute('data-' + dash(k)); return true; }, ownKeys: () => this.getAttributeNames().filter(k => k.startsWith('data-')).map(k => camel(k.slice(5))), getOwnPropertyDescriptor: (t, k) => ({ value: attr(this, 'data-' + dash(k)), enumerable: true, configurable: true, writable: true }) });
    }
    get innerHTML() { return inner(this); }
    set innerHTML(s) { empty(this._content || this); if (this._tag === 'script' || this._tag === 'style') this.textContent = s; else fill(this, s === null ? '' : s); }
    get outerHTML() { return outer(this); }
    set outerHTML(s) { const t = make('div'); fill(t, s); this.replaceWith(...t.childNodes); }
    insertAdjacentHTML(where, s) { const t = new DocumentFragment(); fill(t, s); this.insertAdjacentElement(where, t); }
    insertAdjacentElement(where, n) { where = lower(where); if (where === 'beforebegin') this._p.insertBefore(n, this); else if (where === 'afterbegin') this.insertBefore(n, this._f); else if (where === 'beforeend') this.appendChild(n); else this._p.insertBefore(n, this._n); return n; }
    insertAdjacentText(where, s) { this.insertAdjacentElement(where, new Text(s)); }
    get innerText() { return this.textContent; }
    set innerText(v) { this.textContent = v; }
    get outerText() { return this.textContent; }
    matches(s) { return compile(s).match(this, this); }
    closest(s) { const c = compile(s); for (let n = this; n && n.nodeType === 1; n = n._p) if (c.match(n, this)) return n; return null; }
    get nextElementSibling() { let n = this._n; while (n && n.nodeType !== 1) n = n._n; return n; }
    get previousElementSibling() { let n = this._b; while (n && n.nodeType !== 1) n = n._b; return n; }
    get shadowRoot() { return this._shadow && this._shadow.mode === 'open' ? this._shadow : null; }
    attachShadow(o) { def(this, '_shadow', new ShadowRoot(this, o && o.mode || 'open')); return this._shadow; }
    get assignedSlot() { return null; }
    assignedNodes() { const r = this.getRootNode(); if (!(r instanceof ShadowRoot)) return []; const n = attr(this, 'name') || ''; return Array.from(r.host.childNodes).filter(c => (c.nodeType === 1 ? attr(c, 'slot') || '' : '') === n && c.nodeType !== 8); }
    assignedElements() { return this.assignedNodes().filter(c => c.nodeType === 1); }
    getBoundingClientRect() { return RECT(this); }
    getClientRects() { return this.isConnected && !hidden(this) ? [RECT(this)] : []; }
    get offsetWidth() { return this.isConnected && !hidden(this) ? 358 : 0; }
    get offsetHeight() { return this.isConnected && !hidden(this) ? 24 : 0; }
    get clientWidth() { return this === doc.documentElement || this === doc.body ? 410 : this.offsetWidth; }
    get clientHeight() { return this === doc.documentElement || this === doc.body ? 392 : this.offsetHeight; }
    get scrollWidth() { return this.clientWidth; }
    get scrollHeight() { return this.clientHeight; }
    get offsetParent() { return this.isConnected && !hidden(this) ? doc.body : null; }
    scrollIntoView() { } scrollTo() { } scrollBy() { } scroll() { } animate() { const a = { finished: Promise.resolve(), cancel() { }, finish() { }, play() { }, pause() { }, addEventListener() { }, onfinish: null }; setTimeout(() => a.onfinish && a.onfinish(), 0); return a; } getAnimations() { return []; }
    setPointerCapture() { } releasePointerCapture() { } hasPointerCapture() { return false; } requestFullscreen() { return Promise.reject(new TypeError('nein')); }
    focus() { if (doc._active === this) return; const old = doc._active; doc._active = this; if (old && old !== doc.body) { old.dispatchEvent(new FocusEvent('blur')); old.dispatchEvent(new FocusEvent('focusout', { bubbles: true })); } this.dispatchEvent(new FocusEvent('focus')); this.dispatchEvent(new FocusEvent('focusin', { bubbles: true })); }
    blur() { if (doc._active !== this) return; doc._active = null; this.dispatchEvent(new FocusEvent('blur')); this.dispatchEvent(new FocusEvent('focusout', { bubbles: true })); }
    click() { press(this, false); }
    _copy() { const e = make(this._tag, this._a.slice(), this._svg); if (this._v !== undefined) e._v = this._v; if (this._c !== undefined) e._c = this._c; if (this._content) e._content = this._content.cloneNode(true); return e; }
}
def(Element.prototype, 'nodeType', 1); def(Element.prototype, 'offsetLeft', 0); def(Element.prototype, 'offsetTop', 0); def(Element.prototype, 'clientLeft', 0); def(Element.prototype, 'clientTop', 0); def(Element.prototype, 'scrollTop', 0); def(Element.prototype, 'scrollLeft', 0);
for (const k in ChildNode) def(Element.prototype, k, ChildNode[k]);
def(Element.prototype, 'webkitMatchesSelector', Element.prototype.matches);
handlers(Element.prototype);
const text = (P, ...names) => names.forEach(n => { const k = n === 'className' ? 'class' : n === 'htmlFor' ? 'for' : n === 'httpEquiv' ? 'http-equiv' : lower(n); get(P, n, function () { return attr(this, k) || ''; }, function (v) { this.setAttribute(k, v); }); });
const flag = (P, ...names) => names.forEach(n => get(P, n, function () { return attr(this, lower(n)) !== null; }, function (v) { this.toggleAttribute(lower(n), !!v); }));
const number = (P, n, d) => get(P, n, function () { const v = parseInt(attr(this, lower(n))); return isNaN(v) ? d : v; }, function (v) { this.setAttribute(n, v); });
const url = (P, ...names) => names.forEach(n => get(P, n, function () { const v = attr(this, n); return v === null ? '' : absolute(v); }, function (v) { this.setAttribute(n, v); }));
text(Element.prototype, 'id', 'className', 'slot', 'role');
class HTMLElement extends Element { get isContentEditable() { return false; } }
text(HTMLElement.prototype, 'title', 'lang', 'dir', 'accessKey', 'nonce'); flag(HTMLElement.prototype, 'hidden', 'draggable', 'inert'); number(HTMLElement.prototype, 'tabIndex', -1);
class SVGElement extends Element { }
get(SVGElement.prototype, 'className', function () { return { baseVal: attr(this, 'class') || '', toString() { return this.baseVal; } }; }, function (v) { this.setAttribute('class', v); });
def(SVGElement.prototype, 'getBBox', () => ({ x: 0, y: 0, width: 0, height: 0 }));
const TAGS = Object.create(null);
const element = (name, tags, body) => { const C = { [name]: class extends HTMLElement { } }[name]; if (body) body(C.prototype); for (const t of tags.split(' ')) if (t) TAGS[t] = C; def(g, name, C); return C; };
def(g, 'HTMLElement', HTMLElement); def(g, 'SVGElement', SVGElement); def(g, 'Element', Element); def(g, 'Node', Node); def(g, 'Text', Text); def(g, 'Comment', Comment); def(g, 'CharacterData', CharacterData); def(g, 'Attr', Attr);
def(g, 'DocumentFragment', DocumentFragment); def(g, 'ShadowRoot', ShadowRoot); def(g, 'NodeList', NodeList); def(g, 'HTMLCollection', NodeList); def(g, 'DOMTokenList', DOMTokenList); def(g, 'MutationObserver', MutationObserver); def(g, 'CSSStyleDeclaration', CSSStyleDeclaration);
const formOf = e => { const id = attr(e, 'form'); if (id) return byId(doc, id); for (let n = e._p; n; n = n._p) if (n._tag === 'form') return n; return null; };
const control = P => { text(P, 'name', 'placeholder', 'autocomplete'); flag(P, 'disabled', 'required', 'readOnly', 'autofocus'); get(P, 'form', function () { return formOf(this); }); get(P, 'labels', function () { const id = this.id; return list(select(doc, 'label', false).filter(l => l.contains(this) || (id && attr(l, 'for') === id))); });
    Object.assign(P, { checkValidity: () => true, reportValidity: () => true, setCustomValidity() { }, select() { }, setSelectionRange() { } }); P.selectionStart = P.selectionEnd = 0; P.validity = { valid: true }; P.validationMessage = ''; P.willValidate = true; };
element('HTMLInputElement', 'input', P => {
    control(P); flag(P, 'multiple'); text(P, 'min', 'max', 'step', 'accept', 'alt', 'pattern', 'src'); number(P, 'maxLength', -1); number(P, 'size', 20);
    get(P, 'type', function () { return lower(attr(this, 'type') || 'text'); }, function (v) { this.setAttribute('type', v); });
    get(P, 'value', function () { const box = /^(checkbox|radio)$/.test(this.type); if (this._v !== undefined && !box) return this._v; const v = attr(this, 'value'); return v === null ? box ? 'on' : '' : v; }, function (v) { v = v === null || v === undefined ? '' : String(v); if (/^(checkbox|radio|hidden|submit|button|reset)$/.test(this.type)) this.setAttribute('value', v); else if (this._v !== v) { this._v = v; version++; } });
    get(P, 'defaultValue', function () { return attr(this, 'value') || ''; }, function (v) { this.setAttribute('value', v); });
    get(P, 'checked', function () { return this._c !== undefined ? this._c : attr(this, 'checked') !== null; }, function (v) { v = !!v; if (v && this.type === 'radio' && this.name) { const f = formOf(this); for (const r of select(this.getRootNode(), 'input[type=radio]', false)) if (r !== this && r.name === this.name && formOf(r) === f) r._c = false; } if (this.checked !== v) version++; this._c = v; });
    flag(P, 'defaultChecked'); get(P, 'defaultChecked', function () { return attr(this, 'checked') !== null; }, function (v) { this.toggleAttribute('checked', !!v); });
    get(P, 'valueAsNumber', function () { return parseFloat(this.value); }, function (v) { this.value = v; });
    get(P, 'files', () => []);
});
element('HTMLTextAreaElement', 'textarea', P => { control(P); def(P, 'type', 'textarea'); get(P, 'value', function () { return this._v !== undefined ? this._v : this.textContent; }, function (v) { v = v === null ? '' : String(v); if (this.value !== v) version++; this._v = v; }); get(P, 'defaultValue', function () { return this.textContent; }, function (v) { this.textContent = v; }); number(P, 'rows', 2); number(P, 'cols', 20); });
element('HTMLButtonElement', 'button', P => { control(P); text(P, 'value'); get(P, 'type', function () { const t = lower(attr(this, 'type') || ''); return t === 'button' || t === 'reset' ? t : 'submit'; }, function (v) { this.setAttribute('type', v); }); });
element('HTMLSelectElement', 'select', P => {
    control(P); flag(P, 'multiple'); get(P, 'type', function () { return this.multiple ? 'select-multiple' : 'select-one'; });
    get(P, 'options', function () { return select(this, 'option', false); });
    get(P, 'length', function () { return this.options.length; });
    get(P, 'selectedOptions', function () { return list(this.options.filter(o => o.selected)); });
    get(P, 'selectedIndex', function () { return this.options.findIndex(o => o.selected); }, function (i) { this.options.forEach((o, k) => { o._c = k === +i; }); version++; });
    get(P, 'value', function () { const o = this.options.find(o => o.selected); return o ? o.value : ''; }, function (v) { v = String(v); let hit = false; this.options.forEach(o => { o._c = !hit && o.value === v; hit = hit || o._c; }); version++; });
    P.add = function (o, before) { this.insertBefore(o, typeof before === 'number' ? this.options[before] || null : before || null); }; P.item = function (i) { return this.options[i] || null; };
});
element('HTMLOptionElement', 'option', P => {
    flag(P, 'disabled'); get(P, 'text', function () { return this.textContent.trim().replace(/\s+/g, ' '); }, function (v) { this.textContent = v; }); get(P, 'label', function () { return attr(this, 'label') || this.text; }, function (v) { this.setAttribute('label', v); });
    get(P, 'value', function () { const v = attr(this, 'value'); return v === null ? this.text : v; }, function (v) { this.setAttribute('value', v); });
    get(P, 'selected', function () { let s = this._p; while (s && s._tag !== 'select') s = s._p; if (s && !s.multiple) { const all = s.options; const hit = all.filter(o => o._c); if (hit.length) return hit[hit.length - 1] === this; const start = all.filter(o => o._c === undefined && attr(o, 'selected') !== null); return start.length ? start[start.length - 1] === this : all[0] === this; } return this._c !== undefined ? this._c : attr(this, 'selected') !== null; },
        function (v) { let s = this._p; while (s && s._tag !== 'select') s = s._p; if (v && s && !s.multiple) for (const o of s.options) o._c = false; this._c = !!v; version++; });
    get(P, 'defaultSelected', function () { return attr(this, 'selected') !== null; }, function (v) { this.toggleAttribute('selected', !!v); }); get(P, 'index', function () { return this._p && this._p.options ? this._p.options.indexOf(this) : 0; });
});
element('HTMLFormElement', 'form', P => {
    text(P, 'name', 'target', 'enctype', 'acceptCharset'); flag(P, 'noValidate'); url(P, 'action'); get(P, 'method', function () { return lower(attr(this, 'method') || 'get'); }, function (v) { this.setAttribute('method', v); });
    get(P, 'elements', function () { return list(select(this, 'input,select,textarea,button', false)); }); get(P, 'length', function () { return this.elements.length; });
    P.submit = function () { sendForm(this, null); }; P.requestSubmit = function (b) { submit(this, b || null); }; P.checkValidity = P.reportValidity = () => true;
    P.reset = function () { if (!this.dispatchEvent(new Event('reset', { bubbles: true, cancelable: true }))) return; for (const e of this.elements) { delete e._v; delete e._c; } select(this, 'option', false).forEach(o => delete o._c); version++; };
});
const anchor = P => { url(P, 'href'); text(P, 'target', 'rel', 'download', 'hreflang'); ['protocol', 'host', 'hostname', 'port', 'pathname', 'search', 'hash', 'origin'].forEach(k => get(P, k, function () { try { return new URL(this.href)[k]; } catch (e) { return ''; } }, function (v) { try { const u = new URL(this.href); u[k] = v; this.href = u.href; } catch (e) { } })); get(P, 'text', function () { return this.textContent; }, function (v) { this.textContent = v; }); P.toString = function () { return this.href; }; };
element('HTMLAnchorElement', 'a', anchor); element('HTMLAreaElement', 'area', anchor);
const media = P => { url(P, 'src'); text(P, 'srcset', 'sizes', 'alt', 'loading', 'crossOrigin', 'decoding'); number(P, 'width', 0); number(P, 'height', 0); };
const Img = element('HTMLImageElement', 'img', P => { media(P); get(P, 'src', function () { const v = attr(this, 'src'); return v === null ? '' : absolute(v); }, function (v) { this.setAttribute('src', v); setTimeout(() => this.dispatchEvent(new Event('load')), 0); }); def(P, 'complete', true); def(P, 'naturalWidth', 358); def(P, 'naturalHeight', 200); P.decode = () => Promise.resolve(); });
def(g, 'Image', function (w, h) { const e = make('img'); if (w) e.width = w; if (h) e.height = h; return e; }); g.Image.prototype = Img.prototype;
def(g, 'Option', function (t, v, d, s) { const e = make('option'); e.textContent = t || ''; if (v !== undefined) e.value = v; if (s) e.selected = true; return e; });
const player = P => { media(P); Object.assign(P, { play: () => Promise.reject(new g.DOMException('nein', 'NotSupportedError')), pause() { }, load() { }, canPlayType: () => '', paused: true, volume: 1, muted: false, currentTime: 0, duration: NaN }); };
element('HTMLMediaElement', ''); element('HTMLVideoElement', 'video', player); element('HTMLAudioElement', 'audio', player); def(g, 'Audio', function (s) { const e = make('audio'); if (s) e.src = s; return e; });
element('HTMLScriptElement', 'script', P => { url(P, 'src'); text(P, 'type', 'crossOrigin', 'integrity', 'charset', 'event'); flag(P, 'async', 'defer', 'noModule'); get(P, 'text', function () { return this.textContent; }, function (v) { this.textContent = v; }); P._changed = function () { if (!this._parsed && this.isConnected) startScript(this); }; }).supports = t => t === 'classic' || t === 'module' || t === 'importmap';
element('HTMLStyleElement', 'style', P => { text(P, 'type', 'media'); get(P, 'sheet', function () { return this._sheet || (def(this, '_sheet', new CSSStyleSheet()), this._sheet); }); });
element('HTMLLinkElement', 'link', P => { url(P, 'href'); text(P, 'rel', 'type', 'media', 'as', 'crossOrigin'); get(P, 'sheet', () => null); get(P, 'relList', function () { const l = new DOMTokenList(this, 'rel'); l.supports = () => false; return l; }); });
element('HTMLMetaElement', 'meta', P => text(P, 'name', 'content', 'httpEquiv')); element('HTMLBaseElement', 'base', P => url(P, 'href')); element('HTMLTitleElement', 'title', P => get(P, 'text', function () { return this.textContent; }, function (v) { this.textContent = v; }));
element('HTMLLabelElement', 'label', P => { text(P, 'htmlFor'); get(P, 'control', function () { const id = this.htmlFor; return id ? byId(doc, id) : select(this, 'input,select,textarea,button', true)[0] || null; }); });
element('HTMLIFrameElement', 'iframe', P => { media(P); get(P, 'contentWindow', () => null); get(P, 'contentDocument', () => null); });
element('HTMLCanvasElement', 'canvas', P => { number(P, 'width', 300); number(P, 'height', 150); P.getContext = () => null; P.toDataURL = () => 'data:,'; });
element('HTMLTemplateElement', 'template', P => { get(P, 'content', function () { return this._content; }); });
element('HTMLDetailsElement', 'details', P => flag(P, 'open')); element('HTMLDialogElement', 'dialog', P => { flag(P, 'open'); P.show = P.showModal = function () { this.open = true; }; P.close = function (v) { if (!this.open) return; this.open = false; this.returnValue = v; this.dispatchEvent(new Event('close')); }; });
element('HTMLTableElement', 'table', P => { get(P, 'rows', function () { return select(this, 'tr', false); }); get(P, 'tBodies', function () { return select(this, 'tbody', false); }); P.insertRow = function (i) { const r = make('tr'), all = this.rows; (this.tBodies[0] || this).insertBefore(r, i >= 0 ? all[i] || null : null); return r; }; });
element('HTMLTableRowElement', 'tr', P => { get(P, 'cells', function () { return select(this, 'td,th', false); }); P.insertCell = function (i) { const c = make('td'); this.insertBefore(c, i >= 0 ? this.cells[i] || null : null); return c; }; });
'Div:div Span:span Paragraph:p Heading:h1_h2_h3_h4_h5_h6 UList:ul OList:ol LI:li Body:body Head:head Html:html Pre:pre Quote:blockquote_q HR:hr BR:br TableCell:td_th TableSection:tbody_thead_tfoot FieldSet:fieldset Legend:legend Progress:progress Meter:meter Slot:slot Picture:picture Source:source Object:object Embed:embed DataList:datalist OptGroup:optgroup Output:output Time:time Unknown:'.split(' ').forEach(x => { const [n, t] = x.split(':'); element('HTML' + n + 'Element', t.replace(/_/g, ' ')); });
number(TAGS.progress.prototype, 'value', 0); number(TAGS.progress.prototype, 'max', 1);
class CSSStyleSheet { constructor() { this.cssRules = []; this.disabled = false; } insertRule(r, i) { this.cssRules.splice(i || 0, 0, { cssText: r }); version++; return i || 0; } deleteRule(i) { this.cssRules.splice(i, 1); } replaceSync() { } replace() { return Promise.resolve(this); } }
def(g, 'CSSStyleSheet', CSSStyleSheet);
def(g, 'CSS', { escape: s => String(s).replace(/^\d|[^\w\-\u0080-\uffff]/g, c => /\d/.test(c) ? '\\3' + c + ' ' : '\\' + c), supports: () => false });
function make(tag, a, svg) {
    making = tag;
    const C = svg ? SVGElement : TAGS[tag] || HTMLElement;
    const e = new C();
    making = null;
    if (a) { e._a = a; const id = attr(e, 'id'); if (id) named(id); if (FIELD.test(tag)) { const n = attr(e, 'name'); if (n) fieldNamed(n); if (id) fieldNamed(id); } }
    if (svg) def(e, '_svg', true);
    if (tag === 'template') def(e, '_content', new DocumentFragment());
    return e;
}

// ---------- Eigene Elemente ----------
const registry = {
    names: new Map(), tags: new Map(), waits: new Map(),
    define(name, C, o) {
        if (this.tags.has(name)) throw new g.DOMException('the name "' + name + '" has already been used', 'NotSupportedError');
        this.tags.set(name, C); this.names.set(C, name); customs++;
        def(C, '_watch', guard(() => C.observedAttributes) || []);
        each(doc, e => { if (e._tag === name) { upgrade(e); if (e._ce && e.connectedCallback) guard(() => e.connectedCallback()); } });
        const w = this.waits.get(name);
        if (w) w.done(C);
    },
    get(n) { return this.tags.get(n); }, getName(C) { return this.names.get(C) || null; }, upgrade(n) { each(n, upgrade); },
    whenDefined(n) { if (this.tags.has(n)) return Promise.resolve(this.tags.get(n)); let w = this.waits.get(n); if (!w) { w = {}; w.p = new Promise(r => w.done = r); this.waits.set(n, w); } return w.p; }
};
let upgrading = null;
function upgrade(e) {
    const C = registry.tags.get(e._tag);
    if (!C || e._ce) return;
    def(e, '_ce', true);
    Object.setPrototypeOf(e, C.prototype);
    upgrading = e;
    guard(() => Reflect.construct(C, [], C));
    upgrading = null;
    if (e.attributeChangedCallback) for (const k of C._watch) { const v = attr(e, k); if (v !== null) guard(() => e.attributeChangedCallback(k, null, v, null)); }
}
// Beim Aufwerten liefert der Konstruktor das vorhandene Element zurück
const plain = Object.getPrototypeOf(HTMLElement);
Object.setPrototypeOf(HTMLElement, new Proxy(plain, { construct(t, a, n) { if (upgrading) { const e = upgrading; upgrading = null; return e; } return Reflect.construct(t, a, n); } }));
def(g, 'customElements', registry);

// ---------- Dokument ----------
class Document extends ParentNode(Node) {
    constructor() { super(); this._active = null; this.readyState = 'loading'; this.currentScript = null; this.visibilityState = 'visible'; this.hidden = false; this.compatMode = 'CSS1Compat'; this.characterSet = this.charset = 'UTF-8'; this.contentType = 'text/html'; this.adoptedStyleSheets = []; this.styleSheets = []; this.fonts = { ready: Promise.resolve(), load: () => Promise.resolve([]), check: () => true, addEventListener() { } }; }
    _parent() { return this === doc ? g : null; }
    _copy() { return new Document(); }
    get documentElement() { return this.firstElementChild; }
    _part(t) { const h = this.documentElement; for (let c = h && h._f; c; c = c._n) if (c._tag === t) return c; return null; }
    get head() { return this._part('head'); }
    get body() { return this._part('body'); }
    set body(b) { const o = this.body; if (o) o.replaceWith(b); else this.documentElement.appendChild(b); }
    get title() { const t = select(this, 'title', true)[0]; return t ? t.textContent.trim().replace(/\s+/g, ' ') : ''; }
    set title(v) { let t = select(this, 'title', true)[0]; if (!t) this.head.appendChild(t = make('title')); t.textContent = v; }
    get activeElement() { return this._active && this._active.isConnected ? this._active : this.body; }
    get defaultView() { return this === doc ? g : null; }
    get location() { return g.location; }
    set location(v) { g.location.href = v; }
    get URL() { return location_.href; }
    get documentURI() { return location_.href; }
    get baseURI() { const b = select(this, 'base[href]', true)[0]; return b ? guard(() => new URL(attr(b, 'href'), location_.href).href) || location_.href : location_.href; }
    get domain() { return location_.hostname; }
    get referrer() { return ''; }
    get cookie() { return Object.entries(cookies).map(([k, v]) => k + '=' + v).join('; '); }     // bleibt auf der Seite, geht nie ins Netz
    set cookie(s) { const m = /^\s*([^=;]+)=([^;]*)/.exec(s); if (m) { if (/max-age=(0|-)|expires=[^;]*19[67]\d/i.test(s)) delete cookies[m[1].trim()]; else cookies[m[1].trim()] = m[2].trim(); } }
    get scripts() { return this.getElementsByTagName('script'); }
    get forms() { return this.getElementsByTagName('form'); }
    get images() { return this.getElementsByTagName('img'); }
    get links() { return select(this, 'a[href]', false); }
    get all() { return this.getElementsByTagName('*'); }
    get scrollingElement() { return this.documentElement; }
    get doctype() { return { name: 'html', publicId: '', systemId: '', nodeType: 10 }; }
    get implementation() { return { createHTMLDocument: t => parsed('<title>' + escape(t || '') + '</title>'), hasFeature: () => true, createDocument: () => new Document() }; }
    getElementById(id) { return byId(this, id); }
    getElementsByName(n) { return select(this, '[name="' + g.CSS.escape(n) + '"]', false); }
    createElement(t) {
        t = lower(t);
        if (!/^[a-z][^\s\/>]*$/.test(t)) throw new g.DOMException('The tag name provided is not a valid name.', 'InvalidCharacterError');
        const C = customs && registry.tags.get(t);
        if (C) try { return new C(); } catch (x) { report(x); }
        return make(t);
    }
    createElementNS(ns, t) { return ns === SVG || (ns && ns !== HTML) ? make(t, null, 1) : this.createElement(t); }
    createTextNode(s) { return new Text(s); }
    createComment(s) { return new Comment(s); }
    createDocumentFragment() { return new DocumentFragment(); }
    createAttribute(k) { return new Attr(null, lower(k), ''); }
    createEvent(t) { return new (g[t.replace(/s$/, '')] || g[t] || Event)(''); }
    createRange() { return new Range(); }
    createTreeWalker(root, what, filter) { return new TreeWalker(root, what === undefined ? -1 : what, filter); }
    createNodeIterator(root, what, filter) { return new TreeWalker(root, what === undefined ? -1 : what, filter, true); }
    importNode(n, deep) { const c = n.cloneNode(deep); if (customs) each(c, upgrade); return c; }
    adoptNode(n) { if (n._p) detach(n); return n; }
    write(...a) { const s = a.join(''), at = this.currentScript; const f = new DocumentFragment(); build(f, H.tokens(s), false); if (at && at._p) at._p.insertBefore(f, at._n); else if (this.body) this.body.appendChild(f); }
    writeln(...a) { this.write(...a, '\n'); }
    open() { return this; }
    close() { }
    hasFocus() { return true; }
    getSelection() { return g.getSelection(); }
    execCommand() { return false; }
    elementFromPoint() { return null; }
    elementsFromPoint() { return []; }
    queryCommandSupported() { return false; }
    startViewTransition(f) { const p = Promise.resolve(f && f()); return { finished: p, ready: p, updateCallbackDone: p, skipTransition() { } }; }
}
def(Document.prototype, 'nodeType', 9); def(Document.prototype, 'nodeName', '#document');
handlers(Document.prototype);
def(g, 'Document', Document); def(g, 'HTMLDocument', Document);
const parsed = s => { const d = new Document(); build(d, H.tokens(String(s)), true); return d; };
def(g, 'DOMParser', class DOMParser { parseFromString(s, t) { return parsed(s); } });
def(g, 'XMLSerializer', class XMLSerializer { serializeToString(n) { return n === doc || n.nodeType === 9 ? inner(n) : outer(n); } });
class TreeWalker {
    constructor(root, what, filter, all) { this.root = this.currentNode = root; this.whatToShow = what; this.filter = filter || null; this._all = all; }
    _ok(n) { if (!(this.whatToShow & 1 << n.nodeType - 1)) return 3; const f = this.filter; return !f ? 1 : typeof f === 'function' ? f(n) : f.acceptNode(n); }
    nextNode() { let n = this.currentNode, into = true; for (;;) { if (into && n._f) n = n._f; else { while (n !== this.root && !n._n) { n = n._p; if (!n) return null; } if (n === this.root) return null; n = n._n; } const r = this._ok(n); into = r !== 2; if (r === 1) return this.currentNode = n; } }
    previousNode() { let n = this.currentNode; while (n !== this.root) { if (n._b) { n = n._b; while (n._z) n = n._z; } else n = n._p; if (!n || n === this.root) return null; if (this._ok(n) === 1) return this.currentNode = n; } return null; }
    parentNode() { let n = this.currentNode; while (n && n !== this.root) { n = n._p; if (n && this._ok(n) === 1) return this.currentNode = n; } return null; }
    firstChild() { for (let n = this.currentNode._f; n; n = n._n) if (this._ok(n) === 1) return this.currentNode = n; return null; }
    nextSibling() { for (let n = this.currentNode._n; n; n = n._n) if (this._ok(n) === 1) return this.currentNode = n; return null; }
}
def(g, 'NodeFilter', { FILTER_ACCEPT: 1, FILTER_REJECT: 2, FILTER_SKIP: 3, SHOW_ALL: -1, SHOW_ELEMENT: 1, SHOW_TEXT: 4, SHOW_COMMENT: 128 });
class Range {
    constructor() { this.startContainer = this.endContainer = this.commonAncestorContainer = doc; this.startOffset = this.endOffset = 0; this.collapsed = true; }
    createContextualFragment(s) { const f = new DocumentFragment(); build(f, H.tokens(String(s)), false); return f; }
    setStart(n, o) { this.startContainer = this.commonAncestorContainer = n; this.startOffset = o; } setEnd(n, o) { this.endContainer = n; this.endOffset = o; }
    setStartBefore(n) { this.setStart(n._p, 0); this._from = n; } setStartAfter(n) { this.setStart(n._p, 0); this._from = n._n; } setEndAfter(n) { this.setEnd(n._p, 0); this._to = n._n; } setEndBefore(n) { this.setEnd(n._p, 0); this._to = n; }
    selectNode(n) { this.setStartBefore(n); this.setEndAfter(n); } selectNodeContents(n) { this.setStart(n, 0); this._from = n._f; this._to = null; } collapse() { }
    _nodes() { const r = []; for (let n = this._from; n && n !== this._to; n = n._n) r.push(n); return r; }
    deleteContents() { this._nodes().forEach(n => n._p && detach(n)); } extractContents() { const f = new DocumentFragment(); this._nodes().forEach(n => f.appendChild(n)); return f; } cloneContents() { const f = new DocumentFragment(); this._nodes().forEach(n => f.appendChild(n.cloneNode(true))); return f; }
    insertNode(n) { if (this.startContainer.insertBefore) this.startContainer.insertBefore(n, this._from || null); } cloneRange() { return Object.assign(new Range(), this); } detach() { } getBoundingClientRect() { return RECT(doc.body); } getClientRects() { return []; } toString() { return ''; }
}
def(g, 'Range', Range);

// ---------- Adressen ----------
const PORT = { 'http:': '80', 'https:': '443' };
class URLSearchParams {
    constructor(x) { this._l = []; if (!x) return; if (typeof x === 'string') { for (const p of x.replace(/^\?/, '').split('&')) if (p) { const i = p.indexOf('='), d = s => { s = s.replace(/\+/g, ' '); try { return decodeURIComponent(s); } catch (e) { return s; } }; this._l.push(i < 0 ? [d(p), ''] : [d(p.slice(0, i)), d(p.slice(i + 1))]); } } else if (x[Symbol.iterator]) for (const [k, v] of x) this._l.push([String(k), String(v)]); else for (const k of Object.keys(x)) this._l.push([k, String(x[k])]); }
    _go() { if (this._u) this._u._q(this.toString()); }
    get(k) { const p = this._l.find(p => p[0] === k); return p ? p[1] : null; } getAll(k) { return this._l.filter(p => p[0] === k).map(p => p[1]); } has(k) { return this._l.some(p => p[0] === k); }
    append(k, v) { this._l.push([String(k), String(v)]); this._go(); } delete(k) { this._l = this._l.filter(p => p[0] !== k); this._go(); }
    set(k, v) { const p = this._l.find(p => p[0] === k); if (p) { p[1] = String(v); this._l = this._l.filter(q => q === p || q[0] !== k); } else this._l.push([String(k), String(v)]); this._go(); }
    sort() { this._l.sort((a, b) => a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : 0); this._go(); } forEach(f, t) { this._l.forEach(p => f.call(t, p[1], p[0], this)); }
    keys() { return this._l.map(p => p[0])[Symbol.iterator](); } values() { return this._l.map(p => p[1])[Symbol.iterator](); } entries() { return this._l.map(p => p.slice())[Symbol.iterator](); } [Symbol.iterator]() { return this.entries(); }
    get size() { return this._l.length; }
    toString() { const e = s => encodeURIComponent(s).replace(/%20/g, '+').replace(/[!'()~]/g, c => '%' + c.charCodeAt(0).toString(16).toUpperCase()); return this._l.map(p => e(p[0]) + '=' + e(p[1])).join('&'); }
}
class URL {
    constructor(s, base) {
        s = String(s).trim().replace(/[\t\n\r]/g, '');
        let m = /^([a-z][a-z0-9+.\-]*:)(.*)$/i.exec(s), b = null;
        if (!m || (PORT[lower(m[1])] && !/^[\/\\]/.test(m[2]))) {
            if (base === undefined) throw new TypeError('Invalid URL: ' + s);
            b = base instanceof URL ? base : new URL(base);
            if (!PORT[b.protocol]) throw new TypeError('Invalid URL');
            if (m) s = m[2];
            m = null;
        }
        if (m && !PORT[lower(m[1])]) { this._x = m[1].toLowerCase(); const r = /^([^?#]*)(\?[^#]*)?(#.*)?$/.exec(m[2]); this._h = ''; this._o = ''; this._p = r[1]; this._s = r[2] || ''; this._f = r[3] || ''; this._user(); return; }
        const enc = t => t.replace(/[^\x21-\x7e]|["<>`{}]/gu, c => { try { return encodeURIComponent(c); } catch (e) { return '%EF%BF%BD'; } });
        const r = /^([^?#]*)(\?[^#]*)?(#[^]*)?$/.exec(m ? m[2] : s);
        let path = r[1].replace(/\\/g, '/');
        this._x = m ? lower(m[1]) : b.protocol; this._s = r[2] || ''; this._f = r[3] ? enc(r[3]) : '';
        if (m || path.startsWith('//')) {
            const a = /^\/*([^\/]*)([^]*)$/.exec(path), h = /^(?:[^@]*@)?(\[[^\]]*\]|[^:]*)(?::(\d*))?$/.exec(a[1]);
            if (!h || !h[1] || /[\s%<>^|]/.test(h[1])) throw new TypeError('Invalid URL: ' + s);
            this._h = lower(h[1]); this._o = h[2] && +h[2] !== +PORT[this._x] ? String(+h[2]) : ''; path = a[2] || '/';
        } else {
            this._h = b._h; this._o = b._o;
            if (!path) { path = b._p; if (!r[2]) this._s = b._s; } else if (path[0] !== '/') path = b._p.replace(/[^\/]*$/, '') + path;
        }
        const out = [];
        const parts = path.split('/');
        parts.forEach((p, i) => { const q = p.replace(/%2e/gi, '.'), last = i === parts.length - 1; if (q === '..') { if (out.length > 1) out.pop(); if (last) out.push(''); } else if (q === '.') { if (last) out.push(''); } else out.push(p); });
        this._p = enc(out.join('/')) || '/'; if (this._p[0] !== '/') this._p = '/' + this._p; this._s = this._s === '?' ? '' : enc(this._s);
        this._user();
    }
    _user() { const p = new URLSearchParams(this._s); def(p, '_u', this); def(this, 'searchParams', p); }
    _q(s) { this._s = s ? '?' + s : ''; }
    get href() { return PORT[this._x] ? this.origin + this._p + this._s + this._f : this._x + this._p + this._s + this._f; } set href(v) { const u = new URL(v); for (const k of ['_x', '_h', '_o', '_p', '_s', '_f']) this[k] = u[k]; this._user(); }
    get origin() { return PORT[this._x] ? this._x + '//' + this.host : 'null'; } get protocol() { return this._x; } set protocol(v) { this._x = lower(v).replace(/:?$/, ':'); }
    get host() { return this._h + (this._o ? ':' + this._o : ''); } set host(v) { const m = String(v).split(':'); this._h = lower(m[0]); this._o = m[1] || ''; } get hostname() { return this._h; } set hostname(v) { this._h = lower(v); }
    get port() { return this._o; } set port(v) { this._o = String(v) === PORT[this._x] ? '' : String(v); } get pathname() { return this._p; } set pathname(v) { this._p = ('/' + v).replace(/^\/\//, '/').replace(/[?#\s]/g, encodeURIComponent); }
    get search() { return this._s; } set search(v) { this._s = v ? '?' + String(v).replace(/^\?/, '') : ''; this._user(); } get hash() { return this._f === '#' ? '' : this._f; } set hash(v) { this._f = v ? '#' + String(v).replace(/^#/, '') : ''; }
    get username() { return ''; } get password() { return ''; } toString() { return this.href; } toJSON() { return this.href; }
    static canParse(s, b) { try { new URL(s, b); return true; } catch (e) { return false; } } static parse(s, b) { try { return new URL(s, b); } catch (e) { return null; } }
    static createObjectURL() { return 'blob:null'; } static revokeObjectURL() { }
}
def(g, 'URL', URL); def(g, 'webkitURL', URL); def(g, 'URLSearchParams', URLSearchParams);
const absolute = v => { try { return new URL(v, doc.baseURI).href; } catch (e) { return v; } };
let location_;                                    // die Adresse als URL
const cookies = Object.create(null);
let nav = null, loaded = false;
function go(to, body) {                           // zu einer anderen Seite
    let u;
    try { u = new URL(to, doc.baseURI); } catch (e) { return; }
    if (u.protocol === 'javascript:') { guard(() => (0, eval)(decodeURIComponent(u.href.slice(11)))); return; }
    if (!PORT[u.protocol]) return;
    if (!body && u.hash && u.href.split('#')[0] === location_.href.split('#')[0]) { hash(u); return; }
    nav = { url: u.href.split('#')[0], body: body || '' };
}
function hash(u) { const old = location_.href; if (old === u.href) return; location_ = u; states.length = at + 1; states.push({ url: u.href, state: null }); at++; setTimeout(() => { g.dispatchEvent(new g.PopStateEvent('popstate')); g.dispatchEvent(new g.HashChangeEvent('hashchange', { oldURL: old, newURL: u.href })); }, 0); }
class Location { get href() { return location_.href; } set href(v) { go(v); } assign(v) { go(v); } replace(v) { go(v); } reload() { if (loaded) nav = { url: location_.href.split('#')[0], body: '' }; } toString() { return location_.href; } get ancestorOrigins() { return []; } }
['protocol', 'host', 'hostname', 'port', 'pathname', 'search', 'hash'].forEach(k => get(Location.prototype, k, () => location_[k], v => { const u = new URL(location_.href); u[k] = v; go(u.href); }));
get(Location.prototype, 'origin', () => location_.origin);
const loc = new Location();
get(g, 'location', () => loc, v => go(v));
def(g, 'Location', Location);
const states = [];
let at = 0;
def(g, 'history', {
    get length() { return states.length; }, get state() { return states[at] ? states[at].state : null; }, scrollRestoration: 'auto',
    _to(s, u, push) { const n = u === undefined || u === null ? location_ : new URL(u, doc.baseURI); if (n.origin !== location_.origin) throw new g.DOMException('A history state object with that URL cannot be created', 'SecurityError'); location_ = n; if (push) { states.length = at + 1; at++; } states[at] = { url: n.href, state: s === undefined ? null : structuredClone(s) }; },
    pushState(s, t, u) { this._to(s, u, true); }, replaceState(s, t, u) { this._to(s, u, false); },
    go(n) { if (!n) return loc.reload(); const to = at + n; if (to < 0 || to >= states.length) return; at = to; location_ = new URL(states[at].url); setTimeout(() => g.dispatchEvent(new g.PopStateEvent('popstate', { state: states[at].state })), 0); }, back() { this.go(-1); }, forward() { this.go(1); }
});

// ---------- Zeit ----------
// Die Uhr wartet nicht, bis ein Wecker fällig ist: Sie stellt ihre Zeit vor. Das spart Strom und die Seite ist schneller da
const timers = new Map();
let timerId = 0, skipped = 0, depth = 0, idle = 0, seen = 0;      // idle: so viele Aufgaben schon, ohne dass sich etwas ändert
const now = () => H.now() + skipped;
let still = 0, calls = 0;                         // performance.now() steht während einer Aufgabe fast still, sonst unterbricht sich React dauernd selbst
function timer(f, ms, a, every) {
    ms = Math.max(0, +ms || 0);
    timers.set(++timerId, { f, a, at: now() + ms, every: every ? Math.max(10, ms) : 0, depth: depth + (every ? 9 : ms > 1 ? 1 : 0), ms });
    return timerId;
}
def(g, 'setTimeout', (f, ms, ...a) => timer(f, ms, a, false)); def(g, 'setInterval', (f, ms, ...a) => timer(f, ms, a, true));
def(g, 'clearTimeout', id => { timers.delete(id); }); def(g, 'clearInterval', id => { timers.delete(id); });
def(g, 'setImmediate', (f, ...a) => timer(f, 0, a, false)); def(g, 'clearImmediate', g.clearTimeout);
def(g, 'requestAnimationFrame', f => timer(() => f(g.performance.now()), 16, [], false)); def(g, 'cancelAnimationFrame', g.clearTimeout);
def(g, 'requestIdleCallback', f => timer(() => f({ didTimeout: false, timeRemaining: () => 30 }), 1, [], false)); def(g, 'cancelIdleCallback', g.clearTimeout);
const setTimeout = g.setTimeout;
function fire(due) {                                 // den nächsten Wecker; false = keiner, auf den es sich zu warten lohnt
    let best = null, id = 0, hold = false;
    for (const [k, t] of timers) { if (!best || t.at < best.at) { best = t; id = k; } if (t.depth < 5 && t.ms <= 4000) hold = true; }
    if (!best || !(hold || due)) return false;
    if (seen !== version) { seen = version; idle = 0; } else if (++idle > 3000) return false;
    if (best.at > now()) skipped += best.at - now();
    if (best.every) best.at = now() + best.every; else timers.delete(id);
    const old = depth;
    depth = best.depth;
    try { typeof best.f === 'function' ? best.f.apply(g, best.a) : (0, eval)(String(best.f)); } catch (e) { report(e); }
    depth = old;
    return true;
}
const start = H.now();
def(g, 'performance', { now: () => still + ++calls * 0.005, timeOrigin: Date.now(), timing: { navigationStart: Date.now() }, navigation: { type: 0 }, mark: () => ({}), measure: () => ({}), clearMarks() { }, clearMeasures() { }, getEntriesByType: () => [], getEntriesByName: () => [], getEntries: () => [], setResourceTimingBufferSize() { }, addEventListener() { }, toJSON: () => ({}) });

// ---------- Netz ----------
const queue = [];                                 // Aufträge an webjs.cpp, einer nach dem anderen
const TRACKER = /(^|\.)(google-analytics|googletagmanager|googletagservices|googlesyndication|doubleclick|googleadservices|adservice\.google|facebook|hotjar|segment|clarity|scorecardresearch|criteo|taboola|outbrain|amazon-adsystem|adnxs|chartbeat|newrelic|nr-data|sentry-cdn|optimizely|matomo|ioam|quantserve|bing)\.(com|net|io|cloud|ms|de)$/;
const tracker = u => { try { return TRACKER.test(new URL(u).hostname); } catch (e) { return false; } };
const SIMPLE = /^(accept|accept-language|content-language|content-type|range)$/, BANNED = /^(accept-charset|accept-encoding|access-control-.*|connection|content-length|cookie2?|date|dnt|expect|host|keep-alive|origin|referer|set-cookie|te|trailer|transfer-encoding|upgrade|via|user-agent|proxy-.*|sec-.*)$/;
function request(o) {                             // o: url, method, headers [[k, v]], body, done(status, headers, buffer, url), fail()
    if (tracker(o.url) || (location_.protocol === 'https:' && !/^https:/.test(o.url))) { setTimeout(o.fail, 0); return; }
    const cross = new URL(o.url).origin !== location_.origin;
    o.headers = (o.headers || []).filter(h => !BANNED.test(lower(h[0])) && /^[\w!#$%&'*+.^`|~\-]+$/.test(h[0])).map(h => [lower(h[0]), String(h[1]).replace(/[\0\r\n]/g, ' ')]);
    if (cross && o.cors) {
        const extra = o.headers.filter(h => !SIMPLE.test(h[0]) || (h[0] === 'content-type' && !/^(application\/x-www-form-urlencoded|multipart\/form-data|text\/plain)/.test(h[1]))).map(h => h[0]).sort();
        if (extra.length || !/^(GET|HEAD|POST)$/.test(o.method)) {       // vorher fragen, ob die andere Website das erlaubt
            queue.push({ url: o.url, method: 'OPTIONS', cors: true, headers: [['access-control-request-method', o.method], ...(extra.length ? [['access-control-request-headers', extra.join(',')]] : [])], fail: o.fail, done(s, h) {
                const m = (h['access-control-allow-methods'] || '').toUpperCase(), a = lower(h['access-control-allow-headers'] || '').split(/\s*,\s*/);
                if (s < 200 || s > 299 || !allowed(h) || !(/^(GET|HEAD|POST)$/.test(o.method) || m.includes('*') || m.split(/\s*,\s*/).includes(o.method)) || !extra.every(x => a.includes(x) || (a.includes('*') && x !== 'authorization'))) o.fail(); else queue.unshift(o);
            } });
            return;
        }
    }
    queue.push(o);
}
const allowed = h => { const a = h['access-control-allow-origin']; return a === '*' || a === location_.origin; };
class Headers {
    constructor(h) { this._m = new Map(); if (h) if (h instanceof Headers) h.forEach((v, k) => this.append(k, v)); else if (h[Symbol.iterator]) for (const [k, v] of h) this.append(k, v); else for (const k of Object.keys(h)) this.append(k, h[k]); }
    get(k) { const v = this._m.get(lower(k)); return v === undefined ? null : v; } has(k) { return this._m.has(lower(k)); } set(k, v) { this._m.set(lower(k), String(v).trim()); } append(k, v) { const o = this.get(k); this.set(k, o === null ? v : o + ', ' + v); } delete(k) { this._m.delete(lower(k)); }
    forEach(f, t) { this._m.forEach((v, k) => f.call(t, v, k, this)); } keys() { return this._m.keys(); } values() { return this._m.values(); } entries() { return this._m.entries(); } [Symbol.iterator]() { return this._m.entries(); } getSetCookie() { return []; }
}
class Blob {
    constructor(parts, o) { this._s = ''; this._u = null; for (const p of parts || []) if (p instanceof Blob) { this._s += p._s; if (p._u) this._u = p._u; } else if (typeof p === 'string') this._s += p; else if (p instanceof ArrayBuffer || ArrayBuffer.isView(p)) this._u = bytes(p); else this._s += p; this.type = o && o.type || ''; this.size = this._u ? this._u.byteLength : H.bytes(this._s).byteLength; }
    text() { return Promise.resolve(this._u ? H.utf8(this._u) : this._s); } arrayBuffer() { return Promise.resolve(this._u || H.bytes(this._s)); } slice() { return this; }
}
const bytes = p => p instanceof ArrayBuffer ? p : p.buffer.slice(p.byteOffset, p.byteOffset + p.byteLength);
class File extends Blob { constructor(p, n, o) { super(p, o); this.name = n; this.lastModified = Date.now(); } }
class FormData {
    constructor(f, by) { this._l = f ? fields(f, by) : []; }
    append(k, v) { this._l.push([String(k), v instanceof Blob ? v : String(v)]); } set(k, v) { this.delete(k); this.append(k, v); } get(k) { const p = this._l.find(p => p[0] === k); return p ? p[1] : null; } getAll(k) { return this._l.filter(p => p[0] === k).map(p => p[1]); } has(k) { return this._l.some(p => p[0] === k); } delete(k) { this._l = this._l.filter(p => p[0] !== k); }
    forEach(f) { this._l.forEach(p => f(p[1], p[0], this)); } keys() { return this._l.map(p => p[0])[Symbol.iterator](); } values() { return this._l.map(p => p[1])[Symbol.iterator](); } entries() { return this._l[Symbol.iterator](); } [Symbol.iterator]() { return this.entries(); }
}
function pack(b) {                                // Inhalt einer Anfrage: [Bytes, Art]
    if (b === null || b === undefined) return [null, ''];
    if (b instanceof URLSearchParams) return [String(b), 'application/x-www-form-urlencoded;charset=UTF-8'];
    if (b instanceof FormData) { const m = '----uhr' + H.random(8).join(''); return [b._l.map(p => '--' + m + '\r\nContent-Disposition: form-data; name="' + p[0].replace(/["\r\n]/g, encodeURIComponent) + '"' + (p[1] instanceof File ? '; filename="datei"' : '') + '\r\n\r\n' + (p[1] instanceof Blob ? p[1]._s : p[1]) + '\r\n').join('') + '--' + m + '--\r\n', 'multipart/form-data; boundary=' + m]; }
    if (b instanceof Blob) return [b._u || b._s, b.type];
    if (b instanceof ArrayBuffer || ArrayBuffer.isView(b)) return [bytes(b), ''];
    return [String(b), 'text/plain;charset=UTF-8'];
}
class Body {
    _take() { if (this.bodyUsed) return Promise.reject(new TypeError('body stream already read')); this.bodyUsed = true; return Promise.resolve(); }
    text() { return this._take().then(() => typeof this._d === 'string' ? this._d : this._d ? H.utf8(this._d) : ''); } json() { return this.text().then(JSON.parse); } arrayBuffer() { return this._take().then(() => typeof this._d === 'string' ? H.bytes(this._d) : this._d || new ArrayBuffer(0)); }
    bytes() { return this.arrayBuffer().then(b => new Uint8Array(b)); } blob() { return this.arrayBuffer().then(b => new Blob([b], { type: this.headers.get('content-type') || '' })); } formData() { return this.text().then(t => { const f = new FormData(); new URLSearchParams(t).forEach((v, k) => f.append(k, v)); return f; }); }
    get body() { if (!this._d || !this._d.byteLength) return null; const r = this; let done = false; return { getReader: () => ({ read: () => { const d = done; done = true; return Promise.resolve(d ? { done: true, value: undefined } : { done: false, value: new Uint8Array(r._d) }); }, cancel: () => Promise.resolve(), releaseLock() { }, closed: Promise.resolve() }), cancel: () => Promise.resolve(), locked: false }; }
}
class Response extends Body {
    constructor(b, o) { super(); o = o || {}; this.status = o.status === undefined ? 200 : o.status; this.statusText = o.statusText || ''; this.headers = new Headers(o.headers); this.url = o._url || ''; this.type = 'basic'; this.redirected = !!o._r; this.bodyUsed = false; const p = b instanceof ArrayBuffer ? [b, ''] : pack(b); this._d = p[0]; if (p[1] && !this.headers.has('content-type')) this.headers.set('content-type', p[1]); }
    get ok() { return this.status >= 200 && this.status < 300; } clone() { const r = new Response(null, { status: this.status, statusText: this.statusText, headers: this.headers, _url: this.url }); r._d = this._d; return r; }
    static json(x, o) { return new Response(JSON.stringify(x), Object.assign({ headers: { 'content-type': 'application/json' } }, o)); } static error() { return new Response(null, { status: 0 }); }
}
class Request extends Body { constructor(u, o) { super(); const r = u instanceof Request ? u : null; o = o || {}; this.url = r ? r.url : new URL(u, doc.baseURI).href; this.method = (o.method || (r && r.method) || 'GET').toUpperCase(); this.headers = new Headers(o.headers || (r && r.headers)); this.signal = o.signal || (r && r.signal) || new AbortSignal(); this.mode = o.mode || 'cors'; this.credentials = o.credentials || 'same-origin'; this.bodyUsed = false; const p = o.body !== undefined ? pack(o.body) : [r ? r._d : null, '']; this._d = p[0]; if (p[1] && !this.headers.has('content-type')) this.headers.set('content-type', p[1]); } clone() { return new Request(this); } }
class AbortSignal extends EventTarget { constructor() { super(); this.aborted = false; this.reason = undefined; } throwIfAborted() { if (this.aborted) throw this.reason; } _go(r) { if (this.aborted) return; this.aborted = true; this.reason = r === undefined ? new g.DOMException('The operation was aborted.', 'AbortError') : r; this.dispatchEvent(new Event('abort')); } static abort(r) { const s = new AbortSignal(); s._go(r); return s; } static timeout(ms) { const s = new AbortSignal(); timer(() => s._go(new g.DOMException('timeout', 'TimeoutError')), Math.max(ms, 5000), [], true); return s; } static any(l) { const s = new AbortSignal(); for (const x of l) if (x.aborted) s._go(x.reason); else x.addEventListener('abort', () => s._go(x.reason)); return s; } }
handlers(AbortSignal.prototype);
class AbortController { constructor() { this.signal = new AbortSignal(); } abort(r) { this.signal._go(r); } }
Object.entries({ Headers, Blob, File, FormData, Response, Request, AbortSignal, AbortController }).forEach(([k, v]) => def(g, k, v));
def(g, 'fetch', (u, o) => new Promise((ok, no) => {
    const r = new Request(u, o), s = r.signal, bad = () => no(new TypeError('Failed to fetch'));
    if (s && s.aborted) return no(s.reason);
    if (s) s.addEventListener('abort', () => no(s.reason));
    if (/^data:/.test(r.url)) { const m = /^data:([^,]*?)(;base64)?,(.*)$/s.exec(r.url); return ok(new Response(m[2] ? atob(m[3]) : decodeURIComponent(m[3]), { headers: { 'content-type': m[1] || 'text/plain' }, _url: r.url })); }
    if (!/^https?:/.test(r.url)) return bad();
    request({ url: r.url, method: r.method, headers: Array.from(r.headers), body: r._d, cors: true, signal: s, fail: bad, done(status, headers, data, url) {
        if (new URL(url).origin !== location_.origin && !allowed(headers)) { if (r.mode === 'no-cors') ok(Object.assign(new Response(null), { type: 'opaque', status: 0 })); else bad(); return; }
        ok(new Response(data, { status, headers, _url: url, _r: url !== r.url }));
    } });
}));
class XMLHttpRequest extends EventTarget {
    constructor() { super(); this.readyState = 0; this.status = 0; this.statusText = ''; this.responseText = ''; this.response = ''; this.responseType = ''; this.responseURL = ''; this.timeout = 0; this.withCredentials = false; this.upload = new EventTarget(); this._h = []; this._r = {}; }
    open(m, u, a) { this._m = String(m).toUpperCase(); this._u = new URL(u, doc.baseURI).href; this._h = []; this._state(1); } setRequestHeader(k, v) { this._h.push([k, v]); } overrideMimeType() { }
    _state(n) { this.readyState = n; this.dispatchEvent(new Event('readystatechange')); } getResponseHeader(k) { const v = this._r[lower(k)]; return v === undefined ? null : v; } getAllResponseHeaders() { return Object.entries(this._r).map(([k, v]) => k + ': ' + v + '\r\n').join(''); }
    abort() { this._gone = true; if (this.readyState > 0 && this.readyState < 4) { this.status = 0; this._state(4); this._end('abort'); } this.readyState = 0; } _end(t) { const e = { loaded: this.responseText.length, total: this.responseText.length }; this.dispatchEvent(new g.ProgressEvent(t, e)); this.dispatchEvent(new g.ProgressEvent('loadend', e)); }
    send(b) {
        const p = pack(b); if (p[1] && !this._h.some(h => lower(h[0]) === 'content-type')) this._h.push(['content-type', p[1]]);
        const fail = () => { if (this._gone) return; this.status = 0; this._state(4); this._end('error'); }; this._gone = false;
        request({ url: this._u, method: this._m, headers: this._h, body: /^(GET|HEAD)$/.test(this._m) ? null : p[0], cors: true, fail, done: (status, headers, data, url) => {
            if (this._gone) return; if (new URL(url).origin !== location_.origin && !allowed(headers)) return fail();
            this.status = status; this.statusText = status === 200 ? 'OK' : ''; this._r = headers; this.responseURL = url; const t = this.responseType;
            if (t === 'arraybuffer') this.response = data; else if (t === 'blob') this.response = new Blob([data]); else { const s = H.utf8(data); if (t === 'json') { try { this.response = JSON.parse(s); } catch (e) { this.response = null; } } else if (t === 'document') this.response = this.responseXML = parsed(s); else this.responseText = this.response = s; }
            this._state(2); this._state(3); this._state(4); this._end('load');
        } });
    }
}
[['UNSENT', 0], ['OPENED', 1], ['HEADERS_RECEIVED', 2], ['LOADING', 3], ['DONE', 4]].forEach(([k, v]) => { def(XMLHttpRequest, k, v); def(XMLHttpRequest.prototype, k, v); });
handlers(XMLHttpRequest.prototype);
def(g, 'XMLHttpRequest', XMLHttpRequest);

// ---------- Fenster ----------
const store = () => { const m = new Map(); const o = { getItem: k => m.has(String(k)) ? m.get(String(k)) : null, setItem: (k, v) => { m.set(String(k), String(v)); }, removeItem: k => { m.delete(String(k)); }, clear: () => m.clear(), key: i => Array.from(m.keys())[i] || null };
    return new Proxy(o, { get: (t, k) => k === 'length' ? m.size : k in t ? t[k] : m.has(k) ? m.get(k) : undefined, set: (t, k, v) => { m.set(k, String(v)); return true; }, has: (t, k) => k in t || m.has(k), deleteProperty: (t, k) => { m.delete(k); return true; }, ownKeys: () => Array.from(m.keys()), getOwnPropertyDescriptor: (t, k) => m.has(k) ? { value: m.get(k), enumerable: true, configurable: true, writable: true } : undefined }); };
Object.setPrototypeOf(g, names);
for (const k of ['addEventListener', 'removeEventListener', 'dispatchEvent']) { const f = EventTarget.prototype[k]; def(g, k, (...a) => f.apply(g, a)); }
handlers(g);
let notice = '';
const noop = () => { };
const values = {
    window: g, self: g, top: g, parent: g, frames: g, opener: null, name: '', closed: false, length: 0, frameElement: null, origin: '', isSecureContext: true, crossOriginIsolated: false,
    innerWidth: 410, innerHeight: 502, outerWidth: 410, outerHeight: 502, devicePixelRatio: 2, scrollX: 0, scrollY: 0, pageXOffset: 0, pageYOffset: 0, screenX: 0, screenY: 0,
    screen: { width: 410, height: 502, availWidth: 410, availHeight: 502, colorDepth: 24, pixelDepth: 24, orientation: { type: 'portrait-primary', angle: 0, addEventListener: noop } },
    localStorage: store(), sessionStorage: store(), scrollTo: noop, scrollBy: noop, scroll: noop, focus: noop, blur: noop, close: noop, stop: noop, print: noop, postMessage(d) { setTimeout(() => g.dispatchEvent(new g.MessageEvent('message', { data: d, origin: location_.origin, source: g })), 0); },
    alert: s => { if (notice.length < 500) notice += (notice ? '\n' : '') + String(s === undefined ? '' : s); }, confirm: () => false, prompt: () => null, open: u => { if (u) go(u); return null; },
    matchMedia: q => ({ media: q, matches: /prefers-color-scheme:\s*dark|prefers-reduced-motion:\s*reduce|pointer:\s*coarse/.test(q) || (m => !!m && m.every(x => { const n = parseFloat(x.split(':')[1]) * (/em/.test(x) ? 16 : 1); return /max/.test(x) ? 410 <= n : 410 >= n; }))(q.match(/(max|min)-width:\s*[\d.]+(px|em|rem)/g)), addListener: noop, removeListener: noop, addEventListener: noop, removeEventListener: noop, onchange: null }),
    getComputedStyle: e => new Proxy({}, { get: (t, k) => k === 'getPropertyValue' ? n => n === 'display' ? shownAs(e) : styleOf(e).getPropertyValue(n) : k === 'display' ? shownAs(e) : k === 'visibility' ? styleOf(e).visibility || 'visible' : k === 'opacity' ? styleOf(e).opacity || '1' : k === 'position' ? styleOf(e).position || 'static' : /^(animation|transition)(Duration|Delay)$/.test(k) ? '0s' : typeof k === 'string' ? styleOf(e)[k] : undefined }),
    getSelection: () => ({ rangeCount: 0, isCollapsed: true, anchorNode: null, focusNode: null, type: 'None', removeAllRanges: noop, addRange: noop, getRangeAt: () => new Range(), toString: () => '' }),
    console: Object.fromEntries('log info debug warn error trace dir table group groupCollapsed groupEnd time timeEnd timeLog count assert clear'.split(' ').map(k => [k, k === 'error' ? (...a) => H.log(a.map(x => x && x.stack ? x + '\n' + x.stack : String(x)).join(' ')) : noop])),
    navigator: { userAgent: H.agent, appName: 'Netscape', appVersion: '5.0', product: 'Gecko', vendor: '', platform: 'Linux', language: 'de', languages: ['de', 'en'], onLine: true, cookieEnabled: true, hardwareConcurrency: 1, maxTouchPoints: 1, doNotTrack: '1', webdriver: false, plugins: [], mimeTypes: [], sendBeacon: () => true, vibrate: () => false, javaEnabled: () => false, clipboard: { writeText: () => Promise.reject(new Error('nein')), readText: () => Promise.reject(new Error('nein')) }, permissions: { query: () => Promise.resolve({ state: 'denied', addEventListener: noop }) }, geolocation: { getCurrentPosition: (a, b) => { if (b) setTimeout(() => b({ code: 1, message: 'nein' }), 0); }, watchPosition: () => 0, clearWatch: noop }, connection: { saveData: true, effectiveType: '3g', addEventListener: noop } },
    crypto: { getRandomValues: a => { const b = H.random(a.byteLength), u = new Uint8Array(a.buffer, a.byteOffset, a.byteLength); for (let i = 0; i < b.length; i++) u[i] = b[i]; return a; }, randomUUID: () => { const b = H.random(16); b[6] = b[6] & 15 | 64; b[8] = b[8] & 63 | 128; const h = b.map(x => (x + 256).toString(16).slice(1)).join(''); return h.slice(0, 8) + '-' + h.slice(8, 12) + '-' + h.slice(12, 16) + '-' + h.slice(16, 20) + '-' + h.slice(20); } },
    TextEncoder: class TextEncoder { get encoding() { return 'utf-8'; } encode(s) { return new Uint8Array(H.bytes(s === undefined ? '' : String(s))); } encodeInto(s, u) { const b = this.encode(s); u.set(b.subarray(0, u.length)); return { read: s.length, written: Math.min(b.length, u.length) }; } },
    TextDecoder: class TextDecoder { get encoding() { return 'utf-8'; } decode(b) { return b ? H.utf8(bytes(b)) : ''; } },
    structuredClone: function clone(v, m) {
        if (typeof v === 'function' || typeof v === 'symbol') throw new g.DOMException('could not be cloned', 'DataCloneError');
        if (typeof v !== 'object' || v === null) return v; m = m instanceof Map ? m : new Map(); if (m.has(v)) return m.get(v);
        if (v instanceof Date) return new Date(+v); if (v instanceof RegExp) return new RegExp(v.source, v.flags); if (v instanceof ArrayBuffer) return v.slice(0); if (ArrayBuffer.isView(v)) return v.slice ? v.slice() : v;
        if (v instanceof Map) { const r = new Map(); m.set(v, r); v.forEach((x, k) => r.set(clone(k, m), clone(x, m))); return r; } if (v instanceof Set) { const r = new Set(); m.set(v, r); v.forEach(x => r.add(clone(x, m))); return r; }
        if (v instanceof Error) return Object.assign(new v.constructor(v.message), { stack: v.stack }); const r = Array.isArray(v) ? [] : {}; m.set(v, r); for (const k of Object.keys(v)) r[k] = clone(v[k], m); return r;
    },
    IntersectionObserver: class IntersectionObserver { constructor(f) { this._f = f; this.root = null; this.rootMargin = ''; this.thresholds = [0]; } observe(e) { setTimeout(() => this._f && this._f([{ target: e, isIntersecting: true, intersectionRatio: 1, boundingClientRect: RECT(e), intersectionRect: RECT(e), rootBounds: null, time: 0 }], this), 0); } unobserve() { } disconnect() { this._f = null; } takeRecords() { return []; } },
    ResizeObserver: class ResizeObserver { constructor(f) { this._f = f; } observe(e) { setTimeout(() => this._f && this._f([{ target: e, contentRect: RECT(e), borderBoxSize: [{ inlineSize: 358, blockSize: 24 }], contentBoxSize: [{ inlineSize: 358, blockSize: 24 }] }], this), 0); } unobserve() { } disconnect() { this._f = null; } },
    XPathEvaluator: class XPathEvaluator { createExpression() { return { evaluate: () => ({ iterateNext: () => null, snapshotLength: 0, snapshotItem: () => null, singleNodeValue: null }) }; } evaluate() { return this.createExpression().evaluate(); } },
    PerformanceObserver: class PerformanceObserver { observe() { } disconnect() { } takeRecords() { return []; } },
    MessageChannel: class MessageChannel { constructor() { const port = () => { const p = new EventTarget(); p.start = p.close = noop; return p; }, a = this.port1 = port(), b = this.port2 = port(); const send = to => d => setTimeout(() => { const e = new g.MessageEvent('message', { data: d }); if (to.onmessage) to.onmessage(e); to.dispatchEvent(e); }, 0); a.postMessage = send(b); b.postMessage = send(a); } },
    BroadcastChannel: class BroadcastChannel extends EventTarget { postMessage() { } close() { } }
};
values.navigator.__proto__ = class Navigator { }.prototype;
for (const k in values) def(g, k, values[k]);
def(g, 'Window', function Window() { });
Object.defineProperty(g.Window, Symbol.hasInstance, { value: x => x === g });
if (!g.Intl) {                                    // die Uhr kennt nur Deutsch
    const two = n => String(n).padStart(2, '0'), MONTH = 'Januar Februar März April Mai Juni Juli August September Oktober November Dezember'.split(' '), DAY = 'Sonntag Montag Dienstag Mittwoch Donnerstag Freitag Samstag'.split(' ');
    const num = (x, o) => { o = o || {}; x = +x; if (!isFinite(x)) return isNaN(x) ? 'NaN' : x < 0 ? '-∞' : '∞'; const pc = o.style === 'percent', cur = o.style === 'currency'; if (pc) x *= 100; const lo = o.minimumFractionDigits !== undefined ? o.minimumFractionDigits : cur ? 2 : 0, hi = Math.max(lo, o.maximumFractionDigits !== undefined ? o.maximumFractionDigits : cur ? 2 : pc ? 0 : 3);
        let [a, b = ''] = Math.abs(x).toFixed(Math.min(20, hi)).split('.'); while (b.length > lo && b.endsWith('0')) b = b.slice(0, -1); if (o.useGrouping !== false) a = a.replace(/\B(?=(\d{3})+$)/g, '.'); return (x < 0 ? '-' : '') + a + (b ? ',' + b : '') + (pc ? ' %' : cur ? ' ' + ({ EUR: '€', USD: '$', CHF: 'CHF', GBP: '£' }[o.currency] || o.currency) : ''); };
    const date = (d, o, def) => { d = d === undefined ? new Date() : new Date(d); if (isNaN(d)) throw new RangeError('Invalid time value'); o = Object.assign({}, o); if (o.dateStyle) { o.day = 'numeric'; o.month = o.dateStyle === 'short' ? '2-digit' : 'long'; o.year = 'numeric'; if (o.dateStyle === 'full') o.weekday = 'long'; } if (o.timeStyle) { o.hour = o.minute = '2-digit'; if (o.timeStyle !== 'short') o.second = '2-digit'; }
        if (!o.day && !o.month && !o.year && !o.weekday && !o.hour && !o.minute && !o.second) { if (def & 1) o.day = o.month = o.year = 'numeric'; if (def & 2) o.hour = o.minute = o.second = '2-digit'; }
        const words = /long|short|narrow/.test(o.month), D = d.getDate(), M = d.getMonth(), p = [], t = []; if (o.weekday) p.push(o.weekday === 'long' ? DAY[d.getDay()] : DAY[d.getDay()].slice(0, 2)); let x = ''; if (o.day) x += (o.day === '2-digit' ? two(D) : D) + '.'; if (o.month) x += words ? (x ? ' ' : '') + (o.month === 'long' ? MONTH[M] : MONTH[M].slice(0, 3)) : (o.month === '2-digit' ? two(M + 1) : M + 1) + (o.day || o.year ? '.' : ''); if (o.year) x += (words ? ' ' : '') + (o.year === '2-digit' ? two(d.getFullYear() % 100) : d.getFullYear()); if (x) p.push(x);
        if (o.hour) t.push(two(d.getHours())); if (o.minute) t.push(two(d.getMinutes())); if (o.second) t.push(two(d.getSeconds())); if (t.length) p.push(t.join(':')); return p.join(', '); };
    const opts = o => ({ locale: 'de', timeZone: 'Europe/Berlin', calendar: 'gregory', numberingSystem: 'latn', ...o }), all = { supportedLocalesOf: () => ['de'] };
    const I = {}; const add = (n, f) => { I[n] = Object.assign(function (l, o) { if (!(this instanceof I[n])) return new I[n](l, o); Object.assign(this, f(o || {})); this.resolvedOptions = () => opts(o); }, all); };
    add('NumberFormat', o => ({ format: x => num(x, o), formatToParts: x => [{ type: 'integer', value: num(x, o) }] })); add('DateTimeFormat', o => ({ format: d => date(d, o, 1), formatToParts: d => [{ type: 'literal', value: date(d, o, 1) }], formatRange: (a, b) => date(a, o, 1) + ' – ' + date(b, o, 1) }));
    add('Collator', o => ({ compare: (a, b) => { a = lower(a); b = lower(b); return a < b ? -1 : a > b ? 1 : 0; } })); add('PluralRules', o => ({ select: n => n === 1 ? 'one' : 'other' })); add('ListFormat', o => ({ format: l => { l = Array.from(l); return l.length < 2 ? l.join('') : l.slice(0, -1).join(', ') + (o.type === 'disjunction' ? ' oder ' : ' und ') + l[l.length - 1]; } }));
    const UNIT = { second: 'Sekunde Sekunden', minute: 'Minute Minuten', hour: 'Stunde Stunden', day: 'Tag Tagen', week: 'Woche Wochen', month: 'Monat Monaten', year: 'Jahr Jahren', quarter: 'Quartal Quartalen' }; add('RelativeTimeFormat', o => ({ format: (n, u) => (n < 0 ? 'vor ' : 'in ') + Math.abs(n) + ' ' + (UNIT[u.replace(/s$/, '')] || u + ' ' + u).split(' ')[Math.abs(n) === 1 ? 0 : 1] }));
    add('Segmenter', o => ({ segment: s => Array.from(s).map((x, i) => ({ segment: x, index: i, input: s, isWordLike: true })) })); add('DisplayNames', o => ({ of: x => x })); add('Locale', o => ({ language: 'de', baseName: 'de' })); I.getCanonicalLocales = l => [].concat(l || []);
    def(g, 'Intl', I); def(Number.prototype, 'toLocaleString', function (l, o) { return num(this, o); }); def(Date.prototype, 'toLocaleString', function (l, o) { return date(this, o, 3); }); def(Date.prototype, 'toLocaleDateString', function (l, o) { return date(this, o, 1); }); def(Date.prototype, 'toLocaleTimeString', function (l, o) { return date(this, o, 2); });
}

// ---------- Skripte ----------
const importmap = { imports: {} };
let waiting = 0;                                  // so viele Skripte lädt die Seite noch, bevor sie fertig ist
const kindOf = e => { const t = lower(attr(e, 'type') || '').split(';')[0].trim(); return !t || /^(text|application)\/(x-)?(java|ecma)script$/.test(t) ? 'classic' : t === 'module' ? 'module' : t === 'importmap' ? 'importmap' : ''; };
function runScript(e, code, name, module) {
    const old = doc.currentScript;
    doc.currentScript = module ? null : e;
    try { const r = H.run(code, name, module); if (module && r && r.then) r.then(noop, report); } catch (x) { report(x); }
    doc.currentScript = old;
}
function startScript(e, done) {                   // done: der nächste ist dran
    const src = attr(e, 'src'), kind = kindOf(e), next = done || noop;
    if (e._started || (src === null && !e._f)) return next();
    e._started = true;
    if (!kind || (kind === 'classic' && attr(e, 'nomodule') !== null)) return next();
    if (kind === 'importmap') { guard(() => Object.assign(importmap.imports, JSON.parse(e.textContent).imports)); return next(); }
    if (src === null) { runScript(e, e.textContent, location_.href, kind === 'module'); return next(); }
    const u = absolute(src);
    const end = ok => { waiting--; e.dispatchEvent(new Event(ok ? 'load' : 'error')); next(); };
    waiting++;
    if (kind === 'module' && !tracker(u)) { queue.push({ module: u, go() { runScript(e, 'import ' + JSON.stringify(u), location_.href + '#modul', true); end(true); } }); return; }
    request({ url: u, method: 'GET', script: true, fail: () => end(false), done(status, headers, data) { const ok = status >= 200 && status < 300 && !/html|json|image/.test(headers['content-type'] || ''); if (ok) runScript(e, data, u, false); end(ok); } });
}
g.__module = (base, name) => {                    // für import
    const m = importmap.imports;
    if (m[name]) return new URL(m[name], doc.baseURI).href;
    for (const k of Object.keys(m).sort((a, b) => b.length - a.length)) if (k.endsWith('/') && name.startsWith(k)) return new URL(m[k] + name.slice(k.length), doc.baseURI).href;
    if (!/^(\.{0,2}\/|https?:)/.test(name)) throw new TypeError('Failed to resolve module specifier "' + name + '"');
    const u = new URL(name, /^https?:/.test(base) ? base : doc.baseURI).href;
    if (location_.protocol === 'https:' && !/^https:/.test(u)) throw new TypeError('unsicher');
    return u;
};
const hidden_ = () => {                           // Regeln aus <style>, die etwas ein- oder ausblenden
    const rules = [];
    for (const s of select(doc, 'style', false)) {
        const css = (s.textContent + (s._sheet ? s._sheet.cssRules.map(r => r.cssText).join('\n') : '')).slice(0, 300000).replace(/\/\*[^]*?\*\//g, '');
        const re = /([^{}]*)([{}])/g;
        let m, head = [], skip = 0;
        while ((m = re.exec(css))) {
            if (m[2] === '}') { const h = head.pop(); if (h === '@') skip--; else if (h && !skip && /(^|;)\s*display\s*:/i.test(m[1])) { const v = parseStyle(m[1]).display; if (v && rules.length < 400) for (const x of h.split(/,(?![^(]*\))/)) try { const c = compile(x.trim()); rules.push({ c, w: c.groups[0].weight + (/!important/.test(v) ? 1e6 : 0), none: /^none/i.test(v) }); } catch (e) { } } }
            else { const h = m[1].slice(m[1].lastIndexOf(';') + 1).trim(); if (h[0] === '@' && !/^@(media\s*(\(|screen|all|only)|layer|supports)/i.test(h)) { head.push('@'); skip++; } else if (h[0] === '@' && /print|min-width|min-device/.test(h)) { head.push('@'); skip++; } else head.push(h[0] === '@' ? '' : h); }
        }
    }
    return rules.sort((a, b) => a.w - b.w);
};
let rules = null, rulesFor = -1;
function shownAs(e) {
    const own = attr(e, 'style'), d = own && /display/i.test(own) ? parseStyle(own).display : '';
    if (rulesFor !== version) { rules = hidden_(); rulesFor = version; }
    let none = attr(e, 'hidden') !== null;
    for (const r of rules) if (r.c.match(e)) { if (d && r.w < 1e6) break; none = r.none; if (d) return none ? 'none' : 'block'; }
    if (d) return d.replace(/\s*!important/, '');
    return none ? 'none' : BLOCK.has(e._tag) ? 'block' : 'inline';
}
const hidden = e => { for (; e && e.nodeType === 1; e = e._p) if (shownAs(e) === 'none') return true; return false; };

// ---------- Was die Uhr zeigt ----------
let live = [], reactKey = '';
const PLAIN = new Set('a abbr b bdi bdo br cite code data del dfn em i ins kbd label mark q s samp small span strong sub sup time u var wbr font'.split(' '));
function clicks(e) {
    if ((e._l && (e._l.click && e._l.click.length || e._l.mousedown && e._l.mousedown.length || e._l.pointerdown && e._l.pointerdown.length)) || (e._on && e._on.click) || e.$$click || e.__click || attr(e, 'onclick') !== null) return true;
    if (!reactKey) { for (const k in e) if (k.startsWith('__reactProps$')) { reactKey = k; break; } }
    const p = reactKey && e[reactKey];
    return !!(p && p.onClick);
}
const labelOf = e => (attr(e, 'aria-label') || attr(e, 'title') || attr(e, 'alt') || '').trim();
g.__page = () => {
    live = [];
    let out = '';
    const inside = n => { let r = ''; for (let c = (n._shadow || n)._f; c; c = c._n) if (c.nodeType === 3) r += c._d; else if (c.nodeType === 1 && !/^(script|style|svg|template|noscript)$/.test(c._tag)) r += inside(c) || (c._tag === 'img' && attr(c, 'alt')) || ''; return r; };
    const delegated = [g, doc, doc.documentElement, doc.body].some(n => n && n._l && n._l.click && n._l.click.length);
    const id = e => live.push(e) - 1;
    const children = (n, link) => { for (let c = n._f; c; c = c._n) one(c, link); };
    const one = (n, link) => {
        if (n.nodeType === 3) { out += escape(n._d); return; }
        if (n.nodeType !== 1) return;
        const t = n._tag;
        if (/^(script|style|template|noscript|head|svg|iframe|object|embed|canvas|video|audio|datalist|link|meta)$/.test(t)) return;
        if (t === 'dialog' && attr(n, 'open') === null && !n._l) return;
        if (shownAs(n) === 'none' || (attr(n, 'aria-hidden') === 'true' && !n._f)) return;
        const role = attr(n, 'role');
        if (t === 'br' || t === 'hr') { out += '<' + t + '>'; return; }
        if (t === 'img') { const src = attr(n, 'src') || attr(n, 'data-src') || ''; out += '<img src="' + quote(src) + '" alt="' + quote(attr(n, 'alt') || '') + '"' + (n.width ? ' width=' + n.width : '') + (n.height ? ' height=' + n.height : '') + '>'; return; }
        if (t === 'slot') { const a = n.assignedNodes(); if (a.length) a.forEach(c => one(c, link)); else children(n, link); return; }
        const off = attr(n, 'disabled') !== null;
        if (t === 'input' || t === 'textarea') {
            const type = n.type;
            if (type === 'hidden' || type === 'file' || off) { if (off && type !== 'hidden') out += '<p>' + escape(n.value) + '</p>'; return; }
            if (type === 'password') { out += '<p>Passwort: geht auf der Uhr nicht.</p>'; return; }
            if (/^(submit|button|reset|image)$/.test(type)) { out += '<button uhr=' + id(n) + '>' + escape(n.value || labelOf(n) || (type === 'reset' ? 'Zurücksetzen' : 'Absenden')) + '</button>'; return; }
            if (type === 'checkbox' || type === 'radio') { const l = n.labels[0]; out += '<button uhr=' + id(n) + '>' + (n.checked ? '[x] ' : '[  ] ') + escape((l && inside(l).trim() || labelOf(n) || n.name).slice(0, 60)) + '</button>'; return; }
            const l = n.placeholder || labelOf(n) || (n.labels[0] && inside(n.labels[0]).trim()) || n.name;
            out += '<input uhr=' + id(n) + ' value="' + quote(n.value) + '" placeholder="' + quote(l) + '">';
            return;
        }
        if (t === 'select') { if (off) return; const o = n.options, k = n.selectedIndex; out += '<button uhr=' + id(n) + ' wahl="' + quote(o.slice(0, 250).map(x => x.label.slice(0, 60)).join('\n')) + '">' + escape(k >= 0 ? o[k].label.slice(0, 50) : 'Auswählen') + '</button>'; return; }
        if (t === 'button' || (role === 'button' && !link) || t === 'summary') {
            const s = inside(n).trim() || labelOf(n) || (select(n, '[aria-label],[title]', true)[0] ? labelOf(select(n, '[aria-label],[title]', true)[0]) : '');
            if (off) { if (s) out += '<p>' + escape(s) + '</p>'; } else if (s) out += '<button uhr=' + id(n) + '>' + escape(s) + '</button>';
            return;
        }
        if (t === 'details' && attr(n, 'open') === null) { for (let c = n._f; c; c = c._n) if (c._tag === 'summary') one(c, link); return; }
        const href = t === 'a' ? attr(n, 'href') : null, own = !link && t !== 'body' && t !== 'html' && clicks(n);
        if (t === 'a' && !link && (href !== null || own)) {
            let special = own || href === null || /^(#|javascript:)/i.test(href);
            if (!special) for (let p = n._p; p && !special; p = p._p) special = p._l && p._l.click && p._l.click.length;
            if (special || delegated || reactKey) out += '<a href="uhr:' + id(n) + '">'; else out += '<a href="' + quote(absolute(href)) + '">';
            const before = out.length;
            if (n._shadow) children(n._shadow, true); else children(n, true);
            if (!out.slice(before).replace(/<[^>]*>/g, '').trim() && !/<img/.test(out.slice(before))) out += escape(labelOf(n));
            out += '</a>';
            return;
        }
        if (own && !select(n, 'a,button,input,select,textarea,[role=button]', true)[0]) {
            const s = inside(n).trim() || labelOf(n);
            if (s && s.length <= 200) { const b = !PLAIN.has(t); out += (b ? '<div>' : '') + '<a href="uhr:' + id(n) + '">' + escape(s) + '</a>' + (b ? '</div>' : ' '); return; }
        }
        const tag = t.includes('-') || t === 'form' || t === 'label' ? (PLAIN.has(t) ? 'span' : 'div') : t;
        out += '<' + tag + (t === 'main' || role === 'main' ? ' role=main' : '') + '>';
        if (n._shadow) children(n._shadow, link); else children(n, link);
        out += '</' + tag + '>';
    };
    const base = doc.baseURI;
    if (doc.body) one(doc.body, false);
    return '<title>' + escape(doc.title) + '</title><base href="' + quote(base) + '">' + out;
};
function fields(f, by) {                          // was ein Formular abschickt
    const l = [];
    for (const e of f.elements || select(f, 'input,select,textarea,button', false)) {
        const n = attr(e, 'name'), t = e.type;
        if (!n || attr(e, 'disabled') !== null || t === 'password' || t === 'file' || t === 'reset' || t === 'button') continue;
        if ((t === 'submit' || t === 'image') && e !== by) continue;
        if ((t === 'checkbox' || t === 'radio') && !e.checked) continue;
        if (e._tag === 'select') e.options.filter(o => o.selected).forEach(o => l.push([n, o.value])); else l.push([n, e.value]);
    }
    return l;
}
function sendForm(f, by) {
    if (select(f, 'input[type=password]', true)[0]) { notice = 'Mit einem Passwort anmelden geht auf der Uhr nicht.'; return; }
    const data = String(new URLSearchParams(fields(f, by))), to = new URL((by && attr(by, 'formaction')) || attr(f, 'action') || location_.href, doc.baseURI), post = lower((by && attr(by, 'formmethod')) || f.method) === 'post';
    if (!PORT[to.protocol]) return;
    if (post && location_.protocol === 'https:' && to.protocol !== 'https:') { notice = 'Nicht gesendet: Die Seite würde die Eingabe unverschlüsselt verschicken.'; return; }
    if (post) go(to.href, data || '='); else { to.search = data; go(to.href); }
}
function submit(f, by) { if (f.dispatchEvent(new g.SubmitEvent('submit', { bubbles: true, cancelable: true, submitter: by }))) sendForm(f, by); }
function press(e, finger) {                       // antippen, mit allem, was sonst der Browser selbst tut
    if (attr(e, 'disabled') !== null) return;
    const o = { bubbles: true, cancelable: true, composed: true, view: g, detail: 1 };
    if (finger) { for (const [C, t] of [[PointerEvent, 'pointerdown'], [MouseEvent, 'mousedown']]) e.dispatchEvent(new C(t, o)); e.focus(); for (const [C, t] of [[PointerEvent, 'pointerup'], [MouseEvent, 'mouseup']]) e.dispatchEvent(new C(t, o)); }
    const type = e._tag === 'input' ? e.type : '', box = type === 'checkbox' || type === 'radio', was = box && e.checked;
    if (box) Object.getOwnPropertyDescriptor(TAGS.input.prototype, 'checked').set.call(e, type === 'radio' ? true : !was);
    if (!e.dispatchEvent(new PointerEvent('click', o))) { if (box) Object.getOwnPropertyDescriptor(TAGS.input.prototype, 'checked').set.call(e, was); return; }
    if (box) { if (e.checked !== was) { e.dispatchEvent(new Event('input', { bubbles: true })); e.dispatchEvent(new Event('change', { bubbles: true })); } return; }
    for (let n = e; n && n.nodeType === 1; n = n._p) {
        if (n._tag === 'a' && attr(n, 'href') !== null) { go(attr(n, 'href')); return; }
        if ((n._tag === 'button' || n._tag === 'input') && attr(n, 'disabled') === null) { const f = formOf(n), t = n.type; if (f && (t === 'submit' || t === 'image')) submit(f, n); else if (f && t === 'reset') f.reset(); return; }
        if (n._tag === 'summary' && n._p && n._p._tag === 'details') { n._p.open = !n._p.open; n._p.dispatchEvent(new Event('toggle')); return; }
        if (n._tag === 'label') { const c = n.control; if (c && c !== e && !c.contains(e)) press(c, false); return; }
    }
}
g.__act = (n, kind, value) => {
    const e = live[n];
    notice = ''; nav = null; idle = 0;
    if (!e || !e.isConnected) return;
    if (kind === 0) return press(e, true);
    e.focus();
    if (kind === 2) e.selectedIndex = +value;
    else {
        Object.getOwnPropertyDescriptor(TAGS[e._tag].prototype, 'value').set.call(e, value);       // an der Seite vorbei, sonst merkt React nichts
        e.dispatchEvent(new KeyboardEvent('keydown', { bubbles: true, cancelable: true, key: value.slice(-1) }));
    }
    e.dispatchEvent(new InputEvent('input', { bubbles: true, data: kind === 2 ? null : value, inputType: 'insertText' }));
    if (kind === 1) e.dispatchEvent(new KeyboardEvent('keyup', { bubbles: true, key: value.slice(-1) }));
    e.dispatchEvent(new Event('change', { bubbles: true }));
    if (kind === 2 || e._tag === 'textarea') return;
    const f = formOf(e);                          // ein einziges Feld, zum Beispiel eine Suche: gleich abschicken
    if (f && fieldsOf(f) > 1) return;
    timer(() => {
        if (!e.isConnected) return;
        const k = { bubbles: true, cancelable: true, composed: true, key: 'Enter', code: 'Enter', keyCode: 13, which: 13 };
        const ok = e.dispatchEvent(new KeyboardEvent('keydown', k)) && e.dispatchEvent(new KeyboardEvent('keypress', k));
        e.dispatchEvent(new KeyboardEvent('keyup', k));
        if (ok && f && value) { const b = select(f, 'button,input[type=submit],input[type=image]', false).find(b => b.type === 'submit' || b.type === 'image'); if (b) press(b, false); else submit(f, null); }
    }, 0, [], false);
};
const fieldsOf = f => (f.elements || []).filter(e => (e._tag === 'input' && !/^(hidden|submit|button|reset|image|checkbox|radio|file)$/.test(e.type)) || e._tag === 'textarea').length;

// ---------- Ablauf ----------
g.__start = (html, address) => {
    location_ = new URL(address); states[0] = { url: location_.href, state: null }; def(g, 'origin', location_.origin);
    doc = new Document(); def(g, 'document', doc);
    build(doc, H.tokens(html), true);
    const all = doc.scripts, first = [], later = [];
    for (const s of all) (attr(s, 'src') !== null && kindOf(s) === 'classic' && (attr(s, 'defer') !== null || attr(s, 'async') !== null) || kindOf(s) === 'module' ? later : first).push(s);
    const chain = (l, done) => { let i = 0; const next = () => { if (nav) return; if (i < l.length) { const s = l[i++]; s.isConnected ? setTimeout(() => startScript(s, next), 0) : next(); } else done(); }; next(); };
    chain(first, () => { doc.readyState = 'interactive'; doc.dispatchEvent(new Event('readystatechange')); chain(later, () => {
        doc.dispatchEvent(new Event('DOMContentLoaded', { bubbles: true }));
        const end = () => { if (waiting > 0 && end.n++ < 200) return timer(end, 20, [], false), depth = 0; loaded = true; doc.readyState = 'complete'; doc.dispatchEvent(new Event('readystatechange')); g.dispatchEvent(new Event('load')); g.dispatchEvent(new g.PageTransitionEvent('pageshow')); };
        end.n = 0; setTimeout(end, 0);
    }); });
};
// Der nächste Schritt: ein Auftrag fürs Netz (als Objekt), true = etwas getan, false = die Seite ist zur Ruhe gekommen
g.__step = () => {
    if (nav) return false;
    still = Math.max(still + calls * 0.005, now() - start); calls = 0;
    let due = false;
    const t = now();
    for (const x of timers.values()) if (x.at <= t && x.depth < 9) { due = true; break; }
    if (due && fire(true)) return true;
    while (queue.length) { const o = queue.shift(); idle = 0; if (o.signal && o.signal.aborted) continue; if (o.go) { guard(o.go); return true; } return o; }
    return fire();
};
g.__nav = () => nav; g.__notice = () => { const n = notice; notice = ''; return n; }; g.__url = () => location_.href; g.__version = () => version;
def(g, '__report', report);
g.__live = () => live.length;
for (const k of ['__page', '__act', '__start', '__step', '__nav', '__notice', '__url', '__version', '__module', '__report', '__live']) { H[k.slice(2)] = g[k]; delete g[k]; }
})
