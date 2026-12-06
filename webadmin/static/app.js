(() => {
    "use strict";

    const TOKEN_KEY = "toc_webadmin_token";
    const MAX_TERMINAL_CHARS = 250000;
    const ISSUE_PAGE_SIZE = 50;
    // Views that cannot show anything without the admin token. Hidden while
    // locked, and not reachable by hash either, so a stale #host bookmark
    // lands on the overview rather than an empty page.
    const ADMIN_VIEWS = new Set(["accounts", "players", "console", "logins", "chat", "oracle", "dungeons", "logs", "host", "operations"]);

    const VIEW_NAMES = new Set([
        "overview", "characters", "board", "help", "profile", "accounts", "world", "areas", "players", "gear", "leveling", "routes", "changes", "records", "console", "logins", "chat", "oracle", "dungeons", "logs", "host", "operations",
    ]);
    const SVG_NS = "http://www.w3.org/2000/svg";

    const state = {
        view: "overview",
        token: "",
        authenticated: false,
        config: null,
        stats: null,
        areaHealth: null,
        areas: [],
        world: { type: "mobs", page: 1, pageSize: 50, query: "", total: 0, loading: false },
        issues: { page: 1, severity: "all", query: "" },
        terminal: { socket: null, connected: false, failed: false, secretInput: false, history: [], historyIndex: 0 },
        logs: { socket: null, shouldReconnect: false, reconnectTimer: null, page: 1, total: 0 },
        operations: { status: null, backups: [], showAllBackups: false, events: [], page: 1 },
        hostActions: { snapshot: null, timer: null },
        loginsPage: 1,
        loginsTotal: 0,
        host: { status: null, resourceSamples: [], monitorTimer: null, monitorLoading: false },
        map: { data: null, scale: 1, x: 0, y: 0, dragging: false, startX: 0, startY: 0 },
    };

    const byId = (id) => document.getElementById(id);
    const all = (selector, root = document) => Array.from(root.querySelectorAll(selector));

    function node(tag, options = {}, children = []) {
        const element = document.createElement(tag);
        if (options.className) element.className = options.className;
        if (options.text !== undefined) element.textContent = String(options.text);
        if (options.attrs) {
            Object.entries(options.attrs).forEach(([name, value]) => {
                if (value !== null && value !== undefined) element.setAttribute(name, String(value));
            });
        }
        for (const child of children) {
            if (child === null || child === undefined) continue;
            element.append(child instanceof Node ? child : document.createTextNode(String(child)));
        }
        return element;
    }

    function svgNode(tag, attrs = {}) {
        const element = document.createElementNS(SVG_NS, tag);
        Object.entries(attrs).forEach(([name, value]) => element.setAttribute(name, String(value)));
        return element;
    }

    function formatNumber(value) {
        const parsed = Number(value);
        return Number.isFinite(parsed) ? parsed.toLocaleString() : "-";
    }

    function formatBytes(value) {
        const bytes = Number(value || 0);
        if (bytes < 1024) return `${bytes} B`;
        if (bytes < 1024 ** 2) return `${(bytes / 1024).toFixed(1)} KB`;
        if (bytes < 1024 ** 3) return `${(bytes / 1024 ** 2).toFixed(1)} MB`;
        return `${(bytes / 1024 ** 3).toFixed(1)} GB`;
    }

    function formatRate(value) {
        if (value === null || value === undefined) return "Sampling";
        const rate = Number(value);
        return Number.isFinite(rate) && rate >= 0 ? `${formatBytes(rate)}/s` : "Sampling";
    }

    function formatRelativeTime(value) {
        const timestamp = Number(value);
        if (!Number.isFinite(timestamp) || timestamp <= 0) return "Never";
        const elapsed = Math.max(0, Math.floor(Date.now() / 1000 - timestamp));
        if (elapsed < 10) return "Just now";
        const relative = (amount, unit) => `${amount} ${unit}${amount === 1 ? "" : "s"} ago`;
        if (elapsed < 60) return relative(elapsed, "second");
        if (elapsed < 3600) return relative(Math.floor(elapsed / 60), "minute");
        if (elapsed < 86400) return relative(Math.floor(elapsed / 3600), "hour");
        return relative(Math.floor(elapsed / 86400), "day");
    }

    function formatDuration(value) {
        let seconds = Math.max(0, Math.floor(Number(value) || 0));
        const days = Math.floor(seconds / 86400);
        seconds %= 86400;
        const hours = Math.floor(seconds / 3600);
        seconds %= 3600;
        const minutes = Math.floor(seconds / 60);
        if (days) return `${days}d ${hours}h`;
        if (hours) return `${hours}h ${minutes}m`;
        return `${minutes}m`;
    }

    function stripMudColor(value) {
        return String(value ?? "").replace(/\{[A-Za-z0-9]/g, "");
    }

    function displayValue(value) {
        if (value === null || value === undefined || value === "") return "-";
        if (Array.isArray(value)) return value.length ? value.map(displayValue).join(", ") : "-";
        if (typeof value === "object") {
            return Object.entries(value).map(([key, item]) => `${key}: ${displayValue(item)}`).join("; ");
        }
        if (typeof value === "boolean") return value ? "Yes" : "No";
        return stripMudColor(value);
    }

    function toast(message, type = "info") {
        const item = node("div", { className: `toast ${type}`, text: message });
        byId("toast-region").append(item);
        window.setTimeout(() => item.remove(), 5000);
    }

    class ApiError extends Error {
        constructor(message, status, detail = null) {
            super(message);
            this.name = "ApiError";
            this.status = status;
            this.detail = detail;
        }
    }

    function detailMessage(detail, fallback) {
        if (typeof detail === "string" && detail.trim()) return detail;
        if (detail && typeof detail === "object") {
            if (typeof detail.message === "string") return detail.message;
            try {
                return JSON.stringify(detail);
            } catch (_) {
                return fallback;
            }
        }
        return fallback;
    }

    async function request(path, options = {}) {
        const headers = new Headers(options.headers || {});
        if (options.auth && state.token) headers.set("X-Admin-Token", state.token);
        if (options.body !== undefined && !(options.body instanceof FormData)) {
            headers.set("Content-Type", "application/json");
        }

        let response;
        try {
            response = await fetch(path, {
                method: options.method || "GET",
                headers,
                body: options.body === undefined
                    ? undefined
                    : options.body instanceof FormData ? options.body : JSON.stringify(options.body),
                signal: options.signal,
            });
        } catch (error) {
            throw new ApiError(`Network request failed: ${error.message}`, 0);
        }

        const contentType = response.headers.get("content-type") || "";
        let data = null;
        if (response.status !== 204) {
            if (contentType.includes("application/json")) {
                try {
                    data = await response.json();
                } catch (_) {
                    data = null;
                }
            } else {
                data = await response.text();
            }
        }

        if (!response.ok) {
            const detail = data && typeof data === "object" && "detail" in data ? data.detail : data;
            throw new ApiError(detailMessage(detail, `Request failed with HTTP ${response.status}`), response.status, detail);
        }
        return { data, response };
    }

    async function api(path, options = {}) {
        return (await request(path, options)).data;
    }

    function loadSavedToken() {
        const sessionToken = sessionStorage.getItem(TOKEN_KEY) || "";
        const rememberedToken = localStorage.getItem(TOKEN_KEY) || "";
        state.token = sessionToken || rememberedToken;
        byId("auth-remember").checked = Boolean(rememberedToken);
    }

    function saveToken(token, remember) {
        state.token = token.trim();
        sessionStorage.removeItem(TOKEN_KEY);
        localStorage.removeItem(TOKEN_KEY);
        if (state.token) {
            (remember ? localStorage : sessionStorage).setItem(TOKEN_KEY, state.token);
        }
    }

    function setAuthenticated(value) {
        state.authenticated = Boolean(value);
        document.body.classList.toggle("admin-unlocked", state.authenticated);
        byId("auth-dot").className = `status-dot ${value ? "status-unlocked" : "status-locked"}`;
        byId("auth-label").textContent = value ? "Admin unlocked" : "Admin login";
        byId("topbar-eyebrow").textContent = value ? "Operations console" : "Times of Chaos";
        byId("runtime-auth").textContent = value
            ? "Authenticated"
            : state.config?.admin_token_configured ? "Locked" : "Disabled";
        byId("players-lock-note").textContent = value ? "Authenticated" : "Admin token required";
        byId("operations-lock-note").textContent = value ? "Authenticated" : "Admin token required";
        byId("host-lock-note").textContent = value ? "Authenticated - read only" : "Admin token required";
        if (!value) {
            clearProtectedOperations();
            if (ADMIN_VIEWS.has(state.view)) navigate("overview");
        }
        const opsBar = byId("ops-hub-bar");
        if (opsBar) opsBar.hidden = !(OPS_HUB_VIEWS.has(state.view) && state.authenticated);
        document.dispatchEvent(new CustomEvent("toc:auth-changed", { detail: { authenticated: state.authenticated } }));
    }

    async function validateToken(silent = false) {
        try {
            await api("/api/auth/check", { auth: Boolean(state.token) });
            setAuthenticated(true);
            return true;
        } catch (error) {
            setAuthenticated(false);
            if (!silent && error.status !== 403) toast(error.message, "error");
            return false;
        }
    }

    async function unlockLocalAdmin() {
        if (!state.config?.local_admin_unlock) return false;
        try {
            await api("/api/auth/local", { method: "POST" });
            return await validateToken(true);
        } catch (_error) {
            setAuthenticated(false);
            return false;
        }
    }

    async function ensureAuth() {
        if (state.authenticated) return true;
        if (await validateToken(true)) return true;
        if (await unlockLocalAdmin()) return true;
        openAuthDialog();
        return false;
    }

    function openAuthDialog() {
        const dialog = byId("auth-dialog");
        byId("auth-token").value = state.token;
        byId("auth-error").textContent = state.config?.admin_token_configured === false
            ? "WEB_ADMIN_TOKEN is not configured on the server."
            : "";
        if (!dialog.open) dialog.showModal();
        window.setTimeout(() => byId("auth-token").focus(), 0);
    }

    async function submitAuth(event) {
        event.preventDefault();
        if (event.submitter?.value === "cancel") {
            byId("auth-dialog").close("cancel");
            return;
        }
        const token = byId("auth-token").value.trim();
        const remember = byId("auth-remember").checked;
        const submit = byId("auth-submit");
        submit.disabled = true;
        byId("auth-error").textContent = "";
        saveToken(token, remember);
        const valid = await validateToken(true);
        submit.disabled = false;
        if (!valid) {
            byId("auth-error").textContent = state.config?.admin_token_configured === false
                ? "Admin operations are disabled until WEB_ADMIN_TOKEN is configured."
                : "The token was rejected.";
            return;
        }
        byId("auth-dialog").close();
        toast("Admin access unlocked.", "success");
        await refreshCurrentView();
    }

    async function clearAuth() {
        try {
            await api("/api/auth/logout", { method: "POST" });
        } catch (_error) {
            // Local cookie cleanup is best effort; browser token storage is cleared below.
        }
        saveToken("", false);
        setAuthenticated(false);
        stopLogs();
        byId("auth-token").value = "";
        byId("auth-dialog").close();
        toast("Admin access locked.", "success");
    }

    function closeNavigation() {
        document.body.classList.remove("nav-open");
    }

    const WORLD_HUB_VIEWS = new Set(["world", "areas", "gear", "leveling", "routes", "changes", "records"]);
    const OPS_HUB_VIEWS = new Set(["players", "console", "logins", "chat", "oracle", "dungeons", "logs", "host", "operations"]);

    function navigate(view, updateHash = true) {
        if (!VIEW_NAMES.has(view)) view = "overview";
        if (ADMIN_VIEWS.has(view) && !state.authenticated) view = "overview";
        const viewChanged = state.view !== view;
        if (state.view === "logs" && view !== "logs") stopLogs();
        if (state.view === "host" && view !== "host") stopHostMonitor();
        state.view = view;
        all(".view").forEach((item) => item.classList.toggle("is-active", item.id === `${view}-view`));
        all(".nav-item").forEach((item) => {
            const v = item.dataset.view;
            const activeNav = v === view
                || (item.dataset.hub === "world" && WORLD_HUB_VIEWS.has(view))
                || (item.dataset.hub === "ops" && OPS_HUB_VIEWS.has(view));
            item.classList.toggle("is-active", activeNav);
        });
        all(".portal-hub-tab").forEach((tab) => {
            if (tab.dataset.view) tab.classList.toggle("is-active", tab.dataset.view === view);
        });
        const worldBar = byId("world-hub-bar");
        if (worldBar) worldBar.hidden = !WORLD_HUB_VIEWS.has(view);
        const opsBar = byId("ops-hub-bar");
        if (opsBar) opsBar.hidden = !(OPS_HUB_VIEWS.has(view) && state.authenticated);
        const active = byId(`${view}-view`);
        byId("page-title").textContent = active?.dataset.title || "Web Admin";
        closeNavigation();
        if (viewChanged) window.scrollTo({ top: 0, left: 0, behavior: "auto" });
        if (updateHash && location.hash !== `#${view}`) history.replaceState(null, "", `#${view}`);
        void loadView(view);
        document.dispatchEvent(new CustomEvent("toc:view-changed", { detail: { view: state.view } }));
    }

    let oracleWired = false;
    async function loadOracle() {
        if (!await ensureAuth()) return;
        if (!oracleWired) {
            oracleWired = true;
            byId("oracle-refresh").addEventListener("click", () => void loadOracle());
        }
        let data;
        try {
            data = await api("/api/oracle?limit=100", { auth: true });
        } catch (error) {
            byId("oracle-totals").textContent = error.message;
            return;
        }
        byId("oracle-updated").textContent = `Updated ${new Date().toLocaleTimeString()}`;
        byId("oracle-status").textContent = data.enabled ? "Enabled" : "Disabled";
        const t = data.totals || { chats: 0, tokens: 0, cost: 0 };
        byId("oracle-totals").textContent =
            `${formatNumber(t.chats)} chats · ${formatNumber(t.tokens)} tokens · $${(t.cost || 0).toFixed(4)} total · ${formatNumber(t.cached || 0)} cached`
            + ` · today $${(data.spent_today || 0).toFixed(4)} / $${(data.daily_cap || 0).toFixed(2)} cap`;
        const pbody = byId("oracle-players").querySelector("tbody");
        const players = data.per_player || [];
        pbody.replaceChildren(...(players.length ? players.map((p) => node("tr", {}, [
            node("td", { text: p.player }),
            node("td", { text: formatNumber(p.chats) }),
            node("td", { text: formatNumber(p.tokens) }),
            node("td", { text: `$${(p.cost || 0).toFixed(4)}` }),
        ])) : [node("tr", {}, [node("td", { className: "empty-state", text: "No questions yet.", attrs: { colspan: 4 } })])]));
        const cbody = byId("oracle-calls").querySelector("tbody");
        const calls = data.calls || [];
        cbody.replaceChildren(...(calls.length ? calls.map((c) => node("tr", {}, [
            node("td", { text: new Date(c.time * 1000).toLocaleString() }),
            node("td", { text: c.player }),
            node("td", { text: c.question }),
            node("td", { text: c.off_topic ? "(off-topic — refused)" : (c.cached ? c.answer + " (cached)" : c.answer) }),
            node("td", { text: formatNumber(c.tokens) }),
            node("td", { text: `$${(c.cost || 0).toFixed(5)}` }),
        ])) : [node("tr", {}, [node("td", { className: "empty-state", text: "No questions yet.", attrs: { colspan: 6 } })])]));
    }

    // Dungeons (phase 3b): the switch, open runs by serial, recent runs,
    // tuning defaults beside the live overrides, and the report tool's
    // flags and drift on demand. Read-only.
    let dungeonsWired = false;
    function emptyRow(text, span) {
        return node("tr", {}, [node("td", { className: "empty-state", text, attrs: { colspan: span } })]);
    }
    // A run at a Nightmare tier (its journal's "tier <id> <n>" line, or
    // "mode=nightmare tier=<n>" in its end row) reads "nightmare <n>".
    function dungeonModeLabel(mode, tier) {
        const n = Number(tier) || 0;
        return n > 0 ? `nightmare ${n}` : mode;
    }
    async function loadDungeons() {
        if (!await ensureAuth()) return;
        if (!dungeonsWired) {
            dungeonsWired = true;
            byId("dungeons-refresh").addEventListener("click", () => void loadDungeons());
            byId("dungeons-report-run").addEventListener("click", () => void loadDungeonReport());
        }
        let data;
        try {
            data = await api("/api/dungeons?limit=50", { auth: true });
        } catch (error) {
            byId("dungeons-today").textContent = error.message;
            return;
        }
        byId("dungeons-updated").textContent = `Updated ${new Date().toLocaleTimeString()}`;
        byId("dungeons-switch").textContent = data.switch.open ? "Open to players" : "Closed (DUNGEON ON opens them)";
        const today = data.today || {};
        const reasons = Object.entries(today.reasons_today || {}).map(([k, v]) => `${k} ${v}`).join(", ");
        byId("dungeons-today").textContent =
            `Today: ${formatNumber(today.starts_today || 0)} started, ${formatNumber(today.ends_today || 0)} ended` +
            (reasons ? ` (${reasons})` : "") + (data.journal.next ? ` · next run #${data.journal.next}` : "");
        const open = data.journal.open || [];
        byId("dungeons-open").querySelector("tbody").replaceChildren(...(open.length ? open.map((r) => node("tr", {}, [
            node("td", { text: `#${r.run}${r.test ? " (test)" : ""}` }),
            node("td", { text: new Date(r.started * 1000).toLocaleString() }),
            node("td", { text: dungeonModeLabel(r.mode || "?", r.tier) }),
            node("td", { text: r.theme || "?" }),
            node("td", { text: String(r.level) }),
            node("td", { text: String(r.floors) }),
            node("td", { text: (r.members || []).map((s) => `#${s}`).join(", ") }),
        ])) : [emptyRow("No runs open.", 7)]));
        const recent = data.recent || [];
        byId("dungeons-recent").querySelector("tbody").replaceChildren(...(recent.length ? recent.map((r) => node("tr", {}, [
            node("td", { text: new Date(r.time * 1000).toLocaleString() }),
            node("td", { text: `#${r.run}` }),
            node("td", { text: r.reason }),
            node("td", { text: dungeonModeLabel(r.mode || "normal", r.tier) }),
            node("td", { text: r.theme || "crypt" }),
            node("td", { text: r.level }),
            node("td", { text: r.floors }),
            node("td", { text: r.secs ? (Number(r.secs) / 60).toFixed(1) : "" }),
            node("td", { text: r.xp }),
            node("td", { text: r.qp }),
            node("td", { text: r.party }),
        ])) : [emptyRow("No finished runs in the log.", 11)]));
        const tuning = data.tuning || { rows: [] };
        byId("dungeons-tuning-note").textContent =
            `tuning.dat version ${tuning.version || "?"}; ` +
            (tuning.live_file ? `tuning.live.dat version ${tuning.live_version || "?"}, ${tuning.overrides} override(s)` : "no live overrides");
        byId("dungeons-tuning").querySelector("tbody").replaceChildren(...(tuning.rows.length ? tuning.rows.map((r) => node("tr", {}, [
            node("td", { text: r.key + (r.unknown ? " (not a default: dropped)" : "") }),
            node("td", { text: r.default ?? "" }),
            node("td", { text: r.live ?? "" }),
        ])) : [emptyRow("No tuning file.", 3)]));
        const top = [];
        for (const board of data.leaderboards || []) {
            for (const e of board.entries) top.push(node("tr", {}, [
                node("td", { text: board.key }),
                node("td", { text: `#${e.place}` }),
                node("td", { text: e.name || "" }),
                node("td", { text: e.class }),
                node("td", { text: String(e.level) }),
                node("td", { text: e.tier ? String(e.tier) : "" }),
                node("td", { text: recordTime(e.secs) }),
                node("td", { text: e.date }),
            ]));
        }
        byId("dungeons-top").querySelector("tbody").replaceChildren(...(top.length ? top : [emptyRow("Nobody has posted a clear yet.", 8)]));
    }

    // The dungeon leaderboards (DUNGEON TOP). Public: everyone sees class,
    // level, time, tier and date; the names come back only for staff, as
    // the public site names no player.
    function recordTime(secs) {
        const s = Number(secs) || 0;
        return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, "0")}`;
    }
    async function loadRecords() {
        let data;
        try {
            data = await api("/api/dungeons/top", { auth: true });
        } catch (error) {
            byId("records-results").replaceChildren(node("div", { className: "empty-state large", text: error.message }));
            return;
        }
        const boards = data.boards || [];
        byId("records-count").textContent = boards.length ? `${boards.length} boards` : "";
        if (!boards.length) {
            byId("records-results").replaceChildren(node("div", { className: "empty-state large", text: "Nobody has posted a dungeon clear yet." }));
            return;
        }
        byId("records-results").replaceChildren(...boards.map((board) => {
            const section = node("section", { className: "changes-month" });
            section.append(node("h3", { text: board.title }));
            const head = ["Place", ...(data.names ? ["Name"] : []), "Class", "Level", ...(board.key === "nightmare" ? ["Tier"] : []), "Time", "Date"];
            const table = node("table", {}, [
                node("thead", {}, [node("tr", {}, head.map((h) => node("th", { text: h })))]),
                node("tbody", {}, board.entries.map((e) => node("tr", {}, [
                    node("td", { text: `#${e.place}` }),
                    ...(data.names ? [node("td", { text: e.name || "" })] : []),
                    node("td", { text: e.class }),
                    node("td", { text: String(e.level) }),
                    ...(board.key === "nightmare" ? [node("td", { text: String(e.tier) })] : []),
                    node("td", { text: recordTime(e.secs) }),
                    node("td", { text: e.date }),
                ]))),
            ]);
            section.append(node("div", { className: "table-frame borderless" }, [table]));
            return section;
        }));
    }
    async function loadDungeonReport() {
        if (!await ensureAuth()) return;
        byId("dungeons-report-note").textContent = "Reading the logs...";
        let data;
        try {
            data = await api("/api/dungeons/report", { auth: true });
        } catch (error) {
            byId("dungeons-report-note").textContent = error.message;
            return;
        }
        if (!data.available) {
            byId("dungeons-report-note").textContent = `The report tool is unavailable (${data.error || "?"}).`;
            return;
        }
        byId("dungeons-report-note").textContent =
            `${formatNumber(data.finished)} finished runs, ${formatNumber(data.runs_read)} run files read` +
            (data.partial ? " (newest only: run tools/dungeon_report.py for all)" : "");
        const flags = data.flags || [];
        byId("dungeons-report-flags").replaceChildren(...(flags.length ? flags.map((f) => node("li", { text: f }))
            : [node("li", { text: "Nothing outside its target." })]));
        const drift = data.drift || [];
        byId("dungeons-drift").querySelector("tbody").replaceChildren(...(drift.length ? drift.map((d) => node("tr", {}, [
            node("td", { text: d.band }),
            node("td", { text: d.class }),
            node("td", { text: String(d.dungeon) }),
            node("td", { text: String(d.world) }),
            node("td", { text: `${(d.drift * 100).toFixed(1)}%` }),
            node("td", { text: String(d.days) }),
        ])) : [emptyRow("No drift data yet.", 6)]));
    }

    async function loadView(view) {
        // The Admin and Game lights sit in the top bar, which every view
        // shares, so they are refreshed here rather than inside one view.
        void loadRuntimeStatus();
        if (view === "overview") await loadOverview();
        else if (view === "world") await loadWorld();
        else if (view === "areas") await loadAreasAndHealth();
        else if (view === "players") await loadPlayerNames();
        else if (view === "logins") await loadLogins();
        else if (view === "chat") await loadChat();
        else if (view === "logs") await connectLogs();
        else if (view === "host") await loadHostStatus();
        else if (view === "operations") await loadOperations();
        else if (view === "routes") await loadRoutes();
        else if (view === "leveling") await loadLeveling();
        else if (view === "changes") await loadChanges();
        else if (view === "records") await loadRecords();
        else if (view === "oracle") await loadOracle();
        else if (view === "dungeons") await loadDungeons();
    }

    // The game's CHANGES list (area/changes.dat). Public: staff entries
    // come back only when the request is authenticated, and only then is
    // the who-sees-it filter shown.
    const changesState = { data: null, loading: false, staff: null };
    const MONTH_NAMES = ["January", "February", "March", "April", "May", "June", "July",
        "August", "September", "October", "November", "December"];

    async function loadChanges() {
        const staffNow = Boolean(state.authenticated);
        if (changesState.loading) return;
        if (changesState.data && changesState.staff === staffNow) { renderChanges(); return; }
        changesState.loading = true;
        try {
            // auth: a token-unlocked admin sees the staff entries too. The
            // header is sent only when a token is held, so this stays public.
            changesState.data = await api("/api/changes", { auth: true });
            changesState.staff = staffNow;
        } catch (error) {
            byId("changes-results").replaceChildren(
                node("div", { className: "empty-state large", text: error.message }));
            return;
        } finally {
            changesState.loading = false;
        }
        byId("changes-staff-label").hidden = !changesState.data.staff;
        renderChanges();
    }

    function changeDate(date) {
        const [, month, day] = date.split("-");
        return `${MONTH_NAMES[Number(month) - 1].slice(0, 3)} ${Number(day)}`;
    }

    function renderChanges() {
        const data = changesState.data;
        if (!data) return;
        const query = byId("changes-search").value.trim().toLowerCase();
        const who = data.staff ? byId("changes-who").value : "all";
        const all_ = data.changes || [];
        const shown = all_.filter((entry) =>
            (who === "all" || (who === "staff") === entry.staff)
            && (!query || entry.paragraphs.join(" ").toLowerCase().includes(query)
                || entry.id.toLowerCase().includes(query)));
        byId("changes-count").textContent = shown.length === all_.length
            ? `${all_.length} changes` : `${shown.length} of ${all_.length} changes`;

        const results = byId("changes-results");
        if (!shown.length) {
            results.replaceChildren(
                node("div", { className: "empty-state large", text: "No change matches that." }));
            return;
        }
        const months = new Map();
        for (const entry of shown) {
            const key = entry.date.slice(0, 7);
            if (!months.has(key)) months.set(key, []);
            months.get(key).push(entry);
        }
        const sections = [];
        for (const [key, entries] of months) {
            const [year, month] = key.split("-");
            const section = node("section", { className: "changes-month" });
            section.append(node("h3", {
                text: `${MONTH_NAMES[Number(month) - 1]} ${year}`,
            }));
            for (const entry of entries) {
                const card = node("article", { className: "change-entry" });
                card.append(node("div", { className: "change-date", text: changeDate(entry.date) }));
                const body = node("div", { className: "change-body" });
                for (const paragraph of entry.paragraphs) body.append(node("p", { text: paragraph }));
                const meta = node("div", { className: "change-meta" });
                if (entry.staff) meta.append(node("span", { className: "change-staff", text: "Staff" }));
                meta.append(node("span", { text: entry.id }));
                body.append(meta);
                card.append(body);
                section.append(card);
            }
            sections.push(section);
        }
        results.replaceChildren(...sections);
    }

    // Travel directions. Public, like the help text -- the same feed the
    // player client reads, so the two cannot disagree.
    // Mudlet treats a single semicolon as literal text and wants two to
    // separate commands, so directions copied straight from here ran as
    // one long nonsense command. The toggle is per browser and remembered.
    const SEPARATOR_KEY = "toc.routes.separator";

    function commandSeparator() {
        try {
            return localStorage.getItem(SEPARATOR_KEY) === "mudlet" ? ";;" : ";";
        } catch (err) {
            return ";";
        }
    }

    function setCommandSeparator(mudlet) {
        try {
            localStorage.setItem(SEPARATOR_KEY, mudlet ? "mudlet" : "standard");
        } catch (err) {
            // A browser refusing storage still gets a working toggle for
            // this visit; it just will not be remembered.
        }
    }

    // The stored route is always single-semicolon. Only what is shown and
    // copied changes, so whatever sends it in-browser keeps working.
    function forDisplay(commands) {
        const sep = commandSeparator();
        return sep === ";" ? commands : String(commands || "").split(";").join(sep);
    }

    async function copyText(text, button) {
        let ok = false;
        try {
            if (navigator.clipboard && window.isSecureContext) {
                await navigator.clipboard.writeText(text);
                ok = true;
            }
        } catch (err) {
            ok = false;
        }
        if (!ok) {
            // The client is often served over plain http on a LAN, where
            // the async clipboard API is not available at all.
            const pad = document.createElement("textarea");
            pad.value = text;
            pad.setAttribute("readonly", "");
            pad.style.position = "fixed";
            pad.style.opacity = "0";
            document.body.appendChild(pad);
            pad.select();
            try {
                ok = document.execCommand("copy");
            } catch (err) {
                ok = false;
            }
            document.body.removeChild(pad);
        }
        if (button) {
            const was = button.textContent;
            button.textContent = ok ? "Copied" : "Press Ctrl+C";
            button.classList.add("is-copied");
            setTimeout(() => {
                button.textContent = was;
                button.classList.remove("is-copied");
            }, 1600);
        }
        return ok;
    }

    function copyButton(getText) {
        const button = node("button", { className: "route-copy", text: "Copy" });
        button.type = "button";
        button.title = "Copy these directions";
        button.addEventListener("click", () => void copyText(getText(), button));
        return button;
    }

    const routesState = { data: null, loading: false };

    const ROUTE_BADGE = {
        computed: "checks out",
        verified: "still walks",
        repaired: "repaired",
        drifted: "has drifted",
        portal: "ends at a portal",
    };

    async function loadRoutes() {
        if (routesState.data || routesState.loading) return;
        routesState.loading = true;
        try {
            routesState.data = await api("/api/directions");
        } catch (error) {
            byId("routes-results").replaceChildren(
                node("div", { className: "empty-state large", text: error.message }));
            return;
        } finally {
            routesState.loading = false;
        }

        const data = routesState.data;
        const counts = data.counts || {};
        const computed = data.routes || [];
        const legacy = data.legacy || [];
        const start = data.start || {};
        byId("routes-count").textContent = `${computed.length + legacy.length} routes`;
        const drifted = counts.legacy_drifted || 0;
        const repaired = counts.legacy_repaired || 0;
        byId("routes-intro").textContent = start.room
            ? `All of these start at ${start.room} (room ${start.vnum}). `
              + `${computed.length} are worked out of the world as it stands. `
              + `Of ${legacy.length} handed down by players, `
              + `${counts.legacy_ok || 0} still walk and ${drifted} have drifted`
              + (repaired ? `; ${repaired} of those come with a replacement.` : ".")
            : "";
        renderRoutes();
    }

    function wireMudletToggle() {
        const box = byId("routes-mudlet");
        if (!box) return;
        box.checked = commandSeparator() === ";;";
        box.addEventListener("change", () => {
            setCommandSeparator(box.checked);
            renderRoutes();
        });
    }

    function renderRoutes() {
        const data = routesState.data;
        if (!data) return;
        const query = byId("routes-search").value.trim().toLowerCase();
        // Everything at once: 170 routes, and the search box narrows them.
        // Which kind each one is belongs on its card.
        const chosen = (data.routes || [])
            .map((route) => ({ ...route, kind: "computed" }))
            .concat((data.legacy || []).map((route) => ({ ...route, kind: "legacy" })));

        const matching = chosen.filter((route) => !query
            || [route.name, route.room, route.area]
                .some((field) => (field || "").toLowerCase().includes(query)));

        // By what the card is called, which now leads with the zone. The
        // generator emits them in the file's own order, which is the
        // builder's handle first -- the very thing that made this list
        // read as if it were sorted by whoever built the place.
        matching.sort((a, b) => (a.name || "").localeCompare(
            b.name || "", undefined, { sensitivity: "base" }));


        const results = byId("routes-results");
        if (!matching.length) {
            results.replaceChildren(
                node("div", { className: "empty-state large", text: "Nothing matches that." }));
            return;
        }

        results.replaceChildren(...matching.map((route) => {
            const card = node("article", { className: "route-card" });
            const shown = route.fixed_commands ? "repaired" : route.status;

            const head = node("div", { className: "route-head" });
            head.append(node("h3", { text: route.name }));
            const tags = node("span", { className: "route-tags" });
            tags.append(node("span", {
                className: `route-kind route-kind-${route.kind}`,
                text: route.kind === "legacy" ? "handed down" : "worked out",
            }));
            tags.append(node("span", {
                className: `route-badge route-${shown}`,
                text: ROUTE_BADGE[shown] || "needs checking",
            }));
            head.append(tags);
            card.append(head);

            if (route.room) {
                const away = Number.isFinite(route.rooms_away)
                    ? ` - ${route.rooms_away} rooms away` : "";
                card.append(node("p", {
                    className: "route-dest",
                    text: `${route.room} - ${route.area_display || route.area}${away}`,
                }));
            }

            const row = node("div", { className: "route-command-row" });
            row.append(
                node("pre", { className: "route-commands", text: forDisplay(route.commands) }),
                copyButton(() => forDisplay(route.commands)));
            card.append(row);
            card.append(node("p", {
                className: "route-steps",
                text: (route.steps || []).join(", "),
            }));
            if (route.note) {
                card.append(node("p", { className: "route-note", text: route.note }));
            }
            if (route.fixed_commands) {
                card.append(node("p", {
                    className: "route-note",
                    text: route.fixed_room
                        ? `A way there today, to ${route.fixed_room}`
                          + (route.fixed_area || route.fixed_area_display
                              ? ` - ${route.fixed_area_display || route.fixed_area}:` : ":")
                        : "A way there today:",
                }));
                const fixedRow = node("div", { className: "route-command-row" });
                fixedRow.append(
                    node("pre", {
                        className: "route-commands",
                        text: forDisplay(route.fixed_commands),
                    }),
                    copyButton(() => forDisplay(route.fixed_commands)));
                card.append(fixedRow);
                card.append(node("p", {
                    className: "route-steps",
                    text: (route.fixed_steps || []).join(", "),
                }));
            }
            return card;
        }));
    }

    // A session only has a length once it ends, and the game records that
    // length itself. One still open, or one whose end was lost to a hard
    // crash, has none -- say so rather than show a guess.
    // Session lengths and play time, to the second ("4m 07s", "12h 03m").
    // Named apart from formatDuration above (uptimes, "3d 4h"): sharing the
    // name let this later declaration replace that one everywhere.
    function formatSessionDuration(seconds) {
        if (seconds === null || seconds === undefined) return "-";
        const total = Math.max(0, Math.floor(seconds));
        const hours = Math.floor(total / 3600);
        const minutes = Math.floor((total % 3600) / 60);
        const secs = total % 60;
        if (hours > 0) return `${hours}h ${String(minutes).padStart(2, "0")}m`;
        if (minutes > 0) return `${minutes}m ${String(secs).padStart(2, "0")}s`;
        return `${secs}s`;
    }

    function formatWhen(epoch) {
        return epoch ? new Date(epoch * 1000).toLocaleString() : "-";
    }

    // Everything that pages does it fifty at a time, matching the world
    // browser, so the dashboard reads the same wherever you are in it.
    const PAGE_SIZE = 50;

    // Channel history. The game keeps its own rings in memory for the
    // in-game HISTORY command and loses them on a reboot; it also
    // appends each line to log/channels.tsv, which is what this reads,
    // so the dashboard can still answer after a restart. Tells are not
    // in that file and are not meant to be.
    let chatWired = false;

    async function loadChat() {
        if (!await ensureAuth()) return;
        const body = byId("chat-table").querySelector("tbody");

        if (!chatWired) {
            chatWired = true;
            byId("chat-refresh").addEventListener("click", () => void loadChat());
            byId("chat-channel").addEventListener("change", () => void loadChat());
            let typing = null;
            byId("chat-search").addEventListener("input", () => {
                window.clearTimeout(typing);
                typing = window.setTimeout(() => void loadChat(), 250);
            });
        }

        const picked = byId("chat-channel").value || "";
        const search = byId("chat-search").value || "";
        const query = new URLSearchParams({ limit: "500" });
        if (picked) query.set("channel", picked);
        if (search) query.set("search", search);

        let data;
        try {
            data = await api(`/api/channels?${query}`, { auth: true });
        } catch (error) {
            body.replaceChildren(node("tr", {}, [
                node("td", { className: "empty-state", text: error.message, attrs: { colspan: 4 } }),
            ]));
            return;
        }

        byId("chat-updated").textContent =
            `Updated ${new Date(data.generated * 1000).toLocaleTimeString()}`;

        // Rebuild the dropdown only when the set of channels actually
        // changed, or it resets the selection out from under a filter
        // that is refreshing while somebody reads it.
        const select = byId("chat-channel");
        const names = data.channels || [];
        const current = [...select.options].slice(1).map((option) => option.value);
        if (current.join("|") !== names.join("|")) {
            const keep = select.value;
            select.replaceChildren(
                node("option", { text: "All channels", attrs: { value: "" } }),
                ...names.map((name) => node("option", { text: name, attrs: { value: name } })),
            );
            select.value = names.includes(keep) ? keep : "";
        }

        const lines = data.lines || [];
        byId("chat-note").textContent = data.journal_present
            ? `${formatNumber(lines.length)} line${lines.length === 1 ? "" : "s"}, newest first`
            : "No channel journal yet - it appears once somebody speaks.";

        const rows = lines.map((line) => node("tr", {}, [
            tableCell(formatWhen(line.when)),
            tableCell(line.channel || "-"),
            tableCell(line.speaker || "-"),
            tableCell(line.text || ""),
        ]));

        body.replaceChildren(...(rows.length ? rows : [node("tr", {}, [
            node("td", { className: "empty-state", text: "Nothing said yet.", attrs: { colspan: 4 } }),
        ])]));
    }

    async function loadLogins(page = 1) {
        if (!await ensureAuth()) return;
        const sessionBody = byId("logins-table").querySelector("tbody");
        const playtimeBody = byId("playtime-table").querySelector("tbody");
        state.loginsPage = Math.max(1, page);
        const offset = (state.loginsPage - 1) * PAGE_SIZE;

        let data;
        try {
            data = await api(`/api/logins?limit=${PAGE_SIZE}&offset=${offset}`, { auth: true });
        } catch (error) {
            sessionBody.replaceChildren(node("tr", {}, [
                node("td", { className: "empty-state", text: error.message, attrs: { colspan: 6 } }),
            ]));
            return;
        }

        byId("logins-updated").textContent = `Updated ${new Date(data.generated * 1000).toLocaleTimeString()}`;
        byId("logins-note").textContent = data.journal_present
            ? "Newest first"
            : "No logins recorded yet";

        const sessions = data.sessions || [];
        const rows = sessions.map((session) => node("tr", {}, [
            tableCell(formatWhen(session.login)),
            tableCell(session.name || "-"),
            tableCell(formatSessionDuration(session.duration), "numeric"),
            tableCell(session.event || "-"),
            tableCell(session.ended || (session.login ? "still connected" : "-")),
            tableCell(session.host || "-", "mono"),
        ]));

        sessionBody.replaceChildren(...(rows.length ? rows : [node("tr", {}, [
            node("td", { className: "empty-state", text: "No logins recorded yet.", attrs: { colspan: 6 } }),
        ])]));

        state.loginsTotal = data.total ?? sessions.length;
        const pages = Math.max(1, Math.ceil(state.loginsTotal / PAGE_SIZE));
        byId("logins-count").textContent = state.loginsTotal
            ? `${formatNumber(state.loginsTotal)} sessions`
            : "";
        byId("logins-page-label").textContent = `Page ${state.loginsPage} of ${pages}`;
        byId("logins-prev").disabled = state.loginsPage <= 1;
        byId("logins-next").disabled = !data.has_more;

        const players = Object.entries(data.players || {})
            .sort((a, b) => (b[1].played || 0) - (a[1].played || 0));
        playtimeBody.replaceChildren(...(players.length ? players.map(([name, player]) => node("tr", {}, [
            tableCell(name),
            tableCell(player.level ?? "-", "numeric"),
            tableCell(formatSessionDuration(player.played), "numeric"),
            tableCell(formatSessionDuration(player.last_session), "numeric"),
            tableCell(formatWhen(player.last_login)),
        ])) : [node("tr", {}, [
            node("td", { className: "empty-state", text: "No characters found.", attrs: { colspan: 5 } }),
        ])]));
    }

    async function refreshCurrentView() {
        await loadView(state.view);
    }

    function setServiceStatus(dotId, online) {
        byId(dotId).className = `status-dot ${online ? "status-ok" : "status-offline"}`;
    }

    async function loadRuntimeStatus() {
        try {
            const health = await api("/api/health");
            setServiceStatus("admin-status-dot", Boolean(health.webadmin));
            setServiceStatus("mud-status-dot", Boolean(health.merc));
            byId("runtime-admin").textContent = health.webadmin ? "Online" : "Unavailable";
            byId("runtime-mud").textContent = health.merc ? "Online" : "Offline";
        } catch (_) {
            setServiceStatus("admin-status-dot", false);
            setServiceStatus("mud-status-dot", false);
            byId("runtime-admin").textContent = "Unavailable";
            byId("runtime-mud").textContent = "Unknown";
        }
    }

    async function loadConfig() {
        try {
            state.config = await api("/api/config");
            byId("version-label").textContent = `Web admin ${state.config.version || ""}`.trim();
            byId("runtime-endpoint").textContent = state.config.mud_endpoint || "-";
            // The Mudlet card names the address a player types into a new
            // profile: the public host name and the game port.
            const mudletAddress = byId("mudlet-address");
            if (mudletAddress && state.config.mud_endpoint_host) {
                const port = String(state.config.mud_endpoint || "").split(":").pop();
                mudletAddress.textContent = `${state.config.mud_endpoint_host} ${port || "9000"}`;
            }
            const hostNavigation = document.querySelector('[data-view="host"]');
            if (hostNavigation) hostNavigation.hidden = !state.config.host_status_available;
            if (!state.authenticated) {
                byId("runtime-auth").textContent = state.config.admin_token_configured ? "Locked" : "Disabled";
            }
        } catch (_) {
            state.config = null;
        }
    }

    async function loadOverview() {
        const results = await Promise.allSettled([
            api("/api/stats"),
            api("/api/area_health?include_issues=false"),
            loadConfig(),
        ]);

        if (results[0].status === "fulfilled") {
            state.stats = results[0].value;
            byId("metric-areas").textContent = formatNumber(state.stats.areas);
            byId("metric-rooms").textContent = formatNumber(state.stats.rooms);
            byId("metric-mobs").textContent = formatNumber(state.stats.mobiles);
            byId("metric-objects").textContent = formatNumber(state.stats.objects);
        }

        if (results[1].status === "fulfilled") {
            const summary = results[1].value.summary || {};
            const severities = summary.by_severity || {};
            byId("health-critical").textContent = formatNumber(severities.critical || 0);
            byId("health-warning").textContent = formatNumber(severities.warning || 0);
            byId("health-info").textContent = formatNumber(severities.info || 0);
            byId("health-summary").textContent = `${formatNumber(summary.issues || 0)} findings across ${formatNumber(summary.areas || 0)} parsed areas; ${formatNumber(summary.parse_errors || 0)} parse errors.`;
        }
        if (state.authenticated) {
            try {
                const status = await api("/api/admin/status", { auth: true });
                state.operations.status = status;
                renderOverviewOperations(status);
            } catch (error) {
                renderOverviewOperations(null, error.message);
            }
        } else {
            renderOverviewOperations(null);
        }
        byId("overview-updated").textContent = `Updated ${new Date().toLocaleTimeString()}`;
    }

    function renderOverviewOperations(status, errorMessage = "Admin access required") {
        const queue = status?.queue;
        const backup = status?.backups?.latest;
        const player = status?.players?.recent?.[0];
        const activityModified = Math.max(
            Number(status?.activity?.log?.modified || 0),
            Number(status?.activity?.events?.modified || 0),
        );

        byId("overview-queue").textContent = queue
            ? queue.readable === false ? "Unavailable" : queue.pending_actions ? `${formatNumber(queue.pending_actions)}${queue.truncated ? "+" : ""} pending` : "Clear"
            : "Locked";
        byId("overview-queue-detail").textContent = queue
            ? queue.readable === false ? "Queue file could not be read" : queue.modified ? `Queue updated ${formatRelativeTime(queue.modified)}` : "No queue file"
            : errorMessage;
        byId("overview-backup").textContent = backup ? formatRelativeTime(backup.modified) : status ? "None found" : "Locked";
        byId("overview-backup-detail").textContent = backup
            ? `${backup.name} - ${formatBytes(backup.size_bytes)}`
            : status ? "No backup archives found" : errorMessage;
        byId("overview-player-save").textContent = player ? player.name : status ? "None found" : "Locked";
        byId("overview-player-save-detail").textContent = player
            ? `${formatRelativeTime(player.modified)} - ${formatNumber(status.players.count)} player files`
            : status ? "No player saves found" : errorMessage;
        byId("overview-activity").textContent = activityModified ? formatRelativeTime(activityModified) : status ? "No activity" : "Locked";
        byId("overview-activity-detail").textContent = status
            ? `Events ${formatBytes(status.activity.events.size_bytes)} - log ${formatBytes(status.activity.log.size_bytes)}`
            : errorMessage;
    }

    function clearProtectedOperations() {
        state.operations = { status: null, backups: [], showAllBackups: false, events: [], page: 1 };
        clearProtectedHost();
        renderOverviewOperations(null);
        byId("operations-game").textContent = "Locked";
        byId("operations-online").textContent = "-";
        byId("operations-online-names").textContent = "";
        byId("operations-game-uptime").textContent = "-";
        byId("operations-queue").textContent = "-";
        byId("operations-backup").textContent = "-";
        byId("operations-players").textContent = "-";
        byId("operations-updated").textContent = "Admin access required";
        byId("recent-player-saves").replaceChildren(node("span", { className: "muted", text: "Admin access required." }));
        byId("activity-status").textContent = "Locked";
        byId("activity-feed").replaceChildren(node("p", { className: "empty-state", text: "Admin access required." }));
        byId("backups-summary").textContent = "Admin access required";
        byId("backups-toggle").hidden = true;
        byId("backups-table").querySelector("tbody").replaceChildren(node("tr", {}, [
            node("td", { className: "empty-state", text: "Admin access required.", attrs: { colspan: 3 } }),
        ]));
    }

    function clearProtectedHost() {
        stopHostMonitor();
        state.host.status = null;
        state.host.resourceSamples = [];
        state.host.monitorLoading = false;
        byId("host-uptime").textContent = "Locked";
        byId("host-game-uptime").textContent = "Locked";
        ["host-load", "host-memory", "host-disk", "host-temperature", "host-revision", "host-name", "host-boot-id", "host-deployment", "host-checkout"].forEach((id) => {
            byId(id).textContent = "-";
        });
        byId("host-updated").textContent = "Admin access required";
        byId("host-errors").hidden = true;
        const lockedRows = [
            ["host-services-table", 6],
            ["host-timers-table", 4],
            ["host-boots-table", 3],
        ];
        lockedRows.forEach(([tableId, columns]) => {
            byId(tableId).querySelector("tbody").replaceChildren(node("tr", {}, [
                node("td", { className: "empty-state", text: "Admin access required.", attrs: { colspan: columns } }),
            ]));
        });
        byId("host-journal-count").textContent = "Locked";
        byId("host-journal").textContent = "Admin access required.";
        byId("resource-monitor-updated").textContent = "Admin access required";
        byId("resource-cpu").textContent = "Locked";
        byId("resource-memory").textContent = "-";
        byId("resource-network").textContent = "-";
        byId("resource-memory-detail").textContent = "Used physical memory";
        byId("resource-swap").textContent = "-";
        byId("resource-receive").textContent = "-";
        byId("resource-transmit").textContent = "-";
        byId("resource-window").textContent = "0 samples";
        ["resource-cpu-line", "resource-memory-line", "resource-network-line"].forEach((id) => {
            byId(id).setAttribute("points", "");
        });
    }

    function stopHostMonitor() {
        if (state.host.monitorTimer) window.clearInterval(state.host.monitorTimer);
        state.host.monitorTimer = null;
    }

    function renderResourceChart(id, values, fixedMaximum = null) {
        const numeric = values.map((value) => Number.isFinite(Number(value)) ? Number(value) : null);
        const valid = numeric.filter((value) => value !== null);
        if (!valid.length) {
            byId(id).setAttribute("points", "");
            return;
        }
        const maximum = fixedMaximum || Math.max(1024, ...valid) * 1.1;
        const denominator = Math.max(1, numeric.length - 1);
        const points = numeric.map((value, index) => {
            if (value === null) return null;
            const x = index * 300 / denominator;
            const y = 84 - Math.max(0, Math.min(1, value / maximum)) * 78;
            return `${x.toFixed(1)},${y.toFixed(1)}`;
        }).filter(Boolean).join(" ");
        byId(id).setAttribute("points", points);
    }

    function renderHostResources(host, generated, keepSample = true) {
        const memory = host.memory || {};
        const swap = host.swap || {};
        const disk = host.root_filesystem || {};
        const network = host.network || {};
        const memoryPercent = memory.total_bytes ? memory.used_bytes / memory.total_bytes * 100 : null;
        const swapPercent = swap.total_bytes ? swap.used_bytes / swap.total_bytes * 100 : null;
        const diskPercent = disk.total_bytes ? Math.round(disk.used_bytes / disk.total_bytes * 100) : 0;
        const cpuPercent = Number.isFinite(Number(host.cpu_percent)) && host.cpu_percent !== null
            ? Number(host.cpu_percent)
            : null;
        const receiveRate = Number.isFinite(Number(network.receive_bytes_per_second)) && network.receive_bytes_per_second !== null
            ? Number(network.receive_bytes_per_second)
            : null;
        const transmitRate = Number.isFinite(Number(network.transmit_bytes_per_second)) && network.transmit_bytes_per_second !== null
            ? Number(network.transmit_bytes_per_second)
            : null;
        const networkRate = receiveRate === null || transmitRate === null ? null : receiveRate + transmitRate;

        byId("host-uptime").textContent = formatDuration(host.uptime_seconds);
        byId("host-load").textContent = (host.load_average || []).map((value) => Number(value).toFixed(2)).join(" / ") || "-";
        byId("host-memory").textContent = memoryPercent === null ? "-" : `${Math.round(memoryPercent)}%`;
        byId("host-memory").title = memory.total_bytes ? `${formatBytes(memory.used_bytes)} of ${formatBytes(memory.total_bytes)}` : "";
        byId("host-disk").textContent = disk.total_bytes ? `${diskPercent}%` : "-";
        byId("host-disk").title = disk.total_bytes ? `${formatBytes(disk.used_bytes)} of ${formatBytes(disk.total_bytes)}` : "";
        byId("host-temperature").textContent = Number.isFinite(Number(host.temperature_c)) && host.temperature_c !== null
            ? `${Number(host.temperature_c).toFixed(1)} C`
            : "Unavailable";

        byId("resource-cpu").textContent = cpuPercent === null ? "Sampling" : `${cpuPercent.toFixed(1)}%`;
        byId("resource-memory").textContent = memoryPercent === null ? "-" : `${memoryPercent.toFixed(1)}%`;
        byId("resource-memory-detail").textContent = memory.total_bytes
            ? `${formatBytes(memory.used_bytes)} of ${formatBytes(memory.total_bytes)}`
            : "Used physical memory";
        byId("resource-network").textContent = formatRate(networkRate);
        byId("resource-swap").textContent = swap.total_bytes
            ? `${swapPercent.toFixed(1)}% - ${formatBytes(swap.used_bytes)}`
            : "Disabled";
        byId("resource-receive").textContent = formatRate(receiveRate);
        byId("resource-transmit").textContent = formatRate(transmitRate);
        byId("resource-monitor-updated").textContent = generated
            ? `Sampled ${new Date(generated * 1000).toLocaleTimeString()}`
            : "Sampling";

        if (keepSample) {
            state.host.resourceSamples.push({
                timestamp: Number(generated) || Date.now() / 1000,
                cpu: cpuPercent,
                memory: memoryPercent,
                network: networkRate,
            });
            if (state.host.resourceSamples.length > 60) state.host.resourceSamples.shift();
        }
        const samples = state.host.resourceSamples;
        renderResourceChart("resource-cpu-line", samples.map((sample) => sample.cpu), 100);
        renderResourceChart("resource-memory-line", samples.map((sample) => sample.memory), 100);
        renderResourceChart("resource-network-line", samples.map((sample) => sample.network));
        const windowSeconds = samples.length > 1
            ? Math.max(0, Math.round(samples[samples.length - 1].timestamp - samples[0].timestamp))
            : 0;
        const windowLabel = windowSeconds < 60 ? `${windowSeconds}s` : formatDuration(windowSeconds);
        byId("resource-window").textContent = `${formatNumber(samples.length)} sample${samples.length === 1 ? "" : "s"} / ${windowLabel}`;
    }

    async function loadHostResources() {
        if (state.host.monitorLoading || state.view !== "host" || !state.authenticated || document.hidden) return;
        state.host.monitorLoading = true;
        try {
            const snapshot = await api("/api/host/resources", { auth: true });
            renderHostResources(snapshot.host || {}, snapshot.generated, true);
        } catch (error) {
            byId("resource-monitor-updated").textContent = error.message;
            if (error.status === 403) setAuthenticated(false);
        } finally {
            state.host.monitorLoading = false;
        }
    }

    function startHostMonitor() {
        stopHostMonitor();
        if (state.view !== "host" || !state.authenticated || document.hidden) return;
        state.host.monitorTimer = window.setInterval(() => void loadHostResources(), 5000);
    }

    function hostUnitLabel(unit) {
        return String(unit || "-")
            .replace(/^toc-/, "")
            .replace(/\.(service|timer)$/, "")
            .replaceAll("-", " ");
    }

    // The sources are whatever units this host's journal holds
    // (TOC_HOST_JOURNAL_UNITS), so the filter is built from the records
    // rather than from a list of unit names that can go stale.
    function renderHostJournalSources() {
        const select = byId("host-journal-source");
        const chosen = select.value;
        const sources = [...new Set((state.host.status?.journal || [])
            .map((entry) => entry.source).filter(Boolean))].sort();
        const options = [node("option", { text: "All operational sources", attrs: { value: "all" } })];
        sources.forEach((source) => options.push(node("option", {
            text: source === "systemd-shutdown" ? "Shutdowns" : hostUnitLabel(source),
            attrs: { value: source },
        })));
        select.replaceChildren(...options);
        select.value = sources.includes(chosen) ? chosen : "all";
    }

    function renderHostJournal() {
        const entries = state.host.status?.journal || [];
        const source = byId("host-journal-source").value;
        const query = byId("host-journal-search").value.trim().toLowerCase();
        const matching = entries.filter((entry) => {
            if (source !== "all" && entry.source !== source) return false;
            return !query || String(entry.message || "").toLowerCase().includes(query);
        });
        byId("host-journal-count").textContent = `${formatNumber(matching.length)} record${matching.length === 1 ? "" : "s"}`;
        byId("host-journal").textContent = matching.length
            ? matching.map((entry) => {
                const timestamp = entry.timestamp ? new Date(entry.timestamp * 1000).toLocaleString() : "Unknown time";
                return `${timestamp}  [${hostUnitLabel(entry.source)}] ${entry.message}`;
            }).join("\n")
            : "No operational records match this filter.";
    }

    function renderHostStatus(status) {
        state.host.status = status;
        const host = status.host || {};
        if (status.game_uptime_seconds !== undefined) {
            byId("host-game-uptime").textContent =
                status.game_uptime_seconds == null
                    ? "not running"
                    : formatDuration(status.game_uptime_seconds);
        }
        const repository = status.repository || {};
        renderHostResources(host, status.generated, true);
        byId("host-revision").textContent = repository.deployed || repository.head || "-";
        byId("host-name").textContent = `${host.hostname || "-"}${host.cpu_count ? ` - ${host.cpu_count} CPUs` : ""}`;
        byId("host-boot-id").textContent = host.boot_id || "-";
        byId("host-deployment").textContent = repository.deployed
            ? `${repository.deployed}${repository.deployed === repository.head ? " (running checkout)" : " (differs from checkout)"}`
            : "No deployment marker";
        const divergence = repository.ahead === null || repository.behind === null
            ? "remote comparison unavailable"
            : `${formatNumber(repository.ahead)} ahead / ${formatNumber(repository.behind)} behind last fetched origin/main`;
        byId("host-checkout").textContent = `${formatNumber(repository.tracked_changes)} tracked change${repository.tracked_changes === 1 ? "" : "s"}; ${divergence}`;
        byId("host-updated").textContent = `Updated ${new Date(status.generated * 1000).toLocaleTimeString()}`;

        const errors = status.errors || [];
        byId("host-errors").hidden = !errors.length;
        byId("host-errors").textContent = errors.join(" ");

        const serviceBody = byId("host-services-table").querySelector("tbody");
        const services = status.services || [];
        const serviceRows = services.length ? services.map((service) => node("tr", {}, [
            tableCell(hostUnitLabel(service.unit)),
            tableCell(`${service.active_state || "unknown"} / ${service.sub_state || "unknown"}`),
            tableCell(service.result || "-"),
            tableCell(service.pid || "-", "numeric"),
            tableCell(service.restarts || 0, "numeric"),
            tableCell(service.since || "-"),
        ])) : [node("tr", {}, [node("td", { className: "empty-state", text: "Service status unavailable.", attrs: { colspan: 6 } })])];
        serviceBody.replaceChildren(...serviceRows);

        const timerBody = byId("host-timers-table").querySelector("tbody");
        const timers = status.timers || [];
        const timerRows = timers.length ? timers.map((timer) => node("tr", {}, [
            tableCell(hostUnitLabel(timer.unit)),
            tableCell(`${timer.active_state || "unknown"} / ${timer.sub_state || "unknown"}`),
            tableCell(timer.last_trigger || "-"),
            tableCell(timer.next_trigger || "-"),
        ])) : [node("tr", {}, [node("td", { className: "empty-state", text: "Timer status unavailable.", attrs: { colspan: 4 } })])];
        timerBody.replaceChildren(...timerRows);

        const bootBody = byId("host-boots-table").querySelector("tbody");
        const boots = status.boots || [];
        const bootRows = boots.length ? boots.map((boot) => node("tr", {}, [
            tableCell(boot.index, "numeric"),
            tableCell(boot.boot_id, "mono"),
            tableCell(boot.range),
        ])) : [node("tr", {}, [node("td", { className: "empty-state", text: "Boot history unavailable.", attrs: { colspan: 3 } })])];
        bootBody.replaceChildren(...bootRows);
        renderHostJournalSources();
        renderHostJournal();
    }

    async function loadHostStatus() {
        if (!state.config?.host_status_available) {
            byId("host-updated").textContent = "Host telemetry is not enabled on this server";
            return;
        }
        if (!await ensureAuth()) return;
        byId("host-updated").textContent = "Loading";
        try {
            renderHostStatus(await api("/api/host/status", { auth: true }));
            startHostMonitor();
        } catch (error) {
            byId("host-updated").textContent = error.message;
        }
    }

    function renderOperationalStatus(status) {
        state.operations.status = status;
        const queue = status.queue;
        const backup = status.backups.latest;
        const online = status.online || { names: [], count: 0 };
        byId("operations-online").textContent = formatNumber(online.count);
        byId("operations-online-names").textContent = online.names.length
            ? online.names.join(", ")
            : "nobody connected";

        byId("operations-game-uptime").textContent =
            status.game_uptime_seconds == null
                ? "not running"
                : formatDuration(status.game_uptime_seconds);
        byId("host-game-uptime").textContent =
            status.game_uptime_seconds == null
                ? "not running"
                : formatDuration(status.game_uptime_seconds);

        byId("operations-game").textContent = status.runtime.merc ? "Online" : "Offline";
        byId("operations-game").className = status.runtime.merc ? "status-text-ok" : "status-text-critical";
        byId("operations-queue").textContent = queue.readable === false
            ? "Unavailable"
            : `${formatNumber(queue.pending_actions)}${queue.truncated ? "+" : ""}`;
        byId("operations-backup").textContent = backup ? formatRelativeTime(backup.modified) : "None found";
        byId("operations-backup").title = backup ? `${backup.name} - ${new Date(backup.modified * 1000).toLocaleString()}` : "";
        byId("operations-players").textContent = formatNumber(status.players.count);
        byId("operations-updated").textContent = `Updated ${new Date(status.generated * 1000).toLocaleTimeString()}`;

        const recent = status.players.recent || [];
        const container = byId("recent-player-saves");
        if (!recent.length) {
            container.replaceChildren(node("span", { className: "muted", text: "No player saves found." }));
            return;
        }
        container.replaceChildren(...recent.map((player) => {
            const button = node("button", {
                className: "recent-save-item",
                attrs: { type: "button", title: `Saved ${new Date(player.modified * 1000).toLocaleString()}` },
            }, [
                node("strong", { text: player.name }),
                node("span", { text: formatRelativeTime(player.modified) }),
            ]);
            button.addEventListener("click", () => {
                navigate("players");
                byId("player-search").value = player.name;
                void loadPlayer(player.name);
            });
            return button;
        }));
    }

    async function loadOperationalStatus() {
        if (!await ensureAuth()) return;
        try {
            const status = await api("/api/admin/status", { auth: true });
            renderOperationalStatus(status);
            renderOverviewOperations(status);
            renderBackups();
        } catch (error) {
            byId("operations-updated").textContent = error.message;
        }
    }

    async function loadOperations() {
        if (!await ensureAuth()) return;
        await Promise.allSettled([
            loadOperationalStatus(),
            loadBackups(),
            loadServerActivity(),
            loadHostActions(),
        ]);
    }

    // Server maintenance (webadmin/host_actions.py): a fixed list of actions
    // the root helper toc-host-action runs; the page only asks for one by
    // name and shows what came back. While one waits or runs it is polled.
    function hostActionWhen(seconds) {
        return seconds ? new Date(seconds * 1000).toLocaleString() : "-";
    }

    function renderHostActions() {
        const snapshot = state.hostActions.snapshot;
        const buttons = byId("host-actions-buttons");
        const results = byId("host-actions-results");
        if (!snapshot || !snapshot.available) {
            byId("host-actions-state").textContent = snapshot ? "Not installed" : "Not loaded";
            buttons.replaceChildren();
            results.replaceChildren(node("p", {
                className: "empty-state",
                text: snapshot
                    ? "Not installed on this server yet: the next deploy installs it."
                    : "Not loaded.",
            }));
            return;
        }
        byId("host-actions-state").textContent = snapshot.busy === "running"
            ? "An action is running"
            : snapshot.busy === "waiting" ? "An action is starting" : "Ready";
        buttons.replaceChildren(...snapshot.actions.map((action) => {
            const button = node("button", {
                className: `button ${action.danger ? "button-danger" : "button-secondary"}`,
                text: action.title,
                attrs: { type: "button", title: action.description },
            });
            button.disabled = Boolean(snapshot.busy);
            button.addEventListener("click", () => void runHostAction(action));
            return button;
        }));
        if (!snapshot.results.length) {
            results.replaceChildren(node("p", { className: "empty-state", text: "No actions run yet." }));
            return;
        }
        results.replaceChildren(...snapshot.results.map((result, index) => {
            const took = result.finished && result.started ? ` in ${formatSessionDuration(result.finished - result.started)}` : "";
            const summary = node("summary", {
                text: `${result.title}: ${result.state}${result.exit !== null && result.state !== "running" ? ` (exit ${result.exit})` : ""}, ${hostActionWhen(result.started)}${took}`,
            });
            const details = node("details", { className: "host-action-result" }, [
                summary,
                node("pre", { text: result.output || "(no output)" }),
            ]);
            if (index === 0) details.open = true;
            return details;
        }));
    }

    async function loadHostActions() {
        if (state.hostActions.timer) {
            window.clearTimeout(state.hostActions.timer);
            state.hostActions.timer = null;
        }
        try {
            state.hostActions.snapshot = await api("/api/host/actions", { auth: true });
        } catch (error) {
            byId("host-actions-state").textContent = error.message;
            return;
        }
        renderHostActions();
        if (state.hostActions.snapshot.busy && state.view === "operations") {
            state.hostActions.timer = window.setTimeout(() => void loadHostActions(), 4000);
        }
    }

    async function runHostAction(action) {
        if (!await ensureAuth()) return;
        const confirmed = await confirmAction({
            title: action.title,
            message: action.description,
            phrase: action.phrase,
            danger: Boolean(action.danger),
        });
        if (!confirmed) return;
        try {
            await api("/api/host/actions", {
                method: "POST",
                auth: true,
                body: { action: action.name, confirm: action.name },
            });
            toast(`${action.title}: asked for.`, "success");
        } catch (error) {
            toast(error.message, "error");
        }
        await loadHostActions();
    }

    function setTableLoading(tableId, columnCount) {
        const body = byId(tableId).querySelector("tbody");
        const cell = node("td", { className: "empty-state", text: "Loading...", attrs: { colspan: columnCount } });
        body.replaceChildren(node("tr", {}, [cell]));
    }

    function tableHeader(table, columns) {
        const row = node("tr");
        columns.forEach((column) => row.append(node("th", { text: column.label })));
        table.querySelector("thead").replaceChildren(row);
    }

    function tableCell(value, className = "") {
        return node("td", { className, text: displayValue(value) });
    }

    const worldColumns = {
        mobs: [
            { label: "Vnum", key: "vnum", className: "numeric" },
            { label: "Mobile", key: "short_desc" },
            { label: "Level", key: "level", className: "numeric" },
            { label: "Race", key: "race" },
            { label: "Area", key: "area" },
        ],
        objects: [
            { label: "Vnum", key: "vnum", className: "numeric" },
            { label: "Object", key: "short_desc" },
            { label: "Type", key: "item_type" },
            { label: "Level", key: "level", className: "numeric" },
            { label: "Wear", key: "wear_locations" },
            { label: "Area", key: "area" },
        ],
        rooms: [
            { label: "Vnum", key: "vnum", className: "numeric" },
            { label: "Room", key: "name" },
            { label: "Sector", key: "sector_type" },
            { label: "Exits", key: "exits_count", className: "numeric" },
            { label: "Area", key: "area" },
        ],
    };

    function renderWorld(items) {
        const table = byId("world-table");
        const columns = worldColumns[state.world.type];
        tableHeader(table, columns);
        const body = table.querySelector("tbody");
        if (!items.length) {
            body.replaceChildren(node("tr", {}, [node("td", { className: "empty-state", text: "No matching records.", attrs: { colspan: columns.length } })]));
            return;
        }

        const fragment = document.createDocumentFragment();
        items.forEach((item) => {
            const row = node("tr", { attrs: { "data-record-id": item.vnum, tabindex: "0" } });
            columns.forEach((column) => row.append(tableCell(item[column.key], column.className || "")));
            const open = () => void openWorldDetail(state.world.type, item.vnum);
            row.addEventListener("click", open);
            row.addEventListener("keydown", (event) => {
                if (event.key === "Enter" || event.key === " ") {
                    event.preventDefault();
                    open();
                }
            });
            fragment.append(row);
        });
        body.replaceChildren(fragment);
    }

    async function loadWorld() {
        if (state.world.loading) return;
        state.world.loading = true;
        const columns = worldColumns[state.world.type];
        setTableLoading("world-table", columns.length);
        const offset = (state.world.page - 1) * state.world.pageSize;
        const params = new URLSearchParams({ limit: state.world.pageSize, offset });
        if (state.world.query) {
            params.set(state.world.type === "objects" ? "name" : "q", state.world.query);
        }

        try {
            const { data, response } = await request(`/api/${state.world.type}?${params}`);
            state.world.total = Number(response.headers.get("X-Total-Count") || data.length || 0);
            const maxPage = Math.max(1, Math.ceil(state.world.total / state.world.pageSize));
            if (state.world.page > maxPage) {
                state.world.page = maxPage;
                state.world.loading = false;
                await loadWorld();
                return;
            }
            renderWorld(data);
            byId("world-count").textContent = `${formatNumber(state.world.total)} results`;
            byId("world-page-label").textContent = `Page ${state.world.page} of ${maxPage}`;
            byId("world-prev").disabled = state.world.page <= 1;
            byId("world-next").disabled = state.world.page >= maxPage;
        } catch (error) {
            const body = byId("world-table").querySelector("tbody");
            body.replaceChildren(node("tr", {}, [node("td", { className: "empty-state", text: error.message, attrs: { colspan: columns.length } })]));
        } finally {
            state.world.loading = false;
        }
    }

    function definitionList(entries) {
        const list = node("dl", { className: "definition-grid" });
        entries.forEach(([label, value]) => {
            list.append(node("div", {}, [node("dt", { text: label }), node("dd", { text: displayValue(value) })]));
        });
        return list;
    }

    function tagList(values) {
        const wrapper = node("div", { className: "tag-list" });
        const items = Array.isArray(values) ? values : [];
        if (!items.length) wrapper.append(node("span", { className: "tag", text: "None" }));
        else items.forEach((value) => wrapper.append(node("span", { className: "tag", text: displayValue(value) })));
        return wrapper;
    }

    function detailSection(title, content, full = false) {
        return node("section", { className: `detail-section${full ? " full" : ""}` }, [
            node("h3", { text: title }), content,
        ]);
    }

    function dataTable(items, columns, emptyText = "None") {
        const frame = node("div", { className: "table-frame borderless" });
        const table = node("table");
        const headRow = node("tr");
        columns.forEach((column) => headRow.append(node("th", { text: column.label })));
        const head = node("thead", {}, [headRow]);
        const body = node("tbody");
        if (!items || !items.length) {
            body.append(node("tr", {}, [node("td", { className: "empty-state", text: emptyText, attrs: { colspan: columns.length } })]));
        } else {
            items.forEach((item) => {
                const row = node("tr");
                columns.forEach((column) => row.append(tableCell(column.value ? column.value(item) : item[column.key])));
                body.append(row);
            });
        }
        table.append(head, body);
        frame.append(table);
        return frame;
    }

    async function openWorldDetail(type, vnum) {
        const singular = type === "mobs" ? "mob" : type === "objects" ? "object" : "room";
        byId("detail-eyebrow").textContent = `${singular} #${vnum}`;
        byId("detail-title").textContent = "Loading...";
        byId("detail-body").replaceChildren(node("div", { className: "empty-state large", text: "Loading record..." }));
        if (!byId("detail-dialog").open) byId("detail-dialog").showModal();
        try {
            const data = await api(`/api/${type}/${vnum}`);
            renderWorldDetail(type, data);
        } catch (error) {
            byId("detail-title").textContent = "Unable to load record";
            byId("detail-body").replaceChildren(node("div", { className: "empty-state large", text: error.message }));
        }
    }

    function renderWorldDetail(type, data) {
        const grid = node("div", { className: "detail-grid" });
        if (type === "mobs") {
            byId("detail-title").textContent = stripMudColor(data.short_desc);
            grid.append(
                detailSection("Core", definitionList([
                    ["Vnum", data.vnum], ["Level", data.level], ["Race", data.race], ["Area", data.area],
                    ["Alignment", data.alignment], ["Hitroll", data.hitroll], ["Damage", data.dam_dice], ["Wealth", data.wealth],
                ])),
                detailSection("Combat", definitionList([
                    ["Hit points", data.hitp_dice], ["Mana", data.mana_dice], ["Damage type", data.dam_type], ["Armor", data.ac],
                    ["Start position", data.start_pos], ["Default position", data.default_pos], ["Size", data.size], ["Material", data.material],
                ])),
                detailSection("Description", node("p", { className: "description-block", text: stripMudColor(data.description || data.long_desc) }), true),
                detailSection("Flags", tagList([...(data.act_flags || []), ...(data.off_flags || []), ...(data.affected_by || [])])),
                detailSection("Defenses", tagList([...(data.imm_flags || []).map((x) => `immune: ${x}`), ...(data.res_flags || []).map((x) => `resist: ${x}`), ...(data.vuln_flags || []).map((x) => `vulnerable: ${x}`)])),
                detailSection("Drops", dataTable(data.drops, [
                    { label: "Vnum", key: "vnum" }, { label: "Object", key: "name" }, { label: "Level", key: "level" }, { label: "Type", key: "item_type" },
                ]), true),
                detailSection("Spawn rooms", dataTable(data.spawn_rooms, [
                    { label: "Vnum", key: "vnum" }, { label: "Room", key: "name" }, { label: "Area", key: "area" },
                ]), true),
            );
        } else if (type === "objects") {
            byId("detail-title").textContent = stripMudColor(data.short_desc);
            grid.append(
                detailSection("Core", definitionList([
                    ["Vnum", data.vnum], ["Level", data.level], ["Type", data.item_type], ["Material", data.material],
                    ["Weight", data.weight], ["Cost (copper)", data.cost], ["Condition", data.condition], ["Area", data.area],
                ])),
                detailSection("Flags", tagList([...(data.extra_flags || []), ...(data.wear_flags || [])])),
                detailSection("Description", node("p", { className: "description-block", text: stripMudColor(data.long_desc) }), true),
                detailSection("Values", definitionList(Object.entries(data.values_interpreted || data.values || {}).map(([key, value]) => [key, value]))),
                detailSection("Affects", dataTable(data.affects, [
                    { label: "Location", value: (item) => item.location ?? item.apply ?? "-" },
                    { label: "Modifier", key: "modifier" },
                ])),
                detailSection("Carried by", dataTable(data.carried_by, [
                    { label: "Vnum", key: "vnum" }, { label: "Mobile", key: "name" }, { label: "Level", key: "level" }, { label: "Area", key: "area" },
                ]), true),
            );
        } else {
            byId("detail-title").textContent = stripMudColor(data.name);
            grid.append(
                detailSection("Core", definitionList([
                    ["Vnum", data.vnum], ["Area", data.area], ["Area file", data.area_file], ["Sector", data.sector_type],
                ])),
                detailSection("Flags", tagList(data.room_flags)),
                detailSection("Description", node("p", { className: "description-block", text: stripMudColor(data.description) }), true),
                detailSection("Exits", dataTable(data.exits, [
                    { label: "Direction", key: "direction" }, { label: "To", value: (item) => `#${item.to_room} ${stripMudColor(item.to_room_name)}` },
                    { label: "Door", key: "keyword" }, { label: "Key", key: "key_vnum" },
                ]), true),
                detailSection("Mobiles", dataTable(data.mobs, [
                    { label: "Vnum", key: "vnum" }, { label: "Mobile", key: "name" }, { label: "Level", key: "level" }, { label: "Race", key: "race" },
                ])),
                detailSection("Objects", dataTable(data.objects, [
                    { label: "Vnum", key: "vnum" }, { label: "Object", key: "name" }, { label: "Level", key: "level" }, { label: "Type", key: "item_type" },
                ])),
            );
        }
        byId("detail-body").replaceChildren(grid);
    }

    async function loadAreasAndHealth() {
        setTableLoading("issues-table", 4);
        setTableLoading("areas-table", 5);
        try {
            const [health, areas] = await Promise.all([api("/api/area_health"), api("/api/areas")]);
            state.areaHealth = health;
            state.areas = areas;
            const summary = health.summary || {};
            const severities = summary.by_severity || {};
            byId("area-critical-count").textContent = formatNumber(severities.critical || 0);
            byId("area-warning-count").textContent = formatNumber(severities.warning || 0);
            byId("area-info-count").textContent = formatNumber(severities.info || 0);
            byId("area-parse-count").textContent = formatNumber(summary.parse_errors || 0);
            renderIssues();
            renderAreas();
        } catch (error) {
            toast(error.message, "error");
        }
    }

    function filteredIssues() {
        const issues = state.areaHealth?.issues || [];
        const query = state.issues.query.toLowerCase();
        return issues.filter((issue) => {
            if (state.issues.severity !== "all" && issue.severity !== state.issues.severity) return false;
            if (!query) return true;
            return [issue.code, issue.area_file, issue.message, issue.vnum].some((value) => String(value ?? "").toLowerCase().includes(query));
        });
    }

    function renderIssues() {
        const filtered = filteredIssues();
        const pages = Math.max(1, Math.ceil(filtered.length / ISSUE_PAGE_SIZE));
        state.issues.page = Math.min(state.issues.page, pages);
        const start = (state.issues.page - 1) * ISSUE_PAGE_SIZE;
        const items = filtered.slice(start, start + ISSUE_PAGE_SIZE);
        const body = byId("issues-table").querySelector("tbody");
        const fragment = document.createDocumentFragment();
        items.forEach((issue) => {
            const location = [issue.area_file, issue.vnum ? `#${issue.vnum}` : ""].filter(Boolean).join(" ");
            fragment.append(node("tr", {}, [
                node("td", {}, [node("span", { className: `severity-badge severity-${issue.severity}`, text: issue.severity })]),
                tableCell(issue.code), tableCell(location), tableCell(issue.message),
            ]));
        });
        if (!items.length) fragment.append(node("tr", {}, [node("td", { className: "empty-state", text: "No matching issues.", attrs: { colspan: 4 } })]));
        body.replaceChildren(fragment);
        byId("issue-count").textContent = `${formatNumber(filtered.length)} issues`;
        byId("issues-page-label").textContent = `Page ${state.issues.page} of ${pages}`;
        byId("issues-prev").disabled = state.issues.page <= 1;
        byId("issues-next").disabled = state.issues.page >= pages;
    }

    function renderAreas() {
        const query = byId("area-search").value.trim().toLowerCase();
        const areas = state.areas.filter((area) => !query || [area.name, area.builder, area.filename, area.vnums].some((value) => String(value ?? "").toLowerCase().includes(query)));
        const body = byId("areas-table").querySelector("tbody");
        const fragment = document.createDocumentFragment();
        areas.forEach((area) => {
            const mapButton = node("button", { className: "button button-secondary compact", text: "Map", attrs: { type: "button" } });
            mapButton.addEventListener("click", () => void openAreaMap(area.filename));
            fragment.append(node("tr", {}, [
                tableCell(area.name), tableCell(area.builder || area.builders), tableCell(area.filename, "mono"), tableCell(area.vnums), node("td", {}, [mapButton]),
            ]));
        });
        if (!areas.length) fragment.append(node("tr", {}, [node("td", { className: "empty-state", text: "No matching areas.", attrs: { colspan: 5 } })]));
        body.replaceChildren(fragment);
    }

    function setAreaTab(tab) {
        all("[data-area-tab]").forEach((button) => button.classList.toggle("is-active", button.dataset.areaTab === tab));
        byId("area-issues-panel").hidden = tab !== "issues";
        byId("area-catalog-panel").hidden = tab !== "catalog";
    }

    async function openAreaMap(filename) {
        byId("map-title").textContent = "Loading area map...";
        byId("map-room-count").textContent = "";
        byId("area-map").replaceChildren();
        if (!byId("map-dialog").open) byId("map-dialog").showModal();
        try {
            const data = await api(`/api/areas/${encodeURIComponent(filename)}/map`);
            state.map.data = data;
            state.map.scale = 1;
            state.map.x = 0;
            state.map.y = 0;
            byId("map-title").textContent = stripMudColor(data.area_name);
            byId("map-room-count").textContent = `${formatNumber(data.rooms.length)} rooms`;
            renderAreaMap(data);
            applyMapTransform();
        } catch (error) {
            byId("map-title").textContent = "Unable to load map";
            byId("map-room-count").textContent = error.message;
        }
    }

    function renderAreaMap(data) {
        const svg = byId("area-map");
        svg.replaceChildren();
        hideRoomCard();
        if (!data.rooms.length) return;
        const roomByVnum = new Map(data.rooms.map((room) => [room.vnum, room]));
        // One grid square is one room (owner, Dec 3, 2026): the paper is
        // ruled at room size, each room fills one square, and the square
        // between two rooms carries their exit.
        const cell = 48;
        const spacing = cell * 2;
        const roomWidth = cell;
        const roomHeight = cell;
        const xs = data.rooms.map((room) => room.x * spacing);
        const ys = data.rooms.map((room) => room.y * spacing)
            .concat((data.labels || []).map((block) => block.y * spacing));
        const minX = Math.min(...xs) - spacing;
        const minY = Math.min(...ys) - spacing;
        const width = Math.max(384, Math.max(...xs) - minX + spacing * 2);
        const height = Math.max(288, Math.max(...ys) - minY + spacing * 2);
        svg.setAttribute("viewBox", `${minX} ${minY} ${width} ${height}`);

        const defs = svgNode("defs");
        // Lines fall half a square off the room centres, on each room's edges.
        const grid = svgNode("pattern", { id: "graph-grid", width: cell, height: cell, patternUnits: "userSpaceOnUse", x: cell / 2, y: cell / 2 });
        grid.append(svgNode("path", { class: "graph-line", d: `M ${cell} 0 L 0 0 0 ${cell}` }));
        defs.append(grid);
        svg.append(defs);
        // The sheet reaches well past the rooms, so panning stays on paper.
        const pad = spacing * 40;
        svg.append(svgNode("rect", { class: "graph-paper", x: minX - pad, y: minY - pad, width: width + pad * 2, height: height + pad * 2 }));
        svg.append(svgNode("rect", { class: "graph-grid", x: minX - pad, y: minY - pad, width: width + pad * 2, height: height + pad * 2, fill: "url(#graph-grid)" }));
        const label = svgNode("text", { class: "graph-title", x: minX + cell / 2, y: minY + cell * 0.75 });
        label.textContent = `${stripMudColor(data.area_name)}  --  ${formatNumber(data.rooms.length)} rooms`;
        svg.append(label);

        const exits = svgNode("g", { "aria-hidden": "true" });
        data.rooms.forEach((room) => {
            for (const exit of room.exits || []) {
                const target = roomByVnum.get(exit.to_room);
                // A far exit joins two blocks of a plan (a dungeon's door on
                // Hyrule's overworld): its block's label says where it is.
                if (!target || exit.far || room.vnum > target.vnum) continue;
                // Edge to edge: the rooms are drawn on the paper, not over
                // it, so a line through one would cross its name.
                const x1 = room.x * spacing;
                const y1 = room.y * spacing;
                const dx = target.x * spacing - x1;
                const dy = target.y * spacing - y1;
                const out = Math.min(dx ? (roomWidth / 2) / Math.abs(dx) : Infinity,
                                     dy ? (roomHeight / 2) / Math.abs(dy) : Infinity);
                if (!Number.isFinite(out) || out >= 0.5) continue;
                exits.append(svgNode("line", {
                    class: "map-exit",
                    x1: x1 + dx * out,
                    y1: y1 + dy * out,
                    x2: x1 + dx * (1 - out),
                    y2: y1 + dy * (1 - out),
                }));
            }
        });
        svg.append(exits);

        // A plan's blocks (Hyrule's overworld and each dungeon) are named
        // above their rooms.
        for (const block of data.labels || []) {
            const text = svgNode("text", { class: "graph-title map-section-label", x: block.x * spacing - roomWidth / 2, y: block.y * spacing });
            text.textContent = block.text;
            svg.append(text);
        }

        const rooms = svgNode("g");
        data.rooms.forEach((room) => {
            const classes = ["map-room"];
            if (room.mob_count) classes.push("has-mob");
            if (room.obj_count) classes.push("has-object");
            const group = svgNode("g", {
                class: classes.join(" "),
                transform: `translate(${room.x * spacing - roomWidth / 2} ${room.y * spacing - roomHeight / 2})`,
                tabindex: "0",
                role: "button",
            });
            const cleanName = stripMudColor(room.name);
            group.setAttribute("aria-label", `#${room.vnum} ${cleanName}`);
            // The hit area, then the box in blue pen: each side its own
            // stroke, a little off true and past the corners, the same for
            // a room every time (seeded by its vnum).
            group.append(svgNode("rect", { class: "map-hit", width: roomWidth, height: roomHeight }));
            if (room.obj_count) group.append(highlighterMark(room.vnum, roomWidth, roomHeight));
            group.append(svgNode("path", { class: "map-pen", d: penBox(room.vnum, roomWidth, roomHeight) }));
            if (room.mob_count) {
                const r = seededRandom(room.vnum * 7 + 3);
                group.append(svgNode("path", {
                    class: "map-pen-mark",
                    d: `M ${roomWidth - 11 + r()} ${5 + r()} l 5 5 m 0 -5 l -5 5`,
                }));
            }
            const show = (event) => showRoomCard(room, cleanName, event);
            group.addEventListener("mouseenter", show);
            group.addEventListener("mousemove", show);
            group.addEventListener("mouseleave", hideRoomCard);
            group.addEventListener("focus", () => showRoomCard(room, cleanName, null, group));
            group.addEventListener("blur", hideRoomCard);
            const open = () => {
                byId("map-dialog").close();
                void openWorldDetail("rooms", room.vnum);
            };
            group.addEventListener("click", open);
            group.addEventListener("keydown", (event) => {
                if (event.key === "Enter" || event.key === " ") {
                    event.preventDefault();
                    open();
                }
            });
            rooms.append(group);
        });
        svg.append(rooms);
    }

    // A small generator from a seed: a room's pen wobble is its own and
    // the same each time the map is drawn.
    function seededRandom(seed) {
        let a = (seed * 2654435761) >>> 0;
        return () => {
            a = (a + 0x6D2B79F5) >>> 0;
            let t = a;
            t = Math.imul(t ^ (t >>> 15), t | 1);
            t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
            return (((t ^ (t >>> 14)) >>> 0) / 4294967296) * 2 - 1;   // -1..1
        };
    }

    // A box drawn by hand in four strokes: corners a touch off, each
    // stroke running a little past them, with a slight bow.
    function penBox(seed, w, h) {
        const r = seededRandom(seed);
        const j = 0.6;
        const c = [[0, 0], [w, 0], [w, h], [0, h]].map(([x, y]) => [x + r() * j, y + r() * j]);
        let d = "";
        for (let i = 0; i < 4; i += 1) {
            const [x1, y1] = c[i];
            const [x2, y2] = c[(i + 1) % 4];
            const len = Math.hypot(x2 - x1, y2 - y1) || 1;
            const ux = (x2 - x1) / len;
            const uy = (y2 - y1) / len;
            const o1 = 1 + Math.abs(r()) * 2.2;
            const o2 = 1 + Math.abs(r()) * 2.2;
            const bow = r() * 0.7;
            const sx = x1 - ux * o1;
            const sy = y1 - uy * o1;
            const ex = x2 + ux * o2;
            const ey = y2 + uy * o2;
            const mx = (sx + ex) / 2 - uy * bow;
            const my = (sy + ey) / 2 + ux * bow;
            d += `M ${sx.toFixed(2)} ${sy.toFixed(2)} Q ${mx.toFixed(2)} ${my.toFixed(2)} ${ex.toFixed(2)} ${ey.toFixed(2)} `;
        }
        return d.trim();
    }

    // A highlighter's swipe across a room with items: a band a little
    // inside the box and not quite straight.
    function highlighterMark(seed, w, h) {
        const r = seededRandom(seed * 13 + 1);
        const x = 3 + r();
        const y = 3 + r();
        return svgNode("rect", {
            class: "map-highlight",
            x, y, width: w - 6 + r(), height: h - 6 + r(),
            transform: `rotate(${(r() * 1.2).toFixed(2)} ${w / 2} ${h / 2})`,
        });
    }

    function showRoomCard(room, name, event, anchor) {
        const canvas = byId("map-canvas");
        let card = byId("map-card");
        if (!card) {
            card = node("div", { className: "map-card", attrs: { id: "map-card", role: "tooltip" } });
            canvas.append(card);
        }
        const bits = [];
        if (room.mob_count) bits.push(`${formatNumber(room.mob_count)} creature${room.mob_count === 1 ? "" : "s"}`);
        if (room.obj_count) bits.push(`${formatNumber(room.obj_count)} item${room.obj_count === 1 ? "" : "s"}`);
        card.replaceChildren(
            node("strong", {}, [name || "(unnamed room)"]),
            node("span", { className: "map-card-vnum" }, [`#${room.vnum}`]),
            ...(bits.length ? [node("span", { className: "map-card-bits" }, [bits.join(", ")])] : []),
        );
        const box = canvas.getBoundingClientRect();
        let x;
        let y;
        if (event) {
            x = event.clientX - box.left + 14;
            y = event.clientY - box.top + 14;
        } else {
            const at = anchor.getBoundingClientRect();
            x = at.right - box.left + 8;
            y = at.top - box.top;
        }
        card.hidden = false;
        x = Math.min(x, box.width - card.offsetWidth - 8);
        y = Math.min(y, box.height - card.offsetHeight - 8);
        card.style.left = `${Math.max(8, x)}px`;
        card.style.top = `${Math.max(8, y)}px`;
    }

    function hideRoomCard() {
        const card = byId("map-card");
        if (card) card.hidden = true;
    }

    function applyMapTransform() {
        byId("area-map").style.transform = `translate(${state.map.x}px, ${state.map.y}px) scale(${state.map.scale})`;
    }

    async function loadPlayerNames() {
        if (!await ensureAuth()) return;
        try {
            const names = await api("/api/players", { auth: true });
            const list = byId("player-names");
            list.replaceChildren(...names.map((name) => node("option", { attrs: { value: name } })));
        } catch (error) {
            if (error.status === 403) setAuthenticated(false);
            toast(error.message, "error");
        }
    }

    async function loadPlayer(name) {
        if (!await ensureAuth()) return;
        const profile = byId("player-profile");
        profile.replaceChildren(node("div", { className: "empty-state large", text: "Loading player..." }));
        try {
            const data = await api(`/api/player/${encodeURIComponent(name)}`, { auth: true });
            renderPlayer(data);
        } catch (error) {
            profile.replaceChildren(node("div", { className: "empty-state large", text: error.message }));
        }
    }

    function resourceLabel(current, maximum) {
        return `${formatNumber(current)} / ${formatNumber(maximum)}`;
    }

    function renderPlayer(player) {
        const profile = byId("player-profile");
        const summary = node("div", { className: "player-summary" });
        [
            ["Name", [player.name, stripMudColor(player.title || "")].filter(Boolean).join(" ")],
            ...(player.archived ? [["Status", "Archived (not seen in two years; logging in brings them back)"]] : []),
            ["Level", player.level],
            ["Class", player.class_name],
            ["Guild", player.guild_name],
            ["Race", player.race],
            ["Remorts", player.num_remorts],
        ].forEach(([label, value]) => summary.append(node("div", {}, [node("span", { text: label }), node("strong", { text: displayValue(value) })])));

        const left = node("div");
        left.append(
            profileSection("Resources", definitionList([
                ["Hit points", resourceLabel(player.hp_cur, player.hp_max)],
                ["Mana", resourceLabel(player.mana_cur, player.mana_max)],
                ["Movement", resourceLabel(player.mv_cur, player.mv_max)],
                ["Experience", formatNumber(player.exp)],
                ["Practices", player.practices],
                ["Trains", player.trains],
                ["Quest points", player.quest_points],
                ["Gold / platinum", `${formatNumber(player.gold)} / ${formatNumber(player.platinum)}`],
            ])),
            profileSection("Attributes", definitionList([
                ["Strength", player.str_total], ["Intelligence", player.int_total], ["Wisdom", player.wis_total],
                ["Dexterity", player.dex_total], ["Constitution", player.con_total], ["Luck", player.lck_total], ["Hitroll", player.hitroll],
                ["Damroll", player.damroll], ["Alignment", player.alignment],
            ])),
            profileSection("Active affects", tagList((player.affects || []).map((affect) => `${affect.spell}${affect.duration !== undefined ? ` (${affect.duration})` : ""}`))),
        );

        const right = node("div");
        right.append(
            profileSection("Description", node("p", { className: "description-block", text: stripMudColor(player.description || "No description set.") })),
            profileSection("Equipment", dataTable(player.equipment, [
                { label: "Slot", value: (item) => item.wear_slot || item.wear },
                { label: "Vnum", key: "vnum" }, { label: "Object", key: "name" },
                { label: "Level", key: "level" }, { label: "Affects", value: (item) => displayValue(item.affects) },
            ], "No equipment.")),
            profileSection("Skills", dataTable((player.skills || []).slice().sort((a, b) => b.pct - a.pct), [
                { label: "Skill", key: "name" }, { label: "Learned", value: (item) => `${item.pct}%` },
            ], "No learned skills.")),
        );

        profile.replaceChildren(summary, node("div", { className: "player-grid" }, [left, right]));
    }

    function profileSection(title, content) {
        return node("section", { className: "profile-section" }, [node("h3", { text: title }), content]);
    }

    async function loadGear() {
        const className = byId("gear-class").value;
        const raceName = byId("gear-race").value;
        const level = Number(byId("gear-level").value);
        const limit = Number(byId("gear-limit").value);
        const results = byId("gear-results");
        results.replaceChildren(node("div", { className: "empty-state large", text: "Scoring available equipment..." }));
        try {
            const params = new URLSearchParams({ class_name: className, race_name: raceName, level, limit });
            const data = await api(`/api/best_gear?${params}`);
            renderGear(data);
        } catch (error) {
            results.replaceChildren(node("div", { className: "empty-state large", text: error.message }));
        }
    }

    function renderGear(data) {
        const results = byId("gear-results");
        const fragment = document.createDocumentFragment();
        // The server sends every slot in the order the game lists them.
        const slots = Object.entries(data);
        if (!slots.some(([, items]) => items.length)) {
            results.replaceChildren(node("div", { className: "empty-state large", text: "No compatible scored gear was found." }));
            return;
        }
        // The answer first: the single best piece for every slot, for this
        // class at this level. The ranked alternatives follow per slot.
        const loadout = node("section", { className: "gear-slot gear-loadout" }, [
            node("h3", { text: "Best in each slot" }),
            node("p", { className: "muted", text: "Damage first, from gear a mob in the world carries or sells. In game, COMPARE UPGRADES ranks the same gear for your exact character -- your skills, stats and what you already wear." }),
        ]);
        slots.forEach(([slot, items]) => {
            const best = items[0];
            const pick = best
                ? node("button", { className: "text-button", text: stripMudColor(best.name), attrs: { type: "button" } })
                : node("span", { text: "Nothing at this level" });
            if (best) pick.addEventListener("click", () => void openWorldDetail("objects", best.vnum));
            loadout.append(node("div", { className: "gear-item" }, [
                node("div", {}, [node("small", { text: "Slot" }), node("div", { text: slot })]),
                node("div", {}, [pick, best ? node("small", { text: ` #${best.vnum}` }) : null].filter(Boolean)),
                node("div", {}, [node("small", { text: "Level" }), node("div", { text: best ? best.level : "-" })]),
                node("div", {}, [node("small", { text: "Score" }), node("div", { text: best ? best.score : "-" })]),
            ]));
        });
        fragment.append(loadout);
        slots.forEach(([slot, items]) => {
            const section = node("section", { className: "gear-slot" }, [node("h3", { text: slot })]);
            if (!items.length) {
                section.append(node("div", { className: "empty-state", text: "Nothing fits this slot at this level." }));
            }
            items.forEach((item) => {
                const details = node("details");
                details.append(node("summary", { text: "Score details" }));
                const list = node("ul");
                (item.score_breakdown || []).forEach((line) => list.append(node("li", { text: line })));
                details.append(list);
                const nameButton = node("button", { className: "text-button", text: stripMudColor(item.name), attrs: { type: "button" } });
                nameButton.addEventListener("click", () => void openWorldDetail("objects", item.vnum));
                section.append(node("div", { className: "gear-item" }, [
                    node("div", {}, [nameButton, node("small", { text: ` #${item.vnum}` })]),
                    node("div", {}, [node("small", { text: "Level" }), node("div", { text: item.level })]),
                    node("div", {}, [node("small", { text: "Score" }), node("div", { text: item.score })]),
                    node("div", {}, [node("small", { text: stripMudColor(item.area) + (item.source ? ` -- ${stripMudColor(item.source)}` : "") }), details]),
                ]));
            });
            fragment.append(section);
        });
        results.replaceChildren(fragment);
    }

    async function loadLeveling() {
        const level = Number(byId("leveling-level").value);
        const limit = Number(byId("leveling-limit").value);
        const results = byId("leveling-results");
        results.replaceChildren(node("div", { className: "empty-state large", text: "Ranking mobs..." }));
        try {
            const params = new URLSearchParams({ level, limit });
            const data = await api(`/api/leveling?${params}`);
            renderLeveling(data);
        } catch (error) {
            results.replaceChildren(node("div", { className: "empty-state large", text: error.message }));
        }
    }

    function renderLeveling(data) {
        const note = byId("leveling-note");
        if (note) note.textContent = data.note || "";
        const mobs = data.mobs || [];
        const table = dataTable(mobs, [
            { label: "Mob", value: (m) => stripMudColor(m.name) },
            { label: "Lvl", key: "level" },
            { label: "Count", key: "count" },
            { label: "HP", key: "hp" },
            { label: "XP/kill", key: "xp_per_kill" },
            { label: "~XP/hour", value: (m) => formatNumber(m.xp_per_hour) },
            // Measured from players' own kills near this level, or the
            // model (a fallback for mobiles too seldom killed to measure),
            // with the evidence the figure rests on.
            { label: "Basis", value: (m) => {
                const o = m.observed;
                if (m.basis === "measured" && o) return `measured (${o.kills} kills, ${o.characters} players)`;
                if (o) return `model; seen ${o.kills} kills at other levels`;
                return "model";
            } },
            { label: "Danger", value: (m) => {
                const parts = [];
                if (m.aggressive) parts.push("aggro");
                if (m.observed && m.observed.risk) parts.push(`${Math.round(m.observed.risk * 100)}% fled/died`);
                return parts.join(", ");
            } },
            { label: "Needs", value: (m) => (m.needs || []).join(", ") },
            { label: "Area", value: (m) => stripMudColor(m.area) },
            { label: "Getting there (from Oak Tree Square)", value: (m) =>
                m.directions
                    ? `${m.rooms_away != null ? m.rooms_away + " rms — " : ""}${m.directions}`
                    : "no published route" },
        ], "No good targets for that level.");
        byId("leveling-results").replaceChildren(table);
    }


    function setConsoleConnected(connected, label = null) {
        state.terminal.connected = connected;
        byId("console-status").textContent = label || (connected ? "Connected" : "Disconnected");
        byId("console-connect").disabled = connected;
        byId("console-disconnect").disabled = !connected;
        byId("console-input").disabled = !connected;
        byId("console-form").querySelector("button").disabled = !connected;
        if (connected) byId("console-input").focus();
    }

    function appendTerminal(element, text, className = "", inlineStyle = "") {
        const nearBottom = element.scrollHeight - element.scrollTop - element.clientHeight < 80;
        if (element.id === "game-terminal") {
            if (!text) return;
            const last = element.lastChild;
            if (last && last.className === className && (last.getAttribute("style") || "") === inlineStyle) {
                last.textContent += text;
            } else {
                const span = node("span", { className, text });
                if (inlineStyle) span.setAttribute("style", inlineStyle);
                element.append(span);
            }
            let overflow = element.textContent.length - MAX_TERMINAL_CHARS;
            while (element.firstChild && (overflow > 0 || element.childNodes.length > 4000)) {
                const first = element.firstChild;
                const length = first.textContent.length;
                if (overflow >= length || element.childNodes.length > 4000) {
                    first.remove();
                    overflow -= length;
                } else {
                    first.textContent = first.textContent.slice(overflow);
                    break;
                }
            }
        } else {
            element.textContent = (element.textContent + text).slice(-MAX_TERMINAL_CHARS);
        }
        if (nearBottom) element.scrollTop = element.scrollHeight;
    }

    // Leaving password mode discards what was typed in it before the field
    // is unmasked, and a closed connection leaves it (audit, 2026-10-21):
    // an unsent password used to stay in the field, and showed.
    function setConsoleSecret(secret) {
        const input = byId("console-input");
        if (state.terminal.secretInput && !secret) input.value = "";
        state.terminal.secretInput = secret;
        input.type = secret ? "password" : "text";
        input.placeholder = secret ? "Password" : "Command";
    }

    const consoleOutput = TocConsoleOutput.create(
        (text, className, inlineStyle) => appendTerminal(byId("game-terminal"), text, className, inlineStyle),
        setConsoleSecret,
    );

    function connectConsole() {
        if (state.terminal.socket && state.terminal.socket.readyState < WebSocket.CLOSING) return;
        consoleOutput.reset();
        state.terminal.failed = false;
        setConsoleConnected(false, "Connecting to game");
        byId("console-connect").disabled = true;
        const protocol = location.protocol === "https:" ? "wss:" : "ws:";
        const socket = new WebSocket(`${protocol}//${location.host}/ws`);
        state.terminal.socket = socket;
        // Only the current socket speaks for the console: one still closing
        // is replaced above, and its late close reset the state of the one
        // that replaced it (review, 2026-11-27).
        const current = () => state.terminal.socket === socket;
        socket.addEventListener("open", () => {
            if (current()) byId("console-status").textContent = "Connecting to game";
        });
        socket.addEventListener("message", (event) => {
            if (!current()) return;
            const message = String(event.data);
            if (message === "\0TOC_CONNECTED") {
                setConsoleConnected(true);
                appendTerminal(byId("game-terminal"), "[Connected]\n");
                return;
            }
            if (message.startsWith("\0TOC_ERROR:")) {
                state.terminal.failed = true;
                setConsoleConnected(false, "Game unavailable");
                appendTerminal(byId("game-terminal"), `[${message.slice(11)}]\n`);
                return;
            }
            consoleOutput.write(message);
        });
        socket.addEventListener("close", () => {
            if (!current()) return;
            state.terminal.socket = null;
            setConsoleSecret(false);
            setConsoleConnected(false, state.terminal.failed ? "Game unavailable" : "Disconnected");
            appendTerminal(byId("game-terminal"), "\n[Disconnected]\n");
        });
        socket.addEventListener("error", () => { if (current()) setConsoleConnected(false, "Connection error"); });
    }

    function disconnectConsole() {
        state.terminal.socket?.close();
    }

    // The line goes to the game as typed; the game splits it
    // (split_typed_commands in comm.c). Splitting it here first was a
    // second parse that turned "\;" into a separator and cut ALIAS bodies,
    // passwords and BUILD answers in two (audit, 2026-10-21).
    function sendConsoleCommand(event) {
        event.preventDefault();
        const input = byId("console-input");
        const command = input.value;
        if (!state.terminal.socket || state.terminal.socket.readyState !== WebSocket.OPEN) return;
        if (!state.terminal.secretInput && command.includes(";")) {
            if (!window.TocCommandSequence) {
                toast("Command chaining is unavailable. Reload the dashboard.", "error");
                return;
            }
            if (window.TocCommandSequence.encode(command).overflow) {
                toast(`A command chain can contain at most ${window.TocCommandSequence.MAX_COMMANDS} commands.`, "error");
                return;
            }
        }
        state.terminal.socket.send(`${command}\n`);
        if (!state.terminal.secretInput && command) {
            appendTerminal(byId("game-terminal"), `> ${command}\n`);
            if (state.terminal.history.at(-1) !== command) state.terminal.history.push(command);
            state.terminal.history = state.terminal.history.slice(-100);
        }
        state.terminal.historyIndex = state.terminal.history.length;
        input.value = "";
    }

    function focusConsoleFromTerminal() {
        const selection = window.getSelection();
        if (selection && !selection.isCollapsed) return;
        const input = byId("console-input");
        if (!input.disabled) input.focus();
    }

    function stopLogs() {
        state.logs.shouldReconnect = false;
        window.clearTimeout(state.logs.reconnectTimer);
        if (state.logs.socket) {
            state.logs.socket.onclose = null;
            if (state.logs.socket.readyState === WebSocket.OPEN) {
                state.logs.socket.send(JSON.stringify({ type: "close" }));
            }
            state.logs.socket.close();
            state.logs.socket = null;
        }
        byId("log-status").textContent = "Disconnected";
    }

    async function connectLogs() {
        if (!await ensureAuth()) return;
        stopLogs();
        state.logs.shouldReconnect = true;
        byId("log-status").textContent = "Connecting";
        const protocol = location.protocol === "https:" ? "wss:" : "ws:";
        const socket = new WebSocket(`${protocol}//${location.host}/ws/logs`);
        state.logs.socket = socket;
        socket.addEventListener("open", () => {
            socket.send(JSON.stringify({ type: "auth", token: state.token }));
        });
        // stopLogs clears only onclose; these stay attached (review, 2026-11-27).
        const currentLog = () => state.logs.socket === socket;
        socket.addEventListener("message", (event) => {
            if (!currentLog()) return;
            byId("log-status").textContent = "Live";
            appendTerminal(byId("log-terminal"), String(event.data));
        });
        socket.addEventListener("close", (event) => {
            if (!currentLog()) return;
            state.logs.socket = null;
            if (event.code === 4003) {
                state.logs.shouldReconnect = false;
                setAuthenticated(false);
                byId("log-status").textContent = "Forbidden";
                appendTerminal(byId("log-terminal"), "[Log access rejected]\n");
                return;
            }
            byId("log-status").textContent = "Disconnected";
            if (state.logs.shouldReconnect && state.view === "logs") {
                state.logs.reconnectTimer = window.setTimeout(connectLogs, 3000);
            }
        });
        socket.addEventListener("error", () => {
            if (currentLog()) byId("log-status").textContent = "Connection error";
        });
    }

    async function readLatestLogs(page = 1) {
        if (!await ensureAuth()) return;
        state.logs.page = Math.max(1, page);
        const size = Math.max(1, Math.min(1000, Number(byId("log-lines").value) || PAGE_SIZE));
        const offset = (state.logs.page - 1) * size;
        try {
            const data = await api(
                `/api/logs/page?limit=${size}&offset=${offset}`, { auth: true });

            if (!data.present) {
                byId("log-terminal").textContent = "Log file not found.\n";
                byId("log-status").textContent = "No log file";
                return;
            }

            // The endpoint hands back newest first; a log reads oldest at the
            // top, so flip it for display.
            const lines = (data.lines || []).slice().reverse();
            byId("log-terminal").textContent = lines.join("\n") + (lines.length ? "\n" : "");
            byId("log-terminal").scrollTop = byId("log-terminal").scrollHeight;

            state.logs.total = data.total || 0;
            const pages = Math.max(1, Math.ceil(state.logs.total / size));
            byId("log-status").textContent =
                `Snapshot -- ${formatNumber(state.logs.total)} lines`;
            byId("log-page-label").textContent = `Page ${state.logs.page} of ${pages}`;
            byId("log-next").disabled = state.logs.page <= 1;
            byId("log-prev").disabled = !data.has_more;
        } catch (error) {
            if (error.status === 404) {
                byId("log-terminal").textContent = "Log file not found.\n";
                byId("log-status").textContent = "No log file";
            } else {
                toast(error.message, "error");
            }
        }
    }

    async function confirmAction({ title, message, phrase = "", danger = true }) {
        const dialog = byId("confirm-dialog");
        byId("confirm-title").textContent = title;
        byId("confirm-message").textContent = message;
        byId("confirm-phrase-row").hidden = !phrase;
        byId("confirm-phrase-label").textContent = phrase;
        byId("confirm-phrase").value = "";
        byId("confirm-submit").className = `button ${danger ? "button-danger" : "button-primary"}`;
        dialog.showModal();
        return new Promise((resolve) => {
            dialog.addEventListener("close", () => resolve(dialog.returnValue === "confirm"), { once: true });
        });
    }

    async function runOperation(type) {
        if (!await ensureAuth()) return;
        const descriptions = {
            backup: { title: "Create backup", message: "Queue a new server backup?", danger: false },
            reload: { title: "Refresh dashboard data", message: "Reparse area files for the dashboard? The running game is not reloaded.", danger: false },
            shutdown: { title: "Shut down game", message: "This queues an immediate game-server shutdown.", phrase: "SHUTDOWN", danger: true },
        };
        if (!await confirmAction(descriptions[type])) return;
        try {
            const result = await api(`/api/${type}`, { method: "POST", auth: true });
            let label = `${type[0].toUpperCase()}${type.slice(1)} queued.`;
            if (type === "reload" && result && typeof result === "object") {
                label = `Dashboard refreshed: ${formatNumber(result.rooms)} rooms.`;
            }
            toast(label, "success");
            if (type === "reload") {
                state.areaHealth = null;
                await loadOverview();
            }
            await loadOperationalStatus();
        } catch (error) {
            toast(error.message, "error");
        }
    }

    function renderBackups() {
        const backups = state.operations.backups;
        const body = byId("backups-table").querySelector("tbody");
        const total = state.operations.status?.backups?.count ?? backups.length;
        if (!backups.length) {
            byId("backups-summary").textContent = "No archives found";
            byId("backups-toggle").hidden = true;
            body.replaceChildren(node("tr", {}, [node("td", { className: "empty-state", text: "No backup archives found.", attrs: { colspan: 3 } })]));
            return;
        }

        const visible = state.operations.showAllBackups ? backups : backups.slice(0, 10);
        byId("backups-summary").textContent = `${formatNumber(total)} archive${total === 1 ? "" : "s"}; latest ${formatRelativeTime(backups[0].modified)}`;
        const toggle = byId("backups-toggle");
        toggle.hidden = backups.length <= 10;
        toggle.textContent = state.operations.showAllBackups ? "Show recent 10" : `Show all ${formatNumber(backups.length)}`;
        body.replaceChildren(...visible.map((backup) => node("tr", {}, [
            tableCell(backup.name, "mono"),
            tableCell(formatBytes(backup.size_bytes)),
            tableCell(new Date(backup.modified * 1000).toLocaleString()),
        ])));
    }

    async function loadBackups() {
        if (!await ensureAuth()) return;
        setTableLoading("backups-table", 3);
        try {
            const backups = await api("/api/backups", { auth: true });
            state.operations.backups = backups;
            renderBackups();
        } catch (error) {
            byId("backups-table").querySelector("tbody").replaceChildren(node("tr", {}, [node("td", { className: "empty-state", text: error.message, attrs: { colspan: 3 } })]));
            byId("backups-summary").textContent = "Unavailable";
        }
    }

    function renderServerActivity() {
        const channel = byId("activity-channel").value;
        const query = byId("activity-search").value.trim().toLowerCase();
        const matching = state.operations.events.filter((event) => {
            if (channel !== "all" && event.channel !== channel) return false;
            return !query || event.message.toLowerCase().includes(query);
        });
        const newestFirst = matching.slice().reverse();
        const pages = Math.max(1, Math.ceil(newestFirst.length / PAGE_SIZE));
        // Clamped both ways: a page left unset (or past the end after a
        // filter) read "Page undefined of N" and showed an empty feed.
        state.operations.page = Math.max(1, Math.min(pages, Number(state.operations.page) || 1));
        const start = (state.operations.page - 1) * PAGE_SIZE;
        const visible = newestFirst.slice(start, start + PAGE_SIZE);

        byId("activity-status").textContent =
            `${formatNumber(matching.length)} event${matching.length === 1 ? "" : "s"}`;
        byId("activity-page-label").textContent = `Page ${state.operations.page} of ${pages}`;
        byId("activity-prev").disabled = state.operations.page <= 1;
        byId("activity-next").disabled = state.operations.page >= pages;
        const feed = byId("activity-feed");
        if (!visible.length) {
            feed.replaceChildren(node("p", { className: "empty-state", text: "No activity matches this filter." }));
            return;
        }
        feed.replaceChildren(...visible.map((event) => {
            const channelLabel = event.channel === "wizinfo" ? "WizInfo" : "Server Info";
            const badgeText = event.level === null || event.level === undefined
                ? channelLabel
                : `${channelLabel} L${event.level}`;
            return node("article", { className: "activity-row" }, [
                node("div", { className: "activity-row-meta" }, [
                    node("span", { className: `activity-badge ${event.channel}`, text: badgeText }),
                    node("time", {
                        text: formatRelativeTime(event.timestamp),
                        attrs: { datetime: new Date(event.timestamp * 1000).toISOString(), title: new Date(event.timestamp * 1000).toLocaleString() },
                    }),
                ]),
                node("p", { text: stripMudColor(event.message) }),
            ]);
        }));
    }

    async function loadServerActivity() {
        if (!await ensureAuth()) return;
        byId("activity-status").textContent = "Loading";
        try {
            // Everything the server still holds, so the filters below have
            // the whole history to work over rather than the last 300.
            state.operations.events = await api("/api/events?limit=1000", { auth: true });
            renderServerActivity();
        } catch (error) {
            byId("activity-status").textContent = "Unavailable";
            byId("activity-feed").replaceChildren(node("p", { className: "empty-state", text: error.message }));
        }
    }

    async function submitAnnouncement(event) {
        event.preventDefault();
        if (!await ensureAuth()) return;
        const message = byId("announce-message").value.trim();
        if (!message) return;
        if (!await confirmAction({
            title: "Announce to everyone",
            message: `Every player online will see:\n\n${message}`,
        })) return;
        try {
            await api("/api/announce", { method: "POST", auth: true, body: { message } });
            byId("announce-message").value = "";
            toast("Announcement sent to everyone online.", "success");
            await loadOperationalStatus();
        } catch (error) {
            toast(error.message, "error");
        }
    }

    async function submitBroadcast(event) {
        event.preventDefault();
        if (!await ensureAuth()) return;
        const message = byId("broadcast-message").value.trim();
        const level = Number(byId("broadcast-level").value);
        if (!message) return;
        try {
            await api("/api/wizinfo", { method: "POST", auth: true, body: { message, level } });
            byId("broadcast-message").value = "";
            toast("Broadcast queued.", "success");
            await loadOperationalStatus();
        } catch (error) {
            toast(error.message, "error");
        }
    }

    async function submitAdminCommand(event) {
        event.preventDefault();
        if (!await ensureAuth()) return;
        const command = byId("admin-command").value.trim();
        if (!command) return;
        if (!await confirmAction({ title: "Queue immortal command", message: `Run: ${command}`, danger: true })) return;
        try {
            await api("/api/command", { method: "POST", auth: true, body: { command } });
            byId("admin-command").value = "";
            toast("Command queued.", "success");
            await loadOperationalStatus();
        } catch (error) {
            toast(error.message, "error");
        }
    }

    function bindEvents() {
        all("[data-view]").forEach((button) => button.addEventListener("click", () => navigate(button.dataset.view)));
        // A page left open should not keep showing a state from minutes
        // ago. The probe behind /api/health is cached, so this is cheap.
        window.setInterval(() => { void loadRuntimeStatus(); }, 15000);
        byId("routes-form").addEventListener("submit", (event) => event.preventDefault());
        byId("routes-search").addEventListener("input", renderRoutes);
        byId("changes-form").addEventListener("submit", (event) => event.preventDefault());
        byId("changes-search").addEventListener("input", renderChanges);
        byId("changes-who").addEventListener("change", renderChanges);
        byId("logins-prev").addEventListener("click", () => loadLogins(state.loginsPage - 1));
        byId("logins-next").addEventListener("click", () => loadLogins(state.loginsPage + 1));
        byId("activity-prev").addEventListener("click", () => {
            state.operations.page = Math.max(1, state.operations.page - 1);
            renderServerActivity();
        });
        byId("activity-next").addEventListener("click", () => {
            state.operations.page += 1;
            renderServerActivity();
        });
        // "Older" walks back through history, so it raises the page number.
        byId("log-prev").addEventListener("click", () => readLatestLogs(state.logs.page + 1));
        byId("log-next").addEventListener("click", () => readLatestLogs(state.logs.page - 1));
        all("[data-go-view]").forEach((button) => button.addEventListener("click", () => navigate(button.dataset.goView)));
        byId("menu-button").addEventListener("click", () => document.body.classList.toggle("nav-open"));
        byId("sidebar-scrim").addEventListener("click", closeNavigation);
        byId("refresh-view").addEventListener("click", () => void refreshCurrentView());
        byId("auth-button").addEventListener("click", openAuthDialog);
        byId("auth-form").addEventListener("submit", submitAuth);
        byId("auth-clear").addEventListener("click", clearAuth);
        // Both the x and Cancel: type="button", so neither validates the
        // required token field nor submits the form.
        byId("auth-dialog").querySelectorAll("[value=cancel]").forEach((button) => {
            button.addEventListener("click", (event) => {
                event.preventDefault();
                byId("auth-dialog").close("cancel");
            });
        });
        byId("detail-close").addEventListener("click", () => byId("detail-dialog").close());
        byId("map-close").addEventListener("click", () => byId("map-dialog").close());

        all("[data-world-type]").forEach((button) => button.addEventListener("click", () => {
            state.world.type = button.dataset.worldType;
            state.world.page = 1;
            all("[data-world-type]").forEach((item) => item.classList.toggle("is-active", item === button));
            void loadWorld();
        }));
        let worldTimer = null;
        byId("world-search").addEventListener("input", (event) => {
            window.clearTimeout(worldTimer);
            worldTimer = window.setTimeout(() => {
                state.world.query = event.target.value.trim();
                state.world.page = 1;
                void loadWorld();
            }, 250);
        });
        byId("world-page-size").addEventListener("change", (event) => {
            state.world.pageSize = Number(event.target.value);
            state.world.page = 1;
            void loadWorld();
        });
        byId("world-prev").addEventListener("click", () => {
            if (state.world.page > 1) state.world.page -= 1;
            void loadWorld();
        });
        byId("world-next").addEventListener("click", () => {
            state.world.page += 1;
            void loadWorld();
        });

        all("[data-area-tab]").forEach((button) => button.addEventListener("click", () => setAreaTab(button.dataset.areaTab)));
        byId("issue-search").addEventListener("input", (event) => {
            state.issues.query = event.target.value.trim();
            state.issues.page = 1;
            renderIssues();
        });
        byId("issue-severity").addEventListener("change", (event) => {
            state.issues.severity = event.target.value;
            state.issues.page = 1;
            renderIssues();
        });
        byId("issues-prev").addEventListener("click", () => {
            state.issues.page = Math.max(1, state.issues.page - 1);
            renderIssues();
        });
        byId("issues-next").addEventListener("click", () => {
            state.issues.page += 1;
            renderIssues();
        });
        byId("area-search").addEventListener("input", renderAreas);
        wireMudletToggle();

        byId("player-form").addEventListener("submit", (event) => {
            event.preventDefault();
            const name = byId("player-search").value.trim();
            if (name) void loadPlayer(name);
        });
        byId("gear-form").addEventListener("submit", (event) => {
            event.preventDefault();
            void loadGear();
        });

        byId("leveling-form").addEventListener("submit", (event) => {
            event.preventDefault();
            void loadLeveling();
        });

        byId("console-connect").addEventListener("click", connectConsole);
        byId("console-disconnect").addEventListener("click", disconnectConsole);
        byId("console-clear").addEventListener("click", () => { byId("game-terminal").textContent = ""; });
        byId("console-form").addEventListener("submit", sendConsoleCommand);
        byId("console-input").addEventListener("keydown", (event) => {
            if (!state.terminal.history.length) return;
            if (event.key === "ArrowUp") {
                event.preventDefault();
                state.terminal.historyIndex = Math.max(0, state.terminal.historyIndex - 1);
                event.target.value = state.terminal.history[state.terminal.historyIndex] || "";
            } else if (event.key === "ArrowDown") {
                event.preventDefault();
                state.terminal.historyIndex = Math.min(state.terminal.history.length, state.terminal.historyIndex + 1);
                event.target.value = state.terminal.history[state.terminal.historyIndex] || "";
            }
        });
        byId("game-terminal").addEventListener("click", focusConsoleFromTerminal);

        byId("logs-connect").addEventListener("click", () => void connectLogs());
        byId("logs-refresh").addEventListener("click", () => void readLatestLogs());
        byId("logs-clear").addEventListener("click", () => { byId("log-terminal").textContent = ""; });
        byId("host-journal-source").addEventListener("change", renderHostJournal);
        byId("host-journal-search").addEventListener("input", renderHostJournal);
        all("[data-operation]").forEach((button) => button.addEventListener("click", () => void runOperation(button.dataset.operation)));
        byId("backups-refresh").addEventListener("click", () => void loadBackups());
        byId("backups-toggle").addEventListener("click", () => {
            state.operations.showAllBackups = !state.operations.showAllBackups;
            renderBackups();
        });
        byId("activity-refresh").addEventListener("click", () => void loadServerActivity());
        byId("host-actions-refresh").addEventListener("click", () => void loadHostActions());
        byId("activity-channel").addEventListener("change", renderServerActivity);
        byId("activity-search").addEventListener("input", renderServerActivity);
        byId("announce-form").addEventListener("submit", submitAnnouncement);
        byId("broadcast-form").addEventListener("submit", submitBroadcast);
        byId("command-form").addEventListener("submit", submitAdminCommand);

        byId("confirm-form").addEventListener("submit", (event) => {
            if (event.submitter?.value !== "confirm") return;
            const phrase = byId("confirm-phrase-label").textContent;
            if (phrase && byId("confirm-phrase").value !== phrase) {
                event.preventDefault();
                toast(`Type ${phrase} to confirm.`, "warning");
            }
        });

        const mapCanvas = byId("map-canvas");
        mapCanvas.addEventListener("wheel", (event) => {
            event.preventDefault();
            state.map.scale = Math.max(0.45, Math.min(3, state.map.scale + (event.deltaY < 0 ? 0.1 : -0.1)));
            applyMapTransform();
        }, { passive: false });
        mapCanvas.addEventListener("pointerdown", (event) => {
            if (event.target.closest(".map-room")) return;
            state.map.dragging = true;
            state.map.startX = event.clientX - state.map.x;
            state.map.startY = event.clientY - state.map.y;
            mapCanvas.setPointerCapture(event.pointerId);
            mapCanvas.classList.add("is-dragging");
        });
        mapCanvas.addEventListener("pointermove", (event) => {
            if (!state.map.dragging) return;
            state.map.x = event.clientX - state.map.startX;
            state.map.y = event.clientY - state.map.startY;
            applyMapTransform();
        });
        const finishDrag = () => {
            state.map.dragging = false;
            mapCanvas.classList.remove("is-dragging");
        };
        mapCanvas.addEventListener("pointerup", finishDrag);
        mapCanvas.addEventListener("pointercancel", finishDrag);

        window.addEventListener("hashchange", () => navigate(location.hash.slice(1), false));
        document.addEventListener("visibilitychange", () => {
            if (document.hidden) {
                stopHostMonitor();
            } else if (state.view === "host" && state.authenticated) {
                void loadHostResources();
                startHostMonitor();
            }
        });
        document.addEventListener("keydown", (event) => {
            const tag = event.target?.tagName?.toLowerCase();
            if (tag === "input" || tag === "textarea" || tag === "select" || event.target?.isContentEditable) return;
            if (event.key === "/") {
                event.preventDefault();
                navigate("world");
                byId("world-search").focus();
            }
        });
    }

    async function init() {
        loadSavedToken();
        bindEvents();
        await loadConfig();
        if (!await validateToken(true)) await unlockLocalAdmin();
        navigate(location.hash.slice(1) || "overview", false);
    }

    window.TocApp = {
        navigate,
        validateToken,
        clearAuth,
        openAuthDialog,
        toast,
        getToken: () => state.token,
        isAuthenticated: () => state.authenticated,
    };

    void init();
})();
