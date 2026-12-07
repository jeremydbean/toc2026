(() => {
    "use strict";

    // Website accounts, linked characters (Armory, one-click Play), the
    // message board, Help & Bugs tickets, profile and theme, and the admin
    // Accounts & Tickets view. app.js owns navigation and the admin token;
    // this file listens for its toc:view-changed / toc:auth-changed events
    // and calls back through window.TocApp.

    const byId = (id) => document.getElementById(id);
    const all = (sel, root = document) => Array.from(root.querySelectorAll(sel));

    const UP = "\u25B2";
    const DOWN = "\u25BC";
    const DOT = "\u00B7";

    const P = {
        user: null,
        isAdmin: false,
        adminMode: null,
        theme: readTheme(),
        activeChar: "",
        charTab: "gear",
        armoryCache: new Map(),
        boardSort: "hot",
        boardFlair: "all",
        activePostId: null,
        collapsedComments: new Set(),
        pendingFiles: [],
        adminTab: "users",
        adminUserQuery: "",
    };

    function readTheme() {
        try {
            return localStorage.getItem("toc_theme") || "dark";
        } catch (_) {
            return "dark";
        }
    }

    function toast(msg, kind = "info") {
        if (window.TocApp?.toast) window.TocApp.toast(msg, kind);
    }

    function el(tag, props = {}, children = []) {
        const node = document.createElement(tag);
        if (props.className) node.className = props.className;
        if (props.text !== undefined) node.textContent = String(props.text);
        if (props.type) node.type = props.type;
        if (props.title) node.title = props.title;
        if (props.href) node.href = props.href;
        if (props.src) node.src = props.src;
        if (props.alt !== undefined) node.alt = props.alt;
        if (props.value !== undefined) node.value = props.value;
        if (props.checked !== undefined) node.checked = Boolean(props.checked);
        if (props.disabled !== undefined) node.disabled = Boolean(props.disabled);
        if (props.placeholder) node.placeholder = props.placeholder;
        if (props.style) node.setAttribute("style", props.style);
        if (props.attrs) {
            Object.entries(props.attrs).forEach(([k, v]) => {
                if (v !== null && v !== undefined) node.setAttribute(k, String(v));
            });
        }
        if (props.on) {
            Object.entries(props.on).forEach(([evt, fn]) => node.addEventListener(evt, fn));
        }
        for (const child of children) {
            if (child !== null && child !== undefined && child !== false) {
                node.append(child instanceof Node ? child : document.createTextNode(String(child)));
            }
        }
        return node;
    }

    function monogramSvg(name) {
        const initials = (name || "?").trim().slice(0, 2).toUpperCase().replace(/[^A-Z0-9?]/g, "");
        const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="72" height="72" viewBox="0 0 72 72">`
            + `<rect width="72" height="72" fill="#180d0a"/>`
            + `<rect x="3" y="3" width="66" height="66" fill="none" stroke="#e8452c" stroke-width="1.5" stroke-dasharray="4 3" opacity="0.6"/>`
            + `<text x="36" y="43" text-anchor="middle" font-family="Menlo,Consolas,monospace" font-size="24" font-weight="700" fill="#ff6b45">${initials || "?"}</text></svg>`;
        return "data:image/svg+xml;utf8," + encodeURIComponent(svg);
    }

    function avatarSrc(url, name) {
        return url || monogramSvg(name);
    }

    function relTime(epoch) {
        if (!epoch) return "never";
        const diff = Math.max(0, Math.floor(Date.now() / 1000) - Number(epoch));
        if (diff < 60) return "just now";
        if (diff < 3600) return `${Math.floor(diff / 60)}m ago`;
        if (diff < 86400) return `${Math.floor(diff / 3600)}h ago`;
        return `${Math.floor(diff / 86400)}d ago`;
    }

    async function req(url, options = {}) {
        const headers = new Headers(options.headers || {});
        let body = options.body;
        if (options.json !== undefined) {
            headers.set("Content-Type", "application/json");
            body = JSON.stringify(options.json);
        }
        const res = await fetch(url, {
            method: options.method || "GET",
            headers,
            body,
            credentials: "same-origin",
        });
        const text = await res.text();
        let data = {};
        try {
            data = text ? JSON.parse(text) : {};
        } catch (_) {
            data = { detail: text };
        }
        if (!res.ok) {
            const detail = typeof data.detail === "string" ? data.detail : "";
            const err = new Error(detail || data.error || `Request failed (${res.status})`);
            err.status = res.status;
            throw err;
        }
        return data;
    }

    function liveChars() {
        return (P.user?.characters || []).filter((c) => !c.stale);
    }

    /* =================================================================== THEME */

    function applyTheme(mode, persistRemote = false) {
        const clean = ["dark", "light", "system"].includes(mode) ? mode : "dark";
        P.theme = clean;
        try { localStorage.setItem("toc_theme", clean); } catch (_) { /* ignore */ }
        const resolved = clean === "system"
            ? (window.matchMedia && window.matchMedia("(prefers-color-scheme: light)").matches ? "light" : "dark")
            : clean;
        document.documentElement.setAttribute("data-theme", resolved);
        all("[data-theme-choice]").forEach((b) => {
            b.classList.toggle("is-active", b.dataset.themeChoice === clean);
        });
        if (persistRemote && P.user) {
            void req("/api/account/profile", { method: "PATCH", json: { theme: clean } }).catch(() => {});
        }
    }

    /* =============================================================== AUTH & ME */

    // Callers still pass true/false from the token days; it no longer matters.
    async function loadMe() {
        let data = null;
        try {
            data = await req("/api/auth/me");
            P.user = data.user || null;
            P.isAdmin = Boolean(data.is_admin);
            P.adminMode = data.admin_mode || null;
            if (P.user && P.user.theme) applyTheme(P.user.theme, false);
            const chars = P.user?.characters || [];
            if (chars.length && !chars.some((c) => c.name === P.activeChar)) {
                const preferred = chars.find((c) => c.name === P.user.default_character);
                P.activeChar = (preferred || chars[0]).name;
            }
            if (!P.user) P.activeChar = "";
        } catch (_) {
            P.user = null;
        }
        renderAccountChrome();
        renderOverviewCharacters();
        renderVerifyBanners();
        syncCharDropdowns();
        // Staff access is this account's: app.js shows the views its rank allows.
        if (window.TocApp?.applyStaff) window.TocApp.applyStaff(data);
        document.dispatchEvent(new CustomEvent("toc:portal-user", { detail: { user: P.user } }));
    }

    function staffLabel(user) {
        if (!user || !user.is_admin) return "";
        const who = user.staff_character ? ` (${user.staff_character})` : "";
        return user.admin_active ? `Staff rank ${user.staff_rank}${who}` : `Staff${who} - sign in again`;
    }

    function renderAccountChrome() {
        const av = byId("portal-sidebar-avatar");
        const nm = byId("portal-sidebar-name");
        const sub = byId("portal-sidebar-sub");
        if (!av || !nm || !sub) return;
        if (P.user) {
            av.src = avatarSrc(P.user.avatar_url, P.user.username);
            nm.textContent = P.user.username;
            const flags = [];
            if (P.user.is_admin) flags.push(staffLabel(P.user));
            flags.push(P.user.email_verified ? "Verified" : "Unverified");
            sub.textContent = flags.join(` ${DOT} `);
        } else {
            av.src = monogramSvg("?");
            nm.textContent = "Sign in / Register";
            sub.textContent = P.isAdmin ? "Local staff session" : "Website account";
        }
    }

    // Board and ticket writes need a confirmed email address.
    function renderVerifyBanners() {
        const show = Boolean(P.user && !P.user.email_verified);
        ["board-verify-banner", "help-verify-banner"].forEach((id) => {
            const b = byId(id);
            if (b) b.hidden = !show;
        });
    }

    async function resendVerification() {
        try {
            const r = await req("/api/auth/resend-verification", { method: "POST" });
            if (r.already_verified) {
                toast("Your email address is already confirmed.", "success");
                await loadMe(false);
            } else {
                toast(r.sent ? "Confirmation email sent." : "Email is not set up on the server yet.", r.sent ? "success" : "error");
            }
        } catch (err) {
            toast(err.message, "error");
        }
    }

    function syncCharDropdowns() {
        const chars = liveChars();
        const fill = (id) => {
            const sel = byId(id);
            if (!sel) return;
            sel.replaceChildren();
            sel.append(el("option", { value: "", text: chars.length ? "None" : "No linked characters" }));
            chars.forEach((c) => sel.append(el("option", { value: c.name, text: c.name })));
            if (P.user?.default_character && chars.some((c) => c.name === P.user.default_character)) {
                sel.value = P.user.default_character;
            }
        };
        fill("ticket-char");
        fill("new-post-char");
        fill("profile-default-char");
    }

    function openUserAuth(mode = "login") {
        const dlg = byId("user-auth-dialog");
        const forms = {
            login: byId("uauth-login-form"),
            register: byId("uauth-register-form"),
            forgot: byId("uauth-forgot-form"),
            reset: byId("uauth-reset-form"),
        };
        const titles = {
            login: "Sign In",
            register: "Create Account",
            forgot: "Reset Password",
            reset: "Choose New Password",
        };
        byId("uauth-title").textContent = titles[mode] || "Sign In";
        byId("uauth-tabs").hidden = (mode === "reset");
        all("#uauth-tabs [data-uauth]").forEach((b) => b.classList.toggle("is-active", b.dataset.uauth === mode));
        Object.entries(forms).forEach(([k, f]) => { if (f) f.hidden = (k !== mode); });
        ["uauth-login-err", "uauth-reg-err", "uauth-forgot-err", "uauth-reset-err"].forEach((id) => {
            const e = byId(id);
            if (e) e.textContent = "";
        });
        if (!dlg.open) dlg.showModal();
    }

    function stripQueryParam(params, name) {
        params.delete(name);
        const qs = params.toString();
        history.replaceState(null, "", location.pathname + (qs ? `?${qs}` : "") + location.hash);
    }

    async function handleUrlTokens() {
        const params = new URLSearchParams(location.search);
        const verifyTok = params.get("verify_email");
        const resetTok = params.get("reset_token");
        if (verifyTok) {
            stripQueryParam(params, "verify_email");
            try {
                await req("/api/auth/verify-email", { method: "POST", json: { token: verifyTok } });
                toast("Email address confirmed.", "success");
                await loadMe(false);
            } catch (err) {
                toast(err.message, "error");
            }
        } else if (resetTok) {
            stripQueryParam(params, "reset_token");
            byId("uauth-reset-token").value = resetTok;
            openUserAuth("reset");
        }
    }

    /* ============================================================ PLAY TICKET */

    async function launchCharacter(charName) {
        try {
            const data = await req(`/api/account/characters/${encodeURIComponent(charName)}/play-ticket`, {
                method: "POST",
            });
            toast(`Launching the client as ${data.character}...`, "success");
            window.location.href = data.client_url;
        } catch (err) {
            if (err.status === 409) {
                toast(err.message, "error");
                await loadMe(false);
                openLinkCharDialog(charName);
                return;
            }
            toast(err.message, "error");
        }
    }

    function reverifyButton(name, compact = true) {
        return el("button", {
            className: `button button-primary${compact ? " compact" : ""}`,
            type: "button",
            text: "Re-verify",
            title: "The password changed since this character was linked: enter the in-game password again",
            on: { click: () => openLinkCharDialog(name) },
        });
    }

    /* ================================================================ OVERVIEW */

    function goArmory(name) {
        P.activeChar = name;
        window.TocApp?.navigate("characters");
    }

    function renderOverviewCharacters() {
        const card = byId("overview-characters-card");
        const list = byId("overview-characters-list");
        if (!card || !list) return;
        const chars = P.user?.characters || [];
        card.hidden = chars.length === 0;
        if (!chars.length) return;
        list.replaceChildren(
            ...chars.map((c) => el("div", { className: "portal-list-row" }, [
                el("div", {}, [
                    el("strong", {
                        text: c.name,
                        style: c.stale ? "" : "cursor:pointer;",
                        on: c.stale ? {} : { click: () => goArmory(c.name) },
                    }),
                    el("span", {
                        className: "muted",
                        text: c.stale
                            ? ` ${DOT} needs re-verifying`
                            : c.last_launched_at ? ` ${DOT} last played ${relTime(c.last_launched_at)}` : ` ${DOT} verified`,
                    }),
                ]),
                c.stale
                    ? el("div", { style: "display:flex; gap:8px;" }, [reverifyButton(c.name)])
                    : el("div", { style: "display:flex; gap:8px;" }, [
                        el("button", {
                            className: "button button-secondary compact",
                            type: "button",
                            text: "Armory",
                            on: { click: () => goArmory(c.name) },
                        }),
                        el("button", {
                            className: "button button-primary compact",
                            type: "button",
                            text: "Play",
                            on: { click: () => void launchCharacter(c.name) },
                        }),
                    ]),
            ]))
        );
    }

    /* =========================================================== MY CHARACTERS */

    function renderStaleHeader(name, message) {
        const header = byId("char-header-panel");
        header.replaceChildren(
            el("span", { className: "eyebrow", text: "Link Needs Re-verifying" }),
            el("h2", { text: name }),
            el("p", {
                className: "muted",
                text: message || "This character's password changed, or your website password was reset, since it was linked. Relink first with the in-game password before using Armory, Play, Prompt Builder, or Reset Game Password.",
            }),
            el("div", { className: "portal-button-row" }, [
                reverifyButton(name, false),
                el("button", {
                    className: "button button-secondary compact",
                    type: "button",
                    text: "Unlink",
                    on: { click: () => void unlinkCharacter(name) },
                }),
            ])
        );
        byId("char-tab-body").replaceChildren();
        byId("char-subtabs").hidden = true;
    }

    async function loadCharactersView() {
        const outBox = byId("characters-signed-out");
        const inBox = byId("characters-signed-in");
        if (!P.user) {
            outBox.hidden = false;
            inBox.hidden = true;
            return;
        }
        outBox.hidden = true;
        inBox.hidden = false;

        const chars = P.user.characters || [];
        const roster = byId("char-roster-bar");
        roster.replaceChildren(
            ...chars.map((c) => el("button", {
                className: `roster-btn${c.name === P.activeChar ? " is-active" : ""}${c.stale ? " is-stale" : ""}`,
                type: "button",
                on: {
                    click: () => {
                        P.activeChar = c.name;
                        void loadCharactersView();
                    },
                },
            }, [
                el("strong", { text: c.name }),
                el("span", {
                    text: c.stale
                        ? "Needs re-verifying"
                        : c.last_launched_at ? `Played ${relTime(c.last_launched_at)}` : "Verified character",
                }),
            ])),
            el("button", {
                className: "roster-btn",
                type: "button",
                on: { click: () => window.TocApp?.navigate("create") },
            }, [
                el("strong", { text: "+ Create Character", style: "color:var(--toc-flame);" }),
                el("span", { text: "Forge a new hero" }),
            ]),
            el("button", {
                className: "roster-btn",
                type: "button",
                on: { click: () => window.TocApp?.navigate("prompt") },
            }, [
                el("strong", { text: "Prompt Builder" }),
                el("span", { text: "Customize your status line" }),
            ]),
            el("button", {
                className: "roster-btn",
                type: "button",
                on: { click: () => openLinkCharDialog() },
            }, [
                el("strong", { text: "+ Link Character", style: "color:var(--toc-ember-bright);" }),
                el("span", { text: "Check the in-game password" }),
            ])
        );

        const header = byId("char-header-panel");
        const body = byId("char-tab-body");
        const subtabs = byId("char-subtabs");
        if (!chars.length) {
            subtabs.hidden = true;
            header.replaceChildren(
                el("span", { className: "eyebrow", text: "No Linked Characters" }),
                el("h2", { text: "Create or link your first character" }),
                el("p", { className: "muted", text: "Forge a brand-new hero right here, or link an existing character with its in-game password to open its Armory and one-click Play." }),
                el("div", { className: "portal-button-row" }, [
                    el("button", { className: "button button-primary compact", type: "button", text: "+ Create Character", on: { click: () => window.TocApp?.navigate("create") } }),
                    el("button", { className: "button button-secondary compact", type: "button", text: "+ Link Character", on: { click: () => openLinkCharDialog() } }),
                ])
            );
            body.replaceChildren();
            return;
        }

        if (!chars.some((c) => c.name === P.activeChar)) P.activeChar = chars[0].name;
        const active = chars.find((c) => c.name === P.activeChar);
        if (active?.stale) {
            renderStaleHeader(active.name);
            return;
        }

        subtabs.hidden = false;
        header.replaceChildren(el("p", { className: "muted", text: `Loading the Armory for ${P.activeChar}...` }));
        body.replaceChildren();

        try {
            const arm = await req(`/api/account/characters/${encodeURIComponent(P.activeChar)}/armory`);
            P.armoryCache.set(P.activeChar, arm);
            renderArmory(arm);
        } catch (err) {
            if (err.status === 409) {
                renderStaleHeader(P.activeChar, err.message);
                return;
            }
            header.replaceChildren(el("p", { className: "form-error", text: err.message }));
        }
    }

    function table(headers, rows) {
        return el("table", {}, [
            el("thead", {}, [el("tr", {}, headers.map((h) => el("th", { text: h })))]),
            el("tbody", {}, rows),
        ]);
    }

    function emptyRow(cols, text) {
        return el("tr", {}, [el("td", { attrs: { colspan: cols }, className: "muted", text })]);
    }

    function openResetCharPwdDialog(charName) {
        const dlg = byId("reset-char-pwd-dialog");
        if (!dlg) return;
        byId("reset-char-pwd-title").textContent = `Reset Game Password — ${charName}`;
        byId("reset-char-pwd-name").value = charName;
        byId("reset-char-pwd-web").value = "";
        byId("reset-char-pwd-new").value = "";
        byId("reset-char-pwd-new2").value = "";
        byId("reset-char-pwd-err").textContent = "";
        dlg.showModal();
        byId("reset-char-pwd-web")?.focus();
    }

    function renderArmory(arm) {
        const header = byId("char-header-panel");
        header.replaceChildren(
            el("div", { style: "display:flex; justify-content:space-between; align-items:center; gap:14px; flex-wrap:wrap;" }, [
                el("div", {}, [
                    el("div", { style: "display:flex; align-items:baseline; gap:10px; flex-wrap:wrap;" }, [
                        el("strong", { text: arm.name, style: "font-size:1.3rem; text-transform:uppercase; letter-spacing:0.06em;" }),
                        arm.title ? el("span", { className: "muted", text: arm.title }) : null,
                        arm.online ? el("span", { className: "portal-tag portal-tag-ok", text: "Online" }) : null,
                    ]),
                    el("div", {
                        className: "muted",
                        text: `Level ${arm.level} ${arm.race} ${arm.class_name} ${DOT} Guild: ${arm.guild_name} ${DOT} Location: ${arm.room?.name || "Unknown"}`,
                    }),
                ]),
                el("div", { style: "display:flex; gap:8px; flex-wrap:wrap;" }, [
                    el("button", {
                        className: "button button-primary",
                        type: "button",
                        text: `Play as ${arm.name}`,
                        title: "Opens the client already logged in as this character",
                        on: { click: () => void launchCharacter(arm.name) },
                    }),
                    el("button", {
                        className: "button button-secondary compact",
                        type: "button",
                        text: "Reset Game Password",
                        title: "Reset this character's in-game password (must be logged out in game)",
                        on: { click: () => openResetCharPwdDialog(arm.name) },
                    }),
                    el("button", {
                        className: "button button-secondary compact",
                        type: "button",
                        text: "Unlink",
                        on: { click: () => void unlinkCharacter(arm.name) },
                    }),
                ]),
            ]),
            el("div", { className: "armory-meta-grid" }, [
                el("span", {}, ["HP ", el("b", { text: `${arm.vitals.hp_cur}/${arm.vitals.hp_max}` })]),
                el("span", {}, ["MN ", el("b", { text: `${arm.vitals.mana_cur}/${arm.vitals.mana_max}` })]),
                el("span", {}, ["MV ", el("b", { text: `${arm.vitals.mv_cur}/${arm.vitals.mv_max}` })]),
                el("span", {}, ["HR/DR ", el("b", { text: `+${arm.combat.hitroll} / +${arm.combat.damroll}` })]),
                el("span", {}, ["Luck ", el("b", { text: arm.combat.luck })]),
                el("span", {}, ["Gold ", el("b", { text: Number(arm.currency.gold || 0).toLocaleString() })]),
                el("span", {}, ["QP ", el("b", { text: arm.currency.quest_points })]),
                el("span", {}, ["Played ", el("b", { text: arm.stats.played_formatted })]),
            ])
        );

        all("#char-subtabs [data-ctab]").forEach((b) => b.classList.toggle("is-active", b.dataset.ctab === P.charTab));
        const body = byId("char-tab-body");

        if (P.charTab === "gear") {
            const eqRows = arm.equipment.length
                ? arm.equipment.map((g) => el("tr", {}, [
                    el("td", { className: "muted", text: g.slot_label }),
                    el("td", {}, [el("strong", { text: g.name })]),
                    el("td", { text: g.level || "-" }),
                    el("td", { className: "muted", text: g.bonuses || "-" }),
                ]))
                : [emptyRow(4, "No worn equipment found.")];

            const upList = arm.upgrades.length
                ? arm.upgrades.map((u) => el("div", { className: "portal-list-row", style: "flex-direction:column; gap:3px;" }, [
                    el("div", { style: "display:flex; justify-content:space-between; width:100%; gap:10px;" }, [
                        el("strong", { text: `[${u.slot_label}] ${u.recommended_item}` }),
                        el("span", { className: "portal-tag portal-tag-ok", text: u.reason }),
                    ]),
                    el("div", { className: "muted", style: "font-size:0.78rem;", text: `Replaces: ${u.current_item} ${DOT} Source: ${u.source}` }),
                ]))
                : [el("p", { className: "muted", text: "Your gear is already at the top of your level bracket." })];

            body.replaceChildren(el("div", { className: "portal-grid-2" }, [
                el("section", { className: "portal-panel" }, [el("span", { className: "eyebrow", text: "Equipped" }), el("h2", { text: "Current Gear" }), table(["Slot", "Item", "Lv", "Bonuses"], eqRows)]),
                el("section", { className: "portal-panel" }, [el("span", { className: "eyebrow", text: `For a level ${arm.level} ${arm.class_name}` }), el("h2", { text: "Recommended Upgrades" }), ...upList]),
            ]));
        } else if (P.charTab === "leveling") {
            const steps = arm.next_steps.map((s, i) => el("div", { className: "portal-list-row", style: "flex-direction:column; gap:3px;" }, [
                el("strong", { text: `${s.done ? "[x]" : `0${i + 1}.`} ${s.title}` }),
                el("div", { className: "muted", style: "font-size:0.8rem;", text: s.detail }),
            ]));
            const areaRows = arm.recommended_areas.length
                ? arm.recommended_areas.map((a) => el("tr", {}, [
                    el("td", {}, [el("strong", { text: a.area })]),
                    el("td", { text: `${a.min_level}-${a.max_level}` }),
                    el("td", { className: "muted", text: (a.targets || []).join(", ") }),
                ]))
                : [emptyRow(3, "Open World Compendium -> Leveling for the full lists.")];

            body.replaceChildren(el("div", { className: "portal-grid-2" }, [
                el("section", { className: "portal-panel" }, [el("span", { className: "eyebrow", text: `Level ${arm.level} Guidance` }), el("h2", { text: "Next Steps" }), ...steps]),
                el("section", { className: "portal-panel" }, [
                    el("span", { className: "eyebrow", text: "Good Hunting" }),
                    el("h2", { text: "Recommended Leveling Areas" }),
                    table(["Area", "Levels", "Notable Targets"], areaRows),
                ]),
            ]));
        } else if (P.charTab === "stats") {
            const statPairs = [
                ["Time Played", arm.stats.played_formatted],
                ["Mobs Killed", Number(arm.stats.mob_kills).toLocaleString()],
                ["Quests Completed", Number(arm.stats.quests_completed).toLocaleString()],
                ["Quest Streak", arm.stats.quest_streak],
                ["Best Dungeon Tier", arm.stats.dungeon_tier_best],
                ["Deaths", arm.stats.deaths],
                ["Last Session Kills / Deaths", `${arm.stats.last_session_kills} / ${arm.stats.last_session_deaths}`],
                ["Remorts", arm.num_remorts],
            ];
            const achRows = arm.achievements.earned.length
                ? arm.achievements.earned.map((a) => el("div", { className: "portal-list-row" }, [
                    el("strong", { text: a.name }),
                    el("span", { className: "muted", text: relTime(a.earned_at) }),
                ]))
                : [el("p", { className: "muted", text: "No achievements earned yet." })];

            body.replaceChildren(el("div", { className: "portal-grid-2" }, [
                el("section", { className: "portal-panel" }, [
                    el("span", { className: "eyebrow", text: "Lifetime Record" }),
                    el("h2", { text: "Play Statistics" }),
                    ...statPairs.map(([k, v]) => el("div", { className: "portal-list-row" }, [el("span", { className: "muted", text: k }), el("strong", { text: v })])),
                ]),
                el("section", { className: "portal-panel" }, [
                    el("span", { className: "eyebrow", text: `${arm.achievements.earned_count} Earned` }),
                    el("h2", { text: "Achievements" }),
                    ...achRows,
                ]),
            ]));
        } else {
            const bAreas = arm.bestiary.areas.length
                ? arm.bestiary.areas.map((a) => {
                    const filled = Math.max(0, Math.min(10, Math.round((a.pct || 0) / 10)));
                    const bar = "[" + "#".repeat(filled) + ".".repeat(10 - filled) + `] ${a.pct}%`;
                    return el("div", { className: "portal-list-row" }, [
                        el("div", {}, [el("strong", { text: a.area }), el("div", { className: "muted", style: "font-size:0.76rem;", text: `${a.slain}/${a.total} slain ${DOT} ${a.seen} seen` })]),
                        el("span", { className: "ascii-bar", text: bar }),
                    ]);
                })
                : [el("p", { className: "muted", text: "No bestiary entries yet." })];

            const invAll = [...(arm.inventory || []), ...(arm.stash || [])];
            const invRows = invAll.length
                ? invAll.map((it) => el("tr", {}, [
                    el("td", {}, [el("strong", { text: it.name })]),
                    el("td", { className: "muted", text: it.location }),
                    el("td", { text: it.level || "-" }),
                ]))
                : [emptyRow(3, "No carried or stashed items.")];

            body.replaceChildren(el("div", { className: "portal-grid-2" }, [
                el("section", { className: "portal-panel" }, [
                    el("span", { className: "eyebrow", text: `${arm.bestiary.slain_count} / ${arm.bestiary.total_tracked || "?"} Slain` }),
                    el("h2", { text: "Bestiary Progress" }),
                    ...bAreas,
                ]),
                el("section", { className: "portal-panel" }, [
                    el("span", { className: "eyebrow", text: `${invAll.length} Items` }),
                    el("h2", { text: "Inventory & Stash" }),
                    table(["Item", "Where", "Lv"], invRows),
                ]),
            ]));
        }
    }

    function openLinkCharDialog(name = "") {
        if (!P.user) { openUserAuth("login"); return; }
        byId("link-char-err").textContent = "";
        byId("link-char-name").value = name;
        byId("link-char-pass").value = "";
        byId("link-char-title").textContent = name ? `Re-verify ${name}` : "Link Character";
        const dlg = byId("link-char-dialog");
        if (!dlg.open) dlg.showModal();
        window.setTimeout(() => byId(name ? "link-char-pass" : "link-char-name").focus(), 0);
    }

    async function unlinkCharacter(charName) {
        if (!window.confirm(`Unlink ${charName} from your website account?`)) return;
        try {
            await req(`/api/account/characters/${encodeURIComponent(charName)}`, { method: "DELETE" });
            toast(`Unlinked ${charName}.`, "success");
            P.armoryCache.delete(charName);
            P.activeChar = "";
            await loadMe(false);
            await loadCharactersView();
        } catch (err) {
            toast(err.message, "error");
        }
    }

    /* ========================================================== MESSAGE BOARD */

    function needsConfirmedEmail() {
        if (!P.user) { openUserAuth("login"); return true; }
        if (!P.user.email_verified) {
            toast("Confirm your email address first.", "error");
            return true;
        }
        return false;
    }

    async function loadBoard() {
        renderVerifyBanners();
        const feedWrap = byId("board-feed-wrap");
        const detWrap = byId("board-detail-wrap");
        if (P.activePostId) {
            feedWrap.hidden = true;
            detWrap.hidden = false;
            try {
                const { post } = await req(`/api/board/posts/${P.activePostId}`);
                renderPostDetail(post);
            } catch (err) {
                P.activePostId = null;
                toast(err.message, "error");
                await loadBoard();
            }
            return;
        }
        feedWrap.hidden = false;
        detWrap.hidden = true;
        const listEl = byId("board-post-list");
        listEl.replaceChildren(el("p", { className: "muted", text: "Loading posts..." }));
        try {
            const qs = new URLSearchParams({ sort: P.boardSort, flair: P.boardFlair });
            const { posts } = await req(`/api/board/posts?${qs}`);
            if (!posts.length) {
                listEl.replaceChildren(el("p", { className: "muted", style: "padding:16px 0;", text: "No posts yet. Start the first thread!" }));
                return;
            }
            listEl.replaceChildren(...posts.map((p) => renderPostRow(p)));
        } catch (err) {
            listEl.replaceChildren(el("p", { className: "form-error", text: err.message }));
        }
    }

    async function voteOn(kind, id, desired, current) {
        if (needsConfirmedEmail()) return;
        const nextVal = current === desired ? 0 : desired;
        const url = kind === "post" ? `/api/board/posts/${id}/vote` : `/api/board/comments/${id}/vote`;
        try {
            await req(url, { method: "POST", json: { value: nextVal } });
            await loadBoard();
        } catch (err) {
            toast(err.message, "error");
        }
    }

    function voteColumn(kind, id, score, myVote) {
        return el("div", { className: "vote-col" }, [
            el("button", {
                className: `vote-btn${myVote === 1 ? " is-up" : ""}`,
                type: "button",
                text: UP,
                title: "Upvote",
                on: { click: (e) => { e.stopPropagation(); void voteOn(kind, id, 1, myVote); } },
            }),
            el("span", { className: `vote-score${myVote === 1 ? " is-up" : myVote === -1 ? " is-down" : ""}`, text: score }),
            el("button", {
                className: `vote-btn${myVote === -1 ? " is-down" : ""}`,
                type: "button",
                text: DOWN,
                title: "Downvote",
                on: { click: (e) => { e.stopPropagation(); void voteOn(kind, id, -1, myVote); } },
            }),
        ]);
    }

    function flairClass(flair) {
        return `portal-tag portal-tag-${String(flair || "").toLowerCase().replace(/[^a-z]/g, "")}`;
    }

    function renderPostRow(p) {
        return el("article", { className: "post-row" }, [
            voteColumn("post", p.id, p.score, p.my_vote),
            el("div", { className: "post-main", on: { click: () => { P.activePostId = p.id; void loadBoard(); } } }, [
                el("div", { className: "post-meta" }, [
                    el("span", { className: flairClass(p.flair), text: p.flair }),
                    p.pinned ? el("span", { style: "color:var(--toc-ember-bright);", text: "[PINNED]" }) : null,
                    p.locked ? el("span", { className: "portal-tag portal-tag-warn", text: "LOCKED" }) : null,
                    el("img", { className: "portal-avatar portal-avatar-sm", src: avatarSrc(p.author_avatar_url, p.author), alt: "" }),
                    el("strong", { text: p.author }),
                    p.char_badge ? el("span", { className: "portal-tag", text: p.char_badge }) : null,
                    el("span", { text: `${DOT} ${relTime(p.created_at)}` }),
                ]),
                el("h3", { className: "post-title", text: p.title }),
                el("p", { className: "post-snippet", text: p.body.length > 220 ? `${p.body.slice(0, 220)}...` : p.body }),
                el("div", { className: "muted", style: "font-size:0.74rem;", text: `${p.comment_count} comment${p.comment_count === 1 ? "" : "s"} ${DOT} open thread ->` }),
            ]),
        ]);
    }

    function renderCommentNode(postId, c, locked) {
        const collapsed = P.collapsedComments.has(c.id);
        const replyWrap = el("div", { style: "margin-top:8px;", attrs: { hidden: "" } });
        const replyTa = el("textarea", { placeholder: `Reply to ${c.author}...`, style: "min-height:64px; margin-bottom:6px;" });
        replyWrap.append(
            replyTa,
            el("div", { style: "display:flex; gap:8px;" }, [
                el("button", {
                    className: "button button-primary compact",
                    type: "button",
                    text: "Post Reply",
                    on: {
                        click: async () => {
                            const txt = replyTa.value.trim();
                            if (!txt || needsConfirmedEmail()) return;
                            try {
                                await req(`/api/board/posts/${postId}/comments`, {
                                    method: "POST",
                                    json: { body: txt, parent_id: c.id, char_badge: P.user?.default_character || "" },
                                });
                                await loadBoard();
                            } catch (err) {
                                toast(err.message, "error");
                            }
                        },
                    },
                }),
                el("button", { className: "button button-secondary compact", type: "button", text: "Cancel", on: { click: () => { replyWrap.hidden = true; } } }),
            ])
        );

        return el("div", { className: "comment-node" }, [
            el("div", { className: "comment-head" }, [
                el("button", {
                    className: "vote-btn",
                    type: "button",
                    text: collapsed ? "[+]" : "[-]",
                    title: collapsed ? "Expand" : "Collapse",
                    on: {
                        click: () => {
                            if (collapsed) P.collapsedComments.delete(c.id);
                            else P.collapsedComments.add(c.id);
                            void loadBoard();
                        },
                    },
                }),
                el("img", { className: "portal-avatar portal-avatar-sm", src: avatarSrc(c.author_avatar_url, c.author), alt: "" }),
                el("strong", { text: c.author }),
                c.char_badge ? el("span", { className: "portal-tag", text: c.char_badge }) : null,
                el("span", { text: `${DOT} ${relTime(c.created_at)}` }),
            ]),
            collapsed ? null : el("div", { style: "padding-left:22px;" }, [
                el("div", { className: "comment-body", text: c.body }),
                el("div", { className: "comment-foot" }, [
                    el("button", {
                        className: `vote-btn${c.my_vote === 1 ? " is-up" : ""}`,
                        type: "button",
                        text: UP,
                        on: { click: () => void voteOn("comment", c.id, 1, c.my_vote) },
                    }),
                    el("span", { className: `vote-score${c.my_vote === 1 ? " is-up" : c.my_vote === -1 ? " is-down" : ""}`, text: c.score }),
                    el("button", {
                        className: `vote-btn${c.my_vote === -1 ? " is-down" : ""}`,
                        type: "button",
                        text: DOWN,
                        on: { click: () => void voteOn("comment", c.id, -1, c.my_vote) },
                    }),
                    locked ? null : el("button", {
                        className: "text-button",
                        type: "button",
                        text: "reply",
                        on: {
                            click: () => {
                                if (needsConfirmedEmail()) return;
                                replyWrap.hidden = !replyWrap.hidden;
                            },
                        },
                    }),
                ]),
                replyWrap,
                c.replies?.length ? el("div", { className: "comment-children" }, c.replies.map((r) => renderCommentNode(postId, r, locked))) : null,
            ]),
        ]);
    }

    function renderPostDetail(p) {
        const wrap = byId("board-detail-wrap");
        const topTa = el("textarea", { placeholder: "Add a comment...", style: "min-height:76px; margin-bottom:8px;" });
        const canDelete = P.isAdmin || (P.user && P.user.username === p.author);

        wrap.replaceChildren(
            el("div", { style: "margin-bottom:12px;" }, [
                el("button", { className: "button button-secondary compact", type: "button", text: "<- Back to Board", on: { click: () => { P.activePostId = null; void loadBoard(); } } }),
            ]),
            el("section", { className: "portal-panel", style: "padding:0;" }, [
                el("div", { className: "post-row", style: "border-bottom:0;" }, [
                    voteColumn("post", p.id, p.score, p.my_vote),
                    el("div", { className: "post-main", style: "cursor:default;" }, [
                        el("div", { className: "post-meta" }, [
                            el("span", { className: flairClass(p.flair), text: p.flair }),
                            p.pinned ? el("span", { style: "color:var(--toc-ember-bright);", text: "[PINNED]" }) : null,
                            p.locked ? el("span", { className: "portal-tag portal-tag-warn", text: "LOCKED" }) : null,
                            el("img", { className: "portal-avatar portal-avatar-sm", src: avatarSrc(p.author_avatar_url, p.author), alt: "" }),
                            el("strong", { text: p.author }),
                            p.char_badge ? el("span", { className: "portal-tag", text: p.char_badge }) : null,
                            el("span", { text: `${DOT} ${relTime(p.created_at)}` }),
                        ]),
                        el("h2", { text: p.title, style: "text-transform:none; letter-spacing:0;" }),
                        el("div", { style: "white-space:pre-wrap; margin:10px 0 12px;", text: p.body }),
                        canDelete ? el("button", {
                            className: "button button-danger compact",
                            type: "button",
                            text: "Delete Post",
                            on: {
                                click: async () => {
                                    if (!window.confirm("Delete this post?")) return;
                                    try {
                                        await req(`/api/board/posts/${p.id}`, { method: "DELETE" });
                                        P.activePostId = null;
                                        toast("Post deleted.", "success");
                                        await loadBoard();
                                    } catch (err) {
                                        toast(err.message, "error");
                                    }
                                },
                            },
                        }) : null,
                    ]),
                ]),
            ]),
            p.locked ? el("p", { className: "muted", text: "A moderator locked this thread." }) : el("section", { className: "portal-panel" }, [
                topTa,
                el("button", {
                    className: "button button-primary compact",
                    type: "button",
                    text: "Post Comment",
                    on: {
                        click: async () => {
                            if (needsConfirmedEmail()) return;
                            const txt = topTa.value.trim();
                            if (!txt) return;
                            try {
                                await req(`/api/board/posts/${p.id}/comments`, {
                                    method: "POST",
                                    json: { body: txt, char_badge: P.user.default_character || "" },
                                });
                                await loadBoard();
                            } catch (err) {
                                toast(err.message, "error");
                            }
                        },
                    },
                }),
            ]),
            el("section", {}, [
                el("h2", { text: `Comments (${p.comment_count})` }),
                ...(p.comments.length ? p.comments.map((c) => renderCommentNode(p.id, c, p.locked)) : [el("p", { className: "muted", text: "No comments yet." })]),
            ])
        );
    }

    /* ============================================================ HELP & BUGS */

    function renderTicketThumbs() {
        const box = byId("ticket-thumbs");
        if (!box) return;
        box.replaceChildren(...P.pendingFiles.map((entry, idx) => el("div", { className: "thumb-item" }, [
            el("img", { src: entry.url, alt: "Preview", on: { click: () => openLightbox(entry.url) } }),
            el("button", {
                className: "thumb-del",
                type: "button",
                text: "x",
                title: "Remove",
                on: {
                    click: () => {
                        URL.revokeObjectURL(entry.url);
                        P.pendingFiles.splice(idx, 1);
                        renderTicketThumbs();
                    },
                },
            }),
        ])));
    }

    async function loadHelpView() {
        renderVerifyBanners();
        byId("help-signed-out").hidden = Boolean(P.user);
        byId("help-signed-in").hidden = !P.user;
        if (!P.user) return;
        const list = byId("user-ticket-list");
        try {
            const { tickets } = await req("/api/tickets");
            if (!tickets.length) {
                list.replaceChildren(el("p", { className: "muted", text: "No tickets yet." }));
                return;
            }
            list.replaceChildren(...tickets.map((t) => renderTicketCard(t, false)));
        } catch (err) {
            list.replaceChildren(el("p", { className: "form-error", text: err.message }));
        }
    }

    function renderTicketCard(t, isAdmin) {
        const tagCls = t.status === "Resolved" ? "portal-tag portal-tag-ok" : "portal-tag portal-tag-warn";
        const children = [
            el("div", { style: "display:flex; justify-content:space-between; gap:10px; align-items:baseline; margin-bottom:4px;" }, [
                el("strong", { text: `${t.code} ${DOT} ${t.title}` }),
                el("span", { className: tagCls, text: t.status }),
            ]),
            el("div", { className: "muted", style: "font-size:0.74rem; margin-bottom:8px;", text: `${t.author} ${DOT} ${t.category}${t.char_context ? ` ${DOT} ${t.char_context}` : ""} ${DOT} ${relTime(t.created_at)}` }),
            el("p", { style: "white-space:pre-wrap; margin-bottom:8px;", text: t.body }),
        ];
        if (t.attachments?.length) {
            children.push(el("div", { className: "thumb-grid" }, t.attachments.map((a) => el("div", { className: "thumb-item" }, [
                el("img", { src: a.url, alt: "Screenshot", on: { click: () => openLightbox(a.url) } }),
            ]))));
        }
        if (t.staff_reply) {
            children.push(el("div", {
                style: "margin-top:8px; padding-top:8px; border-top:1px dashed var(--toc-rule); color:var(--green); font-size:0.82rem;",
                text: `Staff (${t.replied_by || "Admin"}): ${t.staff_reply}`,
            }));
        }
        if (isAdmin) {
            const stSel = el("select", { style: "width:auto;" }, ["Open", "In Progress", "Resolved"].map((s) => el("option", { value: s, text: s })));
            stSel.value = t.status;
            const repIn = el("input", { type: "text", value: t.staff_reply || "", placeholder: "Staff reply (emailed to the player)..." });
            children.push(el("div", { style: "display:flex; gap:8px; margin-top:10px; flex-wrap:wrap;" }, [
                stSel,
                el("div", { style: "flex:1; min-width:180px;" }, [repIn]),
                el("button", {
                    className: "button button-primary compact",
                    type: "button",
                    text: "Update Ticket",
                    on: {
                        click: async () => {
                            try {
                                const r = await req(`/api/admin/tickets/${t.id}`, {
                                    method: "PATCH",
                                    json: { status: stSel.value, staff_reply: repIn.value },
                                });
                                toast(`Updated ${t.code}${r.email_sent ? " (emailed the player)" : ""}.`, "success");
                                await loadAdminAccountsView();
                            } catch (err) {
                                toast(err.message, "error");
                            }
                        },
                    },
                }),
            ]));
        }
        return el("section", { className: "portal-panel" }, children);
    }

    /* ============================================================ PROFILE VIEW */

    function loadProfileView() {
        byId("profile-signed-out").hidden = Boolean(P.user);
        byId("profile-signed-in").hidden = !P.user;
        if (!P.user) return;
        byId("profile-avatar-img").src = avatarSrc(P.user.avatar_url, P.user.username);
        let label = P.user.username;
        if (P.user.is_admin) label += ` [${staffLabel(P.user)}]`;
        byId("profile-username-label").textContent = label;
        byId("profile-email-status").textContent = `${P.user.email} ${DOT} ${P.user.email_verified ? "Confirmed" : "Not confirmed"}`;
        byId("profile-resend-btn").hidden = Boolean(P.user.email_verified);
        byId("profile-bio").value = P.user.bio || "";
        byId("profile-notify-board").checked = Boolean(P.user.notify_board);
        byId("profile-notify-tickets").checked = Boolean(P.user.notify_tickets);
        syncCharDropdowns();
    }

    /* ====================================================== ADMIN ACCOUNTS VIEW */

    function adminButton(text, className, onClick, style) {
        return el("button", { className: `button ${className} compact`, type: "button", text, style, on: { click: onClick } });
    }

    async function renderAdminUsers(body) {
        const { users } = await req(`/api/admin/users?q=${encodeURIComponent(P.adminUserQuery)}`);
        const searchIn = el("input", {
            type: "search",
            value: P.adminUserQuery,
            placeholder: "Filter by username, email or linked character...",
            style: "max-width:360px;",
        });
        let timer;
        searchIn.addEventListener("input", () => {
            P.adminUserQuery = searchIn.value;
            clearTimeout(timer);
            timer = setTimeout(() => void loadAdminAccountsView(), 220);
        });

        const rows = users.length ? users.map((u) => {
            const top = (u.characters || []).filter((c) => !c.stale)
                .reduce((best, c) => ((c.rank || 0) > best.rank ? { rank: c.rank || 0, name: c.name } : best), { rank: 0, name: "" });
            const charNames = (u.characters || []).map((c) => (c.stale ? `${c.name} (re-verify)` : c.name)).join(", ");

            return el("tr", {}, [
                el("td", {}, [
                    el("strong", { text: u.username }),
                    el("div", { className: "muted", style: "font-size:0.72rem;", text: `Last seen: ${relTime(u.last_login_at)}` }),
                ]),
                el("td", {}, [
                    el("div", { text: u.email }),
                    el("span", { className: `portal-tag ${u.email_verified ? "portal-tag-ok" : "portal-tag-warn"}`, text: u.email_verified ? "Confirmed" : "Unconfirmed" }),
                ]),
                el("td", { className: "muted", text: charNames || "-" }),
                el("td", {}, [
                    top.rank >= 60
                        ? el("strong", { text: `Rank ${top.rank}`, title: "From the immortal this account links, as the game ranks it" })
                        : el("span", { className: "muted", text: "Player" }),
                    top.rank >= 60
                        ? el("div", { className: "muted", style: "font-size:0.72rem;", text: top.name })
                        : null,
                    top.rank >= 60 && !u.is_admin
                        ? el("div", { className: "admin-inactive-note", text: "inactive", title: "Needs a confirmed email and an account that is not blocked" })
                        : null,
                ]),
                el("td", {}, [
                    el("span", { className: `portal-tag ${u.is_blocked ? "portal-tag-bad" : "portal-tag-ok"}`, text: u.is_blocked ? "Blocked" : "Active" }),
                ]),
                el("td", { style: "white-space:nowrap;" }, [
                    adminButton("Reset PW", "button-secondary", async () => {
                        try {
                            const r = await req(`/api/admin/users/${u.id}/reset-password`, { method: "POST" });
                            toast(r.email_sent ? `Reset link sent to ${u.email}.` : "Reset link made, but email is not set up on the server.", r.email_sent ? "success" : "error");
                        } catch (err) {
                            toast(err.message, "error");
                        }
                    }, "margin-right:6px;"),
                    adminButton(u.is_blocked ? "Unblock" : "Block", u.is_blocked ? "button-secondary" : "button-danger", async () => {
                        try {
                            await req(`/api/admin/users/${u.id}`, { method: "PATCH", json: { is_blocked: !u.is_blocked } });
                            toast(u.is_blocked ? `Unblocked ${u.username}.` : `Blocked ${u.username} and signed them out.`, "success");
                            await loadAdminAccountsView();
                        } catch (err) {
                            toast(err.message, "error");
                        }
                    }),
                ]),
            ]);
        }) : [emptyRow(6, "No website accounts yet.")];

        body.replaceChildren(el("section", { className: "portal-panel" }, [
            el("div", { style: "display:flex; justify-content:space-between; align-items:center; gap:12px; flex-wrap:wrap; margin-bottom:14px;" }, [
                el("div", {}, [el("span", { className: "eyebrow", text: "Website Accounts" }), el("h2", { text: `Accounts (${users.length})` })]),
                searchIn,
            ]),
            el("div", { className: "table-frame borderless" }, [
                table(["User", "Email", "Linked Characters", "Staff Rank", "Status", "Actions"], rows),
            ]),
        ]));
    }

    async function renderAdminModeration(body) {
        const { posts } = await req("/api/board/posts?sort=new&limit=100");
        const patch = async (id, json, okMsg) => {
            try {
                await req(`/api/admin/board/posts/${id}`, { method: "PATCH", json });
                if (okMsg) toast(okMsg, "success");
                await loadAdminAccountsView();
            } catch (err) {
                toast(err.message, "error");
            }
        };
        const rows = posts.length ? posts.map((p) => el("tr", {}, [
            el("td", {}, [el("span", { className: flairClass(p.flair), text: p.flair })]),
            el("td", {}, [el("strong", { text: p.title })]),
            el("td", { className: "muted", text: p.author }),
            el("td", { text: p.score }),
            el("td", { style: "white-space:nowrap;" }, [
                adminButton(p.pinned ? "Unpin" : "Pin", "button-secondary", () => void patch(p.id, { pinned: !p.pinned }), "margin-right:6px;"),
                adminButton(p.locked ? "Unlock" : "Lock", "button-secondary", () => void patch(p.id, { locked: !p.locked }), "margin-right:6px;"),
                adminButton("Remove", "button-danger", () => {
                    if (window.confirm(`Remove "${p.title}"?`)) void patch(p.id, { deleted: true }, "Post removed.");
                }),
            ]),
        ])) : [emptyRow(5, "No board posts yet.")];

        body.replaceChildren(el("section", { className: "portal-panel" }, [
            el("span", { className: "eyebrow", text: "Tavern Board" }),
            el("h2", { text: "Moderation" }),
            table(["Flair", "Title", "Author", "Score", "Actions"], rows),
        ]));
    }

    async function loadAdminAccountsView() {
        if (!window.TocApp?.isAuthenticated?.()) return;
        // Web accounts are the creator's (rank 72); tickets and the board are any immortal's.
        const canAccounts = Boolean(window.TocApp?.can?.("accounts"));
        if (!canAccounts && P.adminTab === "users") P.adminTab = "tickets";
        all("#admin-accounts-subtabs [data-atab]").forEach((b) => {
            b.classList.toggle("is-active", b.dataset.atab === P.adminTab);
            if (b.dataset.atab === "users") b.hidden = !canAccounts;
        });
        const body = byId("admin-accounts-body");
        body.replaceChildren(el("p", { className: "muted", text: "Loading..." }));
        try {
            if (P.adminTab === "users") {
                await renderAdminUsers(body);
            } else if (P.adminTab === "tickets") {
                const { tickets } = await req("/api/admin/tickets");
                body.replaceChildren(...(tickets.length
                    ? tickets.map((t) => renderTicketCard(t, true))
                    : [el("section", { className: "portal-panel" }, [el("p", { className: "muted", text: "No support tickets yet." })])]));
            } else {
                await renderAdminModeration(body);
            }
        } catch (err) {
            body.replaceChildren(el("p", { className: "form-error", text: err.message }));
        }
    }

    function openLightbox(src) {
        byId("lightbox-img").src = src;
        byId("image-lightbox-dialog").showModal();
    }

    /* ============================================================ EVENT WIRING */

    function closeOn(buttonId, dialogId) {
        byId(buttonId)?.addEventListener("click", () => byId(dialogId).close());
    }

    function bindEvents() {
        all("[data-theme-choice]").forEach((btn) => {
            btn.addEventListener("click", () => applyTheme(btn.dataset.themeChoice, true));
        });
        all("[data-resend-verify]").forEach((btn) => {
            btn.addEventListener("click", () => void resendVerification());
        });

        byId("portal-account-btn")?.addEventListener("click", () => {
            if (P.user) window.TocApp?.navigate("profile");
            else openUserAuth("login");
        });

        byId("chars-signin-btn")?.addEventListener("click", () => openUserAuth("login"));
        byId("help-signin-btn")?.addEventListener("click", () => openUserAuth("login"));
        byId("prof-signin-btn")?.addEventListener("click", () => openUserAuth("login"));
        byId("prof-register-btn")?.addEventListener("click", () => openUserAuth("register"));
        byId("prof-reset-btn")?.addEventListener("click", () => openUserAuth("forgot"));

        closeOn("uauth-close", "user-auth-dialog");
        all("#uauth-tabs [data-uauth]").forEach((b) => b.addEventListener("click", () => openUserAuth(b.dataset.uauth)));

        byId("uauth-login-form")?.addEventListener("submit", async (e) => {
            e.preventDefault();
            byId("uauth-login-err").textContent = "";
            try {
                await req("/api/auth/login", {
                    method: "POST",
                    json: { identifier: byId("uauth-login-id").value.trim(), password: byId("uauth-login-pw").value },
                });
                byId("user-auth-dialog").close();
                byId("uauth-login-pw").value = "";
                await loadMe(true);
                toast(`Welcome back, ${P.user?.username || "adventurer"}!`, "success");
                refreshActivePortalView();
            } catch (err) {
                byId("uauth-login-err").textContent = err.message;
            }
        });

        byId("uauth-register-form")?.addEventListener("submit", async (e) => {
            e.preventDefault();
            byId("uauth-reg-err").textContent = "";
            try {
                const res = await req("/api/auth/register", {
                    method: "POST",
                    json: {
                        username: byId("uauth-reg-user").value.trim(),
                        email: byId("uauth-reg-email").value.trim(),
                        password: byId("uauth-reg-pw").value,
                    },
                });
                byId("user-auth-dialog").close();
                byId("uauth-reg-pw").value = "";
                await loadMe(true);
                toast(res.verification_email_sent
                    ? "Account created. Check your email for the confirmation link."
                    : "Account created.", "success");
                refreshActivePortalView();
            } catch (err) {
                byId("uauth-reg-err").textContent = err.message;
            }
        });

        byId("uauth-forgot-form")?.addEventListener("submit", async (e) => {
            e.preventDefault();
            byId("uauth-forgot-err").textContent = "";
            try {
                const res = await req("/api/auth/forgot-password", {
                    method: "POST",
                    json: { identifier: byId("uauth-forgot-id").value.trim() },
                });
                byId("user-auth-dialog").close();
                toast(res.message || "Reset email sent.", "success");
            } catch (err) {
                byId("uauth-forgot-err").textContent = err.message;
            }
        });

        byId("uauth-reset-form")?.addEventListener("submit", async (e) => {
            e.preventDefault();
            byId("uauth-reset-err").textContent = "";
            try {
                await req("/api/auth/reset-password", {
                    method: "POST",
                    json: { token: byId("uauth-reset-token").value, new_password: byId("uauth-reset-pw").value },
                });
                byId("uauth-reset-pw").value = "";
                toast("Password updated. Sign in with your new password.", "success");
                await loadMe(false);
                openUserAuth("login");
            } catch (err) {
                byId("uauth-reset-err").textContent = err.message;
            }
        });

        // Link (or re-verify) a character
        closeOn("link-char-close", "link-char-dialog");
        closeOn("link-char-cancel", "link-char-dialog");
        byId("link-char-form")?.addEventListener("submit", async (e) => {
            e.preventDefault();
            byId("link-char-err").textContent = "";
            try {
                const res = await req("/api/account/characters/link", {
                    method: "POST",
                    json: {
                        character_name: byId("link-char-name").value.trim(),
                        password: byId("link-char-pass").value,
                    },
                });
                byId("link-char-pass").value = "";
                byId("link-char-dialog").close();
                P.activeChar = res.linked;
                P.armoryCache.delete(res.linked);
                await loadMe(false);
                toast(`Verified and linked ${res.linked}.`, "success");
                refreshActivePortalView();
            } catch (err) {
                byId("link-char-err").textContent = err.message;
            }
        });

        all("#char-subtabs [data-ctab]").forEach((b) => {
            b.addEventListener("click", () => {
                P.charTab = b.dataset.ctab;
                const cached = P.armoryCache.get(P.activeChar);
                if (cached) renderArmory(cached);
                else void loadCharactersView();
            });
        });

        // Message board controls
        all("#board-sort-group [data-bsort]").forEach((b) => {
            b.addEventListener("click", () => {
                P.boardSort = b.dataset.bsort;
                all("#board-sort-group [data-bsort]").forEach((x) => x.classList.toggle("is-active", x === b));
                void loadBoard();
            });
        });
        all("#board-flair-group [data-bflair]").forEach((b) => {
            b.addEventListener("click", () => {
                P.boardFlair = b.dataset.bflair;
                all("#board-flair-group [data-bflair]").forEach((x) => x.classList.toggle("is-active", x === b));
                void loadBoard();
            });
        });
        const openNewPost = () => {
            if (needsConfirmedEmail()) return;
            byId("new-post-err").textContent = "";
            byId("new-post-title").value = "";
            byId("new-post-body").value = "";
            // Only staff post News (the server refuses it from anyone else).
            const flair = byId("new-post-flair");
            const news = flair?.querySelector('option[value="News"]');
            if (news) {
                news.hidden = news.disabled = !P.isAdmin;
                if (!P.isAdmin && flair.value === "News") flair.value = "LFG";
            }
            byId("new-post-dialog").showModal();
        };
        byId("board-new-post-btn")?.addEventListener("click", openNewPost);
        byId("board-sidebar-new-btn")?.addEventListener("click", openNewPost);
        closeOn("new-post-close", "new-post-dialog");
        closeOn("new-post-cancel", "new-post-dialog");
        byId("new-post-form")?.addEventListener("submit", async (e) => {
            e.preventDefault();
            byId("new-post-err").textContent = "";
            try {
                const { post } = await req("/api/board/posts", {
                    method: "POST",
                    json: {
                        flair: byId("new-post-flair").value,
                        char_badge: byId("new-post-char").value,
                        title: byId("new-post-title").value.trim(),
                        body: byId("new-post-body").value.trim(),
                    },
                });
                byId("new-post-dialog").close();
                P.activePostId = post.id;
                toast("Posted to the board.", "success");
                await loadBoard();
            } catch (err) {
                byId("new-post-err").textContent = err.message;
            }
        });

        // Help & Bugs uploads and form
        byId("ticket-upload-zone")?.addEventListener("click", () => byId("ticket-file-input").click());
        byId("ticket-file-input")?.addEventListener("change", (e) => {
            const files = Array.from(e.target.files || []);
            for (const f of files) {
                if (P.pendingFiles.length >= 3) break;
                P.pendingFiles.push({ file: f, url: URL.createObjectURL(f) });
            }
            e.target.value = "";
            renderTicketThumbs();
        });
        byId("ticket-form")?.addEventListener("submit", async (e) => {
            e.preventDefault();
            if (needsConfirmedEmail()) return;
            try {
                const { ticket } = await req("/api/tickets", {
                    method: "POST",
                    json: {
                        category: byId("ticket-cat").value,
                        char_context: byId("ticket-char").value,
                        title: byId("ticket-title").value.trim(),
                        body: byId("ticket-body").value.trim(),
                    },
                });
                const failed = [];
                for (const entry of P.pendingFiles) {
                    try {
                        await req(`/api/tickets/${ticket.id}/attachments`, {
                            method: "POST",
                            headers: { "Content-Type": entry.file.type || "application/octet-stream" },
                            body: entry.file,
                        });
                    } catch (err) {
                        failed.push(`${entry.file.name}: ${err.message}`);
                    }
                    URL.revokeObjectURL(entry.url);
                }
                P.pendingFiles = [];
                renderTicketThumbs();
                byId("ticket-title").value = "";
                byId("ticket-body").value = "";
                toast(`Ticket ${ticket.code} sent.`, "success");
                if (failed.length) toast(`Some screenshots were not attached: ${failed.join("; ")}`, "error");
                await loadHelpView();
            } catch (err) {
                toast(err.message, "error");
            }
        });

        // Profile controls
        byId("profile-avatar-btn")?.addEventListener("click", () => byId("profile-avatar-input").click());
        byId("profile-avatar-input")?.addEventListener("change", async (e) => {
            const file = e.target.files?.[0];
            e.target.value = "";
            if (!file) return;
            try {
                await req("/api/account/avatar", {
                    method: "POST",
                    headers: { "Content-Type": file.type || "application/octet-stream" },
                    body: file,
                });
                await loadMe(false);
                loadProfileView();
                toast("Profile photo updated.", "success");
            } catch (err) {
                toast(err.message, "error");
            }
        });
        byId("profile-form")?.addEventListener("submit", async (e) => {
            e.preventDefault();
            try {
                await req("/api/account/profile", {
                    method: "PATCH",
                    json: {
                        bio: byId("profile-bio").value,
                        default_character: byId("profile-default-char").value,
                        notify_board: byId("profile-notify-board").checked,
                        notify_tickets: byId("profile-notify-tickets").checked,
                    },
                });
                await loadMe(false);
                toast("Profile saved.", "success");
            } catch (err) {
                toast(err.message, "error");
            }
        });
        byId("profile-pw-reset-btn")?.addEventListener("click", async () => {
            if (!P.user) return;
            try {
                await req("/api/auth/forgot-password", { method: "POST", json: { identifier: P.user.email } });
                toast("Password reset link emailed.", "success");
            } catch (err) {
                toast(err.message, "error");
            }
        });
        byId("profile-link-char-btn")?.addEventListener("click", () => openLinkCharDialog());
        byId("profile-signout-btn")?.addEventListener("click", async () => {
            await req("/api/auth/logout", { method: "POST" }).catch(() => {});
            P.armoryCache.clear();
            await loadMe(false);
            loadProfileView();
            toast("Signed out.", "success");
        });

        // Admin accounts tabs
        all("#admin-accounts-subtabs [data-atab]").forEach((b) => {
            b.addEventListener("click", () => {
                P.adminTab = b.dataset.atab;
                void loadAdminAccountsView();
            });
        });

        closeOn("lightbox-close", "image-lightbox-dialog");
        closeOn("reset-char-pwd-close", "reset-char-pwd-dialog");
        closeOn("reset-char-pwd-cancel", "reset-char-pwd-dialog");
        byId("reset-char-pwd-form")?.addEventListener("submit", async (e) => {
            e.preventDefault();
            const errEl = byId("reset-char-pwd-err");
            const submitBtn = byId("reset-char-pwd-submit");
            errEl.textContent = "";
            const charName = byId("reset-char-pwd-name").value.trim();
            const webPw = byId("reset-char-pwd-web").value;
            const newPw = byId("reset-char-pwd-new").value;
            const newPw2 = byId("reset-char-pwd-new2").value;
            if (newPw.length < 5) {
                errEl.textContent = "New in-game password must be at least 5 characters.";
                return;
            }
            if (newPw.includes("~")) {
                errEl.textContent = "In-game password cannot contain '~'.";
                return;
            }
            if (newPw !== newPw2) {
                errEl.textContent = "New passwords do not match.";
                return;
            }
            submitBtn.disabled = true;
            try {
                await req(`/api/account/characters/${encodeURIComponent(charName)}/password`, {
                    method: "POST",
                    json: {
                        website_password: webPw,
                        new_password: newPw,
                        new_password_confirm: newPw2,
                    },
                });
                byId("reset-char-pwd-dialog").close();
                await loadMe(false);
                toast(`In-game password updated for ${charName}.`, "success");
            } catch (err) {
                errEl.textContent = err.message || "Could not reset game password.";
                if (err.status === 409) {
                    byId("reset-char-pwd-dialog").close();
                    await loadMe(false);
                    void loadCharactersView();
                    toast(err.message || "Link is stale; please re-verify this character.", "error");
                }
            } finally {
                submitBtn.disabled = false;
            }
        });

        // Follow app.js navigation and admin-auth changes.
        document.addEventListener("toc:view-changed", (e) => {
            const v = e.detail?.view;
            if (v === "characters") void loadCharactersView();
            else if (v === "board") void loadBoard();
            else if (v === "help") void loadHelpView();
            else if (v === "profile") loadProfileView();
            else if (v === "accounts") void loadAdminAccountsView();
        });
        document.addEventListener("toc:auth-changed", () => {
            void loadMe(false).then(() => {
                if (byId("accounts-view")?.classList.contains("is-active")) void loadAdminAccountsView();
            });
        });

        if (window.matchMedia) {
            const mq = window.matchMedia("(prefers-color-scheme: light)");
            const onChange = () => { if (P.theme === "system") applyTheme("system", false); };
            if (mq.addEventListener) mq.addEventListener("change", onChange);
        }
    }

    function refreshActivePortalView() {
        if (byId("characters-view")?.classList.contains("is-active")) void loadCharactersView();
        if (byId("board-view")?.classList.contains("is-active")) void loadBoard();
        if (byId("help-view")?.classList.contains("is-active")) void loadHelpView();
        if (byId("profile-view")?.classList.contains("is-active")) loadProfileView();
        if (byId("accounts-view")?.classList.contains("is-active")) void loadAdminAccountsView();
    }

    async function init() {
        applyTheme(P.theme, false);
        bindEvents();
        await loadMe(true);
        await handleUrlTokens();
        refreshActivePortalView();
    }

    window.TocPortal = {
        getUser: () => P.user,
        openAuth: (mode = "login") => openUserAuth(mode),
        refreshUser: () => loadMe(false),
        launchCharacter: (name) => launchCharacter(name),
        openArmory: (name) => {
            if (name) P.activeChar = name;
            window.TocApp?.navigate("characters");
        },
        resendVerification: () => resendVerification(),
    };

    void init();
})();
