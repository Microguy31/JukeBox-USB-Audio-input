// =====================================================================
//  Sélecteur de source du jukebox : MPD et les entrées du module USB
//  RP2350 (JukeBoxInput). Parle à jbi.php, relais vers le service jbi.
//
//  Dans la page :
//      <div id="jbi-sources"></div>
//      <script src="jbi_sources.js"></script>
//  Le sélecteur reste caché tant que jbi.php ne répond pas « ok »
//  (machine sans module ni service).
//
//  Un appui sur une source la choisit ; la pastille « Auto / Manuel »
//  bascule le mode du module. Point vert : signal présent. Source grisée :
//  pas choisissable pour l'instant (pas de signal, en mode auto).
//
//  Autre conteneur ou autre adresse : JbiSources.mount(élément, { url: '…' }).
// =====================================================================
(function () {
    'use strict';

    const CSS = `
.jbi { display: flex; flex-direction: column; align-items: center; gap: 6px; width: 100%; }
.jbi[hidden] { display: none; }
.jbi-row { display: flex; flex-wrap: wrap; justify-content: center; align-items: center; gap: 8px; }
.jbi-src, .jbi-mode { font: inherit; font-size: clamp(13px, 2.2vh, 18px); line-height: 1.2; border-radius: 16px;
    padding: 5px 12px; border: 1px solid #333; background: #1e1e1e; color: #ccc; cursor: pointer;
    display: inline-flex; align-items: center; gap: 6px; white-space: nowrap; -webkit-tap-highlight-color: transparent; }
.jbi-src:active, .jbi-mode:active { transform: scale(0.95); }
.jbi-dot { width: 7px; height: 7px; border-radius: 50%; background: #444; flex: 0 0 auto; }
.jbi-src.on .jbi-dot { background: #1db954; }
.jbi-src.active { background: #1db954; border-color: #1db954; color: #fff; }
.jbi-src.active .jbi-dot { background: #fff; }
.jbi-src.off { opacity: .35; cursor: default; }
.jbi-src.off:active { transform: none; }
.jbi-src.pending { border-color: #2f8cff; animation: jbi-pulse .9s ease-in-out infinite; }
@keyframes jbi-pulse { 50% { box-shadow: 0 0 10px #2f8cff; } }
.jbi-mode { background: none; color: #777; font-size: clamp(11px, 1.8vh, 15px); padding: 4px 10px; }
.jbi-info { font-size: clamp(11px, 1.8vh, 15px); color: #888; min-height: 1.3em; text-align: center; }
.jbi-info .warn { color: #ff9800; }
.jbi-info .err { color: #e53935; }
`;

    // 44100 -> « 44,1 kHz », 48000 -> « 48 kHz »
    function rateText(hz) {
        if (!hz) return '';
        const k = hz / 1000;
        return (Number.isInteger(k) ? String(k) : k.toFixed(1).replace('.', ',')) + ' kHz';
    }

    function esc(s) {
        return String(s).replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
    }

    function mount(root, opts) {
        opts = Object.assign({ url: 'jbi.php', period: 3000, fetch: (u, o) => window.fetch(u, o) }, opts || {});
        if (!document.getElementById('jbi-css')) {
            const st = document.createElement('style');
            st.id = 'jbi-css';
            st.textContent = CSS;
            document.head.appendChild(st);
        }
        root.classList.add('jbi');
        root.hidden = true;
        root.innerHTML = '<div class="jbi-row"></div><div class="jbi-info"></div>';
        const row = root.firstChild, info = root.lastChild;
        let state = null;       // dernier état du service
        let pending = null;     // { id, until } : choix en attente de confirmation
        let flash = null;       // { text, cls, until } : message passager (refus, explication)
        let timer = null, drawn = '';

        function get(query) {
            return opts.fetch(opts.url + (query ? '?' + query : ''), { cache: 'no-store' }).then(r => r.json());
        }

        function infoHtml() {
            const now = Date.now();
            if (flash && flash.until > now) return `<span class="${flash.cls}">${esc(flash.text)}</span>`;
            const cam = state.camilladsp || {};
            if (cam.error) return `<span class="err">CamillaDSP : ${esc(cam.error.slice(0, 90))}</span>`;
            if (state.active === 'mpd' || !state.active) return '';
            const mod = state.module || {};
            if (!mod.connected) return '<span class="warn">Module non connecté</span>';
            const f = state.format || {};
            if (!f.rate) return 'Pas de signal';
            const parts = [rateText(f.rate) + (f.source_rate && f.source_rate !== f.rate
                ? ` (reçu en ${rateText(f.source_rate)})` : '')];
            if (f.pcm === false) parts.push('<span class="warn">flux non PCM (Dolby, DTS ?)</span>');
            else if (f.live === false) parts.push('<span class="warn">CamillaDSP n\'écoute pas</span>');
            if (f.quiet) parts.push('<span class="warn">son très faible</span>');
            return parts.join(' · ');
        }

        function render() {
            if (!state || !state.ok) {
                root.hidden = true;
                return;
            }
            root.hidden = false;
            const connected = !!(state.module && state.module.connected);
            const chips = (state.sources || []).map(s => {
                const cls = ['jbi-src'];
                const isMpd = s.id === 'mpd';
                if (s.id === state.active) cls.push('active');
                if (isMpd ? state.mpd === 'play' : s.on) cls.push('on');
                if (!isMpd && (!connected || !s.available)) cls.push('off');
                if (pending && pending.id === s.id) cls.push('pending');
                const title = isMpd ? 'Musique du jukebox (MPD)'
                    : !connected ? 'Module non connecté'
                    : !s.available ? 'Pas de signal (mode auto)' : (s.on ? 'Signal présent' : 'Pas de signal');
                return `<button type="button" class="${cls.join(' ')}" data-id="${esc(s.id)}" title="${esc(title)}"`
                    + ` aria-pressed="${s.id === state.active}"><span class="jbi-dot"></span>${esc(s.label)}</button>`;
            });
            if (connected && state.mode) {
                const manual = state.mode === 'manual';
                chips.push(`<button type="button" class="jbi-mode" data-mode="${manual ? 'auto' : 'manual'}"`
                    + ` title="Mode du module : appuyer pour passer en ${manual ? 'automatique' : 'manuel'}">`
                    + `${manual ? 'Manuel' : 'Auto'}</button>`);
            }
            const html = chips.join('');
            if (html !== drawn) {           // pas de reconstruction inutile (appui en cours)
                row.innerHTML = html;
                drawn = html;
            }
            info.innerHTML = infoHtml();
        }

        function schedule(ms) {
            clearTimeout(timer);
            timer = setTimeout(refresh, ms || (document.hidden ? 15000 : opts.period));
        }

        function refresh() {
            clearTimeout(timer);
            get('').then(d => { state = d; }, () => { state = null; }).then(() => {
                if (pending && ((state && state.active === pending.id) || Date.now() > pending.until)) pending = null;
                render();
                schedule(pending ? 400 : 0);
            });
        }

        function showError(text, cls) {
            flash = { text: text, cls: cls || 'err', until: Date.now() + 4000 };
            render();
            setTimeout(render, 4100);
        }

        function ask(query) {
            return get(query).then(d => {
                if (!d.ok) throw new Error(d.error || 'refusé');
                return d;
            });
        }

        row.addEventListener('click', ev => {
            const b = ev.target.closest('button');
            if (!b || !state) return;
            if (b.dataset.mode) {
                ask('mode=' + encodeURIComponent(b.dataset.mode))
                    .catch(e => showError(e.message)).then(() => schedule(300));
                return;
            }
            const id = b.dataset.id;
            if (b.classList.contains('off')) {          // pas de bulle d'aide au doigt : on explique ici
                showError(`${b.textContent} : ${b.title.charAt(0).toLowerCase()}${b.title.slice(1)}`, 'warn');
                return;
            }
            if (id === state.active || pending) return;
            pending = { id: id, until: Date.now() + 3000 };
            render();
            ask('select=' + encodeURIComponent(id))
                .then(d => { if (d.sources) state = d; })
                .catch(e => { pending = null; showError(e.message); })
                .then(() => {
                    if (pending && state && state.active === pending.id) pending = null;
                    render();
                    schedule(pending ? 400 : 0);
                });
        });

        document.addEventListener('visibilitychange', () => { if (!document.hidden) refresh(); });
        refresh();
        return { refresh: refresh };
    }

    window.JbiSources = { mount: mount, rateText: rateText };
    function auto() {
        const el = document.getElementById('jbi-sources');
        if (el && !el.classList.contains('jbi')) mount(el);
    }
    if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', auto);
    else auto();
})();
