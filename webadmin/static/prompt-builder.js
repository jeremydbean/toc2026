(() => {
    "use strict";

    // Guided gameplay PROMPT builder: standalone (#prompt-view) and embedded
    // inside the Create Character wizard (window.TocPromptBuilder.mount).
    // Tokens and colour slots come straight from /api/create/data (creation.json),
    // which is dumped from src/act_info.c's prompt_codes[] and src/color.c's col_table[].

    const byId = (id) => document.getElementById(id);

    const COLOR_SWATCH_DARK = {
        grey: "#7f8690",
        blue: "#4f86f7",
        green: "#45b97c",
        cyan: "#3ec5d0",
        red: "#e05252",
        magenta: "#c678dd",
        brown: "#c8964e",
        yellow: "#f2d06b",
        bright_grey: "#d5d1ca",
        bright_blue: "#76a9ff",
        bright_green: "#6be585",
        bright_cyan: "#6cf0f5",
        bright_red: "#ff7262",
        bright_magenta: "#ea96ff",
        white: "#ffffff",
        plain: "#d5d1ca",
    };

    const COLOR_SWATCH_LIGHT = {
        grey: "#5c626a",
        blue: "#1d4ed8",
        green: "#15803d",
        cyan: "#0e7490",
        red: "#b91c1c",
        magenta: "#9333ea",
        brown: "#8a5a18",
        yellow: "#9a6700",
        bright_grey: "#2b2623",
        bright_blue: "#1d4ed8",
        bright_green: "#166534",
        bright_cyan: "#0f766e",
        bright_red: "#c7351f",
        bright_magenta: "#7e22ce",
        white: "#111111",
        plain: "#1f1b18",
    };

    const SAMPLE = {
        h: "340", H: "420",
        m: "215", M: "280",
        v: "110", V: "120",
        e: "1450", X: "28450",
        g: "125", s: "40",
        r: "Market Square",
        R: "3014",
    };

    function buildPresets(promptMeta) {
        const byName = new Map();
        (promptMeta?.color_codes || []).forEach((c) => byName.set(c.name, c.code));
        const code = (name, fallback = "") => byName.get(name) || fallback;
        const reset = code("reset", "{00");
        const hp = code("damage");
        const mn = code("question");
        const mv = code("tell");
        const xp = code("hero");
        const rm = code("room_name");
        const defPrompt = promptMeta?.default || "%C<%hhp %mm %vmv>%c ";

        return [
            {
                id: "minimal",
                label: "Minimal",
                desc: "Classic compact vitals",
                value: defPrompt,
            },
            {
                id: "full",
                label: "Full Stats",
                desc: "Current/max vitals, XP to level, and colour accents",
                value: `${hp}[%h/%Hhp]${reset} ${mn}[%m/%Mmn]${reset} ${mv}[%v/%Vmv]${reset} ${xp}%exp${reset} > `,
            },
            {
                id: "explorer",
                label: "Explorer",
                desc: "Room name, vitals, and carried coins",
                value: `${rm}%r${reset} %C<%h/%Hhp %m/%Mmn %v/%Vmv>${reset} ${xp}%gg %ss${reset} > `,
            },
            {
                id: "screenreader",
                label: "Screen-Reader Friendly",
                desc: "Plain words, no colour codes or brackets",
                value: "HP %h of %H, Mana %m of %M, Move %v of %V: ",
            },
        ];
    }

    function el(tag, props = {}, children = []) {
        const node = document.createElement(tag);
        if (props.className) node.className = props.className;
        if (props.id) node.id = props.id;
        if (props.text !== undefined) node.textContent = String(props.text);
        if (props.type) node.type = props.type;
        if (props.value !== undefined) node.value = String(props.value);
        if (props.checked !== undefined) node.checked = Boolean(props.checked);
        if (props.disabled !== undefined) node.disabled = Boolean(props.disabled);
        if (props.placeholder) node.placeholder = props.placeholder;
        if (props.title) node.title = props.title;
        if (props.htmlFor) node.htmlFor = props.htmlFor;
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

    async function apiReq(url, options = {}) {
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
            const err = new Error(typeof data.detail === "string" ? data.detail : (data.error || `Request failed (${res.status})`));
            err.status = res.status;
            throw err;
        }
        return data;
    }

    // Parse a gameplay prompt string into styled spans matching write_prompt() + color_convert().
    function renderPromptRuns(pattern, colorMeta, palette, isStaff = false) {
        const slotColor = new Map();
        const byName = new Map();
        (colorMeta || []).forEach((entry) => {
            const c = palette[entry.default_color] || palette.plain;
            slotColor.set(entry.code.toUpperCase(), c);
            byName.set(entry.name, entry);
        });
        const regEntry = byName.get("regular");
        const hiEntry = byName.get("highlight");
        const regularColor = palette[regEntry?.default_color] || palette.plain;
        const highlightColor = palette[hiEntry?.default_color] || palette.white;
        const resetCode = (byName.get("reset")?.code || "{00").toUpperCase();
        const boldCodes = new Set(
            (colorMeta || [])
                .filter((e) => e.default_color === "white" || e.default_color === "yellow")
                .map((e) => e.code.toUpperCase())
        );

        const spans = [];
        let curColor = regularColor;
        let curBold = false;
        let buf = "";

        const flush = () => {
            if (!buf) return;
            const style = `color:${curColor};${curBold ? "font-weight:700;" : ""}`;
            spans.push(el("span", { text: buf, style }));
            buf = "";
        };

        for (let i = 0; i < pattern.length; i++) {
            const ch = pattern[i];
            if (ch === "%") {
                // Lone trailing '%' is not printed by write_prompt().
                if (i + 1 >= pattern.length) break;
                const next = pattern[++i];
                if (next === "%") {
                    buf += "%";
                } else if (next === "c") {
                    flush();
                    curColor = regularColor;
                    curBold = false;
                } else if (next === "C") {
                    flush();
                    curColor = highlightColor;
                    curBold = true;
                } else if (next === "R") {
                    // Room vnum renders only for staff; mortals see nothing.
                    if (isStaff) buf += SAMPLE.R;
                } else if (Object.prototype.hasOwnProperty.call(SAMPLE, next)) {
                    buf += SAMPLE[next];
                }
                continue;
            }
            if (ch === "{" && i + 2 < pattern.length && /^[0-9a-fA-F]{2}$/.test(pattern.slice(i + 1, i + 3))) {
                const code = `{${pattern.slice(i + 1, i + 3).toUpperCase()}`;
                i += 2;
                flush();
                if (code === resetCode) {
                    curColor = regularColor;
                    curBold = false;
                } else {
                    curColor = slotColor.get(code) || regularColor;
                    curBold = boldCodes.has(code);
                }
                continue;
            }
            buf += ch;
        }
        flush();
        return spans;
    }

    function insertAtCursor(input, snippet, onUpdate) {
        const start = input.selectionStart ?? input.value.length;
        const end = input.selectionEnd ?? input.value.length;
        const nextVal = input.value.slice(0, start) + snippet + input.value.slice(end);
        input.value = nextVal;
        const caret = start + snippet.length;
        input.focus();
        try {
            input.setSelectionRange(caret, caret);
        } catch (_) { /* ignore */ }
        onUpdate(nextVal);
    }

    // Reusable Prompt Builder widget (used both standalone and inside the wizard).
    function mount(container, opts) {
        const promptMeta = opts.promptMeta || { default: "%C<%hhp %mm %vmv>%c ", max_length: 160, codes: [], color_codes: [] };
        const maxLen = Number(promptMeta.max_length || 160);
        const defaultPrompt = promptMeta.default || "%C<%hhp %mm %vmv>%c ";
        let currentValue = String(opts.value ?? "");
        const idPrefix = opts.idPrefix || "pb";

        const input = el("input", {
            id: `${idPrefix}-input`,
            type: "text",
            className: "pb-input mono",
            value: currentValue,
            placeholder: `Default: ${defaultPrompt}`,
            attrs: {
                maxlength: String(maxLen),
                autocomplete: "off",
                "aria-describedby": `${idPrefix}-counter`,
            },
        });

        const counter = el("span", {
            id: `${idPrefix}-counter`,
            className: "pb-counter",
            attrs: { "aria-live": "polite" },
        });

        const previewDark = el("div", { className: "pb-preview-line pb-preview-dark", attrs: { "aria-label": "Dark terminal preview" } });
        const previewLight = el("div", { className: "pb-preview-line pb-preview-light", attrs: { "aria-label": "Light theme preview" } });

        function syncPreview() {
            const len = currentValue.length;
            const usingDefault = currentValue.length === 0;
            const isStaff = Boolean(getUser()?.is_admin);
            counter.textContent = usingDefault
                ? `0 / ${maxLen} (using game default)`
                : `${len} / ${maxLen} characters`;
            counter.className = `pb-counter${len > maxLen ? " is-over" : len > maxLen - 20 ? " is-near" : ""}`;

            const effective = usingDefault ? defaultPrompt : currentValue;
            previewDark.replaceChildren(
                el("span", { className: "pb-preview-tag", text: "DARK" }),
                el("code", { className: "pb-preview-code" }, renderPromptRuns(effective, promptMeta.color_codes, COLOR_SWATCH_DARK, isStaff)),
            );
            previewLight.replaceChildren(
                el("span", { className: "pb-preview-tag", text: "LIGHT" }),
                el("code", { className: "pb-preview-code" }, renderPromptRuns(effective, promptMeta.color_codes, COLOR_SWATCH_LIGHT, isStaff)),
            );
        }

        function setValue(next) {
            currentValue = String(next ?? "");
            if (input.value !== currentValue) input.value = currentValue;
            syncPreview();
            if (opts.onChange) opts.onChange(currentValue);
        }

        input.addEventListener("input", () => setValue(input.value));

        // Presets row (derived from creation.json's prompt metadata)
        const presets = buildPresets(promptMeta);
        const presetRow = el("div", { className: "pb-presets", attrs: { role: "group", "aria-label": "Prompt presets" } }, [
            ...presets.map((p) => el("button", {
                type: "button",
                className: "button button-secondary compact",
                title: p.desc,
                text: p.label,
                on: { click: () => setValue(p.value) },
            })),
            el("button", {
                type: "button",
                className: "button button-secondary compact",
                text: "Reset to Default",
                title: "Clear custom prompt so the game uses its standard default",
                on: { click: () => setValue("") },
            }),
        ]);

        // Token palette (straight from creation.json -> prompt_codes[])
        const tokenGrid = el("div", { className: "pb-token-grid", attrs: { role: "group", "aria-label": "Prompt tokens" } },
            (promptMeta.codes || []).map((tok) => el("button", {
                type: "button",
                className: "pb-token-btn",
                title: `Insert ${tok.code} (${tok.description})`,
                on: { click: () => insertAtCursor(input, tok.code, setValue) },
            }, [
                el("code", { text: tok.code }),
                el("span", { text: tok.description }),
            ]))
        );

        // Colour picker (straight from creation.json -> col_table[])
        const mortalColors = (promptMeta.color_codes || []).filter((c) => !c.immortal);
        const colorRow = el("div", { className: "pb-color-grid", attrs: { role: "group", "aria-label": "Prompt colour codes" } },
            mortalColors.map((col) => {
                const swatch = COLOR_SWATCH_DARK[col.default_color] || "#d5d1ca";
                return el("button", {
                    type: "button",
                    className: "pb-color-btn",
                    title: `Insert ${col.code} (${col.name}, default ${col.default_color})`,
                    on: { click: () => insertAtCursor(input, col.code, setValue) },
                }, [
                    el("span", { className: "pb-swatch", style: `background:${swatch};` }),
                    el("code", { text: col.code }),
                    el("span", { text: col.name.replace(/_/g, " ") }),
                ]);
            })
        );

        const root = el("div", { className: "pb-widget" }, [
            el("div", { className: "pb-field-head" }, [
                el("label", { htmlFor: `${idPrefix}-input`, text: "Prompt Format" }),
                counter,
            ]),
            input,
            el("div", { className: "pb-preview-wrap" }, [
                el("span", { className: "eyebrow", text: "Live Preview (sample vitals: 340/420hp, 215/280mn, 110/120mv)" }),
                previewDark,
                previewLight,
            ]),
            el("div", { className: "pb-section" }, [
                el("span", { className: "eyebrow", text: "Presets" }),
                presetRow,
            ]),
            el("div", { className: "pb-section" }, [
                el("span", { className: "eyebrow", text: "Insert Stat & Info Tokens" }),
                tokenGrid,
            ]),
            el("div", { className: "pb-section" }, [
                el("span", { className: "eyebrow", text: "Insert Colour Codes" }),
                colorRow,
            ]),
        ]);

        container.replaceChildren(root);
        syncPreview();

        return {
            getValue: () => currentValue,
            setValue,
        };
    }

    /* -------------------------------------------------- STANDALONE VIEW */

    const S = {
        data: null,
        loading: false,
        prompt: "",
        selectAll: true,
        selectedNames: new Set(),
        applying: false,
        results: [],
        error: "",
    };

    function getUser() {
        return window.TocPortal?.getUser ? window.TocPortal.getUser() : null;
    }

    function renderStandalone() {
        const signedOut = byId("prompt-signed-out");
        const root = byId("prompt-builder-root");
        if (!signedOut || !root) return;

        const user = getUser();
        if (!user) {
            signedOut.hidden = false;
            root.hidden = true;
            return;
        }
        signedOut.hidden = true;
        root.hidden = false;

        if (S.loading || !S.data) {
            root.replaceChildren(el("section", { className: "portal-panel" }, [
                el("p", { className: "muted", text: S.error || "Loading prompt codes..." }),
            ]));
            return;
        }

        const chars = user.characters || [];
        const live = chars.filter((c) => !c.stale);

        const builderPanel = el("section", { className: "portal-panel" }, [
            el("span", { className: "eyebrow", text: "Guided Gameplay Prompt" }),
            el("h2", { text: "Design Your Prompt" }),
            el("p", { className: "muted", text: "Click tokens and colours to build a prompt, preview it in both themes, then apply it to all or selected linked characters." }),
            el("div", { id: "pb-standalone-mount" }),
        ]);

        // Character target checklist
        let targetBody;
        if (!chars.length) {
            targetBody = el("p", { className: "muted", text: "No linked characters yet. Create or link a character first." });
        } else {
            const allCheckbox = el("label", { className: "pb-check-row pb-check-all" }, [
                el("input", {
                    type: "checkbox",
                    checked: S.selectAll,
                    disabled: live.length === 0,
                    on: {
                        change: (e) => {
                            S.selectAll = Boolean(e.target.checked);
                            if (S.selectAll) {
                                S.selectedNames = new Set(live.map((c) => c.name));
                            }
                            renderStandalone();
                        },
                    },
                }),
                el("strong", { text: `Apply to all verified characters (${live.length})` }),
            ]);

            const charRows = chars.map((c) => {
                const isStale = Boolean(c.stale);
                const checked = !isStale && (S.selectAll || S.selectedNames.has(c.name));
                return el("label", { className: `pb-check-row${isStale ? " is-stale" : ""}` }, [
                    el("input", {
                        type: "checkbox",
                        checked,
                        disabled: isStale,
                        on: {
                            change: (e) => {
                                // Seed the set before leaving all-mode so unticking one
                                // character keeps every other live character ticked.
                                if (S.selectAll) {
                                    S.selectedNames = new Set(live.map((x) => x.name));
                                    S.selectAll = false;
                                }
                                if (e.target.checked) S.selectedNames.add(c.name);
                                else S.selectedNames.delete(c.name);
                                renderStandalone();
                            },
                        },
                    }),
                    el("span", { text: c.name }),
                    isStale
                        ? el("span", { className: "wiz-pill wiz-pill-warn", text: "Relink first" })
                        : el("span", { className: "muted", text: "Verified" }),
                ]);
            });
            targetBody = el("div", { className: "pb-checklist" }, [allCheckbox, ...charRows]);
        }

        const resultsBox = el("div", {
            className: "pb-results",
            attrs: { "aria-live": "polite" },
        }, [
            S.error ? el("p", { className: "form-error", text: S.error }) : null,
            ...S.results.map((r) => el("div", {
                className: `pb-result-row ${r.ok ? "is-ok" : "is-err"}`,
                text: r.ok ? `${r.name}: Prompt updated.` : `${r.name}: ${r.error || "Failed."}`,
            })),
        ]);

        const applyPanel = el("section", { className: "portal-panel" }, [
            el("span", { className: "eyebrow", text: "Apply To Characters" }),
            el("h3", { text: "Choose Target Characters" }),
            targetBody,
            el("div", { className: "portal-button-row", style: "margin-top:12px;" }, [
                el("button", {
                    type: "button",
                    className: "button button-primary",
                    disabled: S.applying || live.length === 0 || (!S.selectAll && S.selectedNames.size === 0),
                    text: S.applying ? "Applying prompt..." : "Apply Prompt",
                    on: { click: () => void applyStandalonePrompt() },
                }),
            ]),
            resultsBox,
        ]);

        root.replaceChildren(builderPanel, applyPanel);
        mount(byId("pb-standalone-mount"), {
            idPrefix: "pb-main",
            promptMeta: S.data.prompt,
            value: S.prompt,
            onChange: (val) => { S.prompt = val; },
        });
    }

    async function applyStandalonePrompt() {
        S.applying = true;
        S.error = "";
        S.results = [];
        renderStandalone();
        try {
            const names = S.selectAll ? "all" : Array.from(S.selectedNames);
            const res = await apiReq("/api/account/characters/prompt", {
                method: "POST",
                json: { prompt: S.prompt, names },
            });
            S.results = res.results || [];
            if (S.results.some((r) => r.stale) && window.TocPortal?.refreshUser) {
                await window.TocPortal.refreshUser();
            }
            if (window.TocApp?.toast) {
                const okCount = S.results.filter((r) => r.ok).length;
                window.TocApp.toast(
                    okCount > 0 ? `Updated prompt on ${okCount} character${okCount === 1 ? "" : "s"}.` : "No prompts were updated.",
                    res.ok ? "success" : "error",
                );
            }
        } catch (err) {
            S.error = err.message || "Could not apply prompt.";
            if (err.status === 409 && window.TocPortal?.refreshUser) {
                await window.TocPortal.refreshUser();
            }
        } finally {
            S.applying = false;
            renderStandalone();
        }
    }

    async function ensureStandaloneLoaded() {
        if (!getUser()) {
            renderStandalone();
            return;
        }
        if (S.data) {
            renderStandalone();
            return;
        }
        S.loading = true;
        S.error = "";
        renderStandalone();
        try {
            S.data = await apiReq("/api/create/data");
        } catch (err) {
            S.error = err.message || "Could not load prompt metadata.";
        } finally {
            S.loading = false;
            renderStandalone();
        }
    }

    function init() {
        byId("prompt-signin-btn")?.addEventListener("click", () => window.TocPortal?.openAuth?.("login"));
        document.addEventListener("toc:view-changed", (e) => {
            if (e.detail?.view === "prompt") void ensureStandaloneLoaded();
        });
        document.addEventListener("toc:portal-user", () => {
            if (byId("prompt-view")?.classList.contains("is-active")) {
                void ensureStandaloneLoaded();
            }
        });
        if (byId("prompt-view")?.classList.contains("is-active")) {
            void ensureStandaloneLoaded();
        }
    }

    window.TocPromptBuilder = {
        mount,
        buildPresets,
    };

    init();
})();
