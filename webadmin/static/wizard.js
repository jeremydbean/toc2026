(() => {
    "use strict";

    // Create Character wizard (race, class + compare + skill preview, sex &
    // alignment, name, password, review & forge). Driven by /api/create/data
    // (compiled C tables + separate creation_flavour.json) and /api/help/{topic}.

    const SVG_NS = "http://www.w3.org/2000/svg";
    const SKILL_LEVELS = [1, 5, 10, 20, 30, 40, 50];
    const STAT_LABELS = {
        str: "STR", int: "INT", wis: "WIS", dex: "DEX", con: "CON", lck: "LCK",
    };

    const byId = (id) => document.getElementById(id);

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

    function svgEl(tag, attrs = {}, children = []) {
        const node = document.createElementNS(SVG_NS, tag);
        Object.entries(attrs).forEach(([k, v]) => node.setAttribute(k, String(v)));
        children.forEach((c) => node.append(c));
        return node;
    }

    // Original dragon-theme SVG emblems for each playable race (no external art).
    function raceEmblemSvg(key) {
        const frame = [
            svgEl("polygon", {
                points: "32,3 58,15 58,43 32,61 6,43 6,15",
                fill: "none",
                stroke: "currentColor",
                "stroke-width": "2",
                opacity: "0.5",
            }),
            svgEl("polygon", {
                points: "32,8 53,18 53,40 32,55 11,40 11,18",
                fill: "currentColor",
                opacity: "0.08",
            }),
        ];
        let glyph = [];
        if (key === "human") {
            glyph = [
                svgEl("path", { d: "M32 14 L35 28 L44 30 L35 33 L32 50 L29 33 L20 30 L29 28 Z", fill: "currentColor" }),
                svgEl("path", { d: "M22 20 L27 24 L32 18 L37 24 L42 20 L40 26 L24 26 Z", fill: "currentColor", opacity: "0.7" }),
            ];
        } else if (key === "elf") {
            glyph = [
                svgEl("path", { d: "M38 15 A17 17 0 1 0 38 49 A12 12 0 1 1 38 15 Z", fill: "currentColor", opacity: "0.85" }),
                svgEl("path", { d: "M42 25 L44 30 L49 32 L44 34 L42 39 L40 34 L35 32 L40 30 Z", fill: "currentColor" }),
            ];
        } else if (key === "dwarf") {
            glyph = [
                svgEl("rect", { x: "30", y: "14", width: "4", height: "35", rx: "1", fill: "currentColor" }),
                svgEl("path", { d: "M17 20 C24 18 28 22 30 25 L30 33 C28 36 24 40 17 38 C20 33 20 25 17 20 Z", fill: "currentColor" }),
                svgEl("path", { d: "M47 20 C40 18 36 22 34 25 L34 33 C36 36 40 40 47 38 C44 33 44 25 47 20 Z", fill: "currentColor" }),
            ];
        } else if (key === "hobbit") {
            glyph = [
                svgEl("circle", { cx: "32", cy: "22", r: "6.5", fill: "currentColor", opacity: "0.85" }),
                svgEl("circle", { cx: "24", cy: "31", r: "6.5", fill: "currentColor", opacity: "0.85" }),
                svgEl("circle", { cx: "40", cy: "31", r: "6.5", fill: "currentColor", opacity: "0.85" }),
                svgEl("path", { d: "M32 34 C32 42 29 47 25 50", fill: "none", stroke: "currentColor", "stroke-width": "3", "stroke-linecap": "round" }),
            ];
        } else {
            // saurian: coiled scaled fang & flame crest
            glyph = [
                svgEl("path", { d: "M20 42 C18 26 28 16 42 18 C36 22 34 27 38 31 C44 31 46 37 42 44 C36 48 25 48 20 42 Z", fill: "none", stroke: "currentColor", "stroke-width": "3" }),
                svgEl("path", { d: "M27 25 L31 35 L35 26", fill: "none", stroke: "currentColor", "stroke-width": "2.5", "stroke-linecap": "round" }),
                svgEl("circle", { cx: "39", cy: "24", r: "2", fill: "currentColor" }),
            ];
        }
        return svgEl("svg", {
            class: "wiz-emblem",
            viewBox: "0 0 64 64",
            width: "52",
            height: "52",
            "aria-hidden": "true",
            focusable: "false",
        }, [...frame, ...glyph]);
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

    const STEPS = [
        { id: "race", label: "Race" },
        { id: "class", label: "Class" },
        { id: "identity", label: "Sex & Alignment" },
        { id: "name", label: "Name" },
        { id: "password", label: "Password" },
        { id: "options", label: "Game Options" },
        { id: "prompt", label: "Prompt" },
        { id: "review", label: "Review & Forge" },
    ];

    const W = {
        data: null,
        loading: false,
        stepIndex: 0,
        race: "human",
        className: "warrior",
        compareMode: false,
        compareA: "warrior",
        compareB: "mage",
        skillLevel: 1,
        helpCache: new Map(),
        helpReqSeq: 0,
        activeSkillHelp: null,
        sex: "m",
        alignment: "n",
        name: "",
        nameCheck: { state: "idle", message: "", canonical: "" },
        nameTimer: null,
        password: "",
        passwordConfirm: "",
        options: {},
        prompt: "",
        submitting: false,
        submitError: "",
        createdChar: "",
    };

    function getUser() {
        return window.TocPortal?.getUser ? window.TocPortal.getUser() : null;
    }

    function raceByName(name) {
        return (W.data?.races || []).find((r) => r.name === name) || (W.data?.races || [])[0];
    }

    function classByName(name) {
        return (W.data?.classes || []).find((c) => c.name === name) || (W.data?.classes || [])[0];
    }

    function maxStatAcrossRaces(statKey) {
        let best = 18;
        (W.data?.races || []).forEach((r) => {
            if (r.stats && r.stats[statKey] > best) best = r.stats[statKey];
            if (r.max_stats && r.max_stats[statKey] > best) best = r.max_stats[statKey];
        });
        return best;
    }

    function classAllowedForRace(raceName, className) {
        const race = raceByName(raceName);
        if (!race) return true;
        return !(race.refused_classes && race.refused_classes[className]);
    }

    function ensureValidClassForRace() {
        if (!classAllowedForRace(W.race, W.className)) {
            const firstOk = (W.data?.classes || []).find((c) => classAllowedForRace(W.race, c.name));
            if (firstOk) W.className = firstOk.name;
        }
    }

    function initDefaultOptions() {
        const defaults = {};
        (W.data?.flavour?.options_groups || []).forEach((grp) => {
            (grp.options || []).forEach((opt) => {
                defaults[opt.key] = opt.default;
            });
        });
        W.options = defaults;
    }

    function resetWizard() {
        W.stepIndex = 0;
        W.race = "human";
        W.className = "warrior";
        W.compareMode = false;
        W.sex = "m";
        W.alignment = "n";
        W.name = "";
        W.nameCheck = { state: "idle", message: "", canonical: "" };
        W.password = "";
        W.passwordConfirm = "";
        initDefaultOptions();
        W.prompt = "";
        W.submitError = "";
        W.createdChar = "";
        W.activeSkillHelp = null;
        render();
    }

    function announce(msg) {
        const live = byId("wiz-live-region");
        if (!live) return;
        live.textContent = "";
        setTimeout(() => { live.textContent = String(msg || ""); }, 20);
    }

    async function fetchSkillHelp(skillName) {
        const key = skillName.toLowerCase();
        const reqId = ++W.helpReqSeq;
        if (W.helpCache.has(key)) {
            W.activeSkillHelp = { name: skillName, ...W.helpCache.get(key) };
            updateSkillHelpBox();
            return;
        }
        W.activeSkillHelp = { name: skillName, loading: true, body: "" };
        updateSkillHelpBox();
        try {
            const entry = await apiReq(`/api/help/${encodeURIComponent(skillName)}`);
            const summary = {
                title: entry.title || skillName,
                body: (entry.body || "").trim(),
                missing: false,
            };
            W.helpCache.set(key, summary);
            if (reqId !== W.helpReqSeq) return;
            W.activeSkillHelp = { name: skillName, ...summary };
        } catch (_) {
            const fallback = {
                title: skillName,
                body: "No separate help entry is recorded for this skill yet.",
                missing: true,
            };
            W.helpCache.set(key, fallback);
            if (reqId !== W.helpReqSeq) return;
            W.activeSkillHelp = { name: skillName, ...fallback };
        }
        updateSkillHelpBox();
    }

    function updateSkillHelpBox() {
        const box = byId("wiz-skill-help-box");
        if (!box) return;
        const info = W.activeSkillHelp;
        if (!info) {
            box.replaceChildren(el("p", {
                className: "muted",
                text: "Hover, focus, or click any skill or spell above to read its in-game help entry.",
            }));
            return;
        }
        if (info.loading) {
            box.replaceChildren(
                el("strong", { text: info.name }),
                el("p", { className: "muted", text: "Loading help entry..." }),
            );
            return;
        }
        box.replaceChildren(
            el("div", { className: "wiz-help-title" }, [
                el("strong", { text: info.title || info.name }),
            ]),
            el("pre", { className: "wiz-help-body", text: info.body }),
        );
    }

    function scheduleNameCheck(raw) {
        if (W.nameTimer) clearTimeout(W.nameTimer);
        const trimmed = raw.trim();
        if (!trimmed) {
            W.nameCheck = { state: "idle", message: "", canonical: "" };
            updateNameFeedback();
            return;
        }
        if (!getUser()) {
            W.nameCheck = {
                state: "error",
                message: "Sign in to check name availability (you can still finish configuring your character).",
                canonical: "",
            };
            updateNameFeedback();
            return;
        }
        W.nameCheck = { state: "checking", message: "Checking availability...", canonical: "" };
        updateNameFeedback();
        W.nameTimer = setTimeout(async () => {
            try {
                const res = await apiReq("/api/create/check-name", {
                    method: "POST",
                    json: { name: trimmed },
                });
                if (W.name.trim() !== trimmed) return;
                W.nameCheck = {
                    state: res.available ? "ok" : "bad",
                    message: res.reason || (res.available ? "Name looks available." : "Name is unavailable."),
                    canonical: res.canonical || trimmed,
                };
            } catch (err) {
                if (W.name.trim() !== trimmed) return;
                // Transient errors (429, 504, network) never block Next; the game confirms on create.
                W.nameCheck = {
                    state: "error",
                    message: `Advisory check unavailable (${err.message || "try again"}). You can still continue.`,
                    canonical: "",
                };
            }
            updateNameFeedback();
        }, 280);
    }

    function updateNameFeedback() {
        const box = byId("wiz-name-feedback");
        if (!box) return;
        const st = W.nameCheck;
        box.className = `wiz-feedback wiz-feedback-${st.state}`;
        if (st.state === "idle") {
            box.textContent = "Enter 2-12 letters to check availability.";
        } else {
            box.textContent = st.canonical && st.state === "ok"
                ? `${st.canonical}: ${st.message}`
                : st.message;
        }
    }

    function validateStep(stepId) {
        if (stepId === "race") {
            if (!W.race) return "Choose a race to continue.";
        } else if (stepId === "class") {
            if (!W.className) return "Choose a class to continue.";
            if (!classAllowedForRace(W.race, W.className)) {
                return raceByName(W.race)?.refused_classes?.[W.className] || "That class is not available for your race.";
            }
        } else if (stepId === "identity") {
            if (!W.sex || !W.alignment) return "Choose both a sex and an alignment.";
        } else if (stepId === "name") {
            const n = W.name.trim();
            if (n.length < 2 || n.length > 12 || !/^[A-Za-z]+$/.test(n)) {
                return "Name must be 2 to 12 letters (A-Z only).";
            }
            if (W.nameCheck.state === "bad") {
                return W.nameCheck.message || "Choose another character name.";
            }
        } else if (stepId === "password") {
            if (W.password.length < 5) return "In-game password must be at least 5 characters long.";
            if (W.password.includes("~")) return "In-game password cannot contain '~'.";
            if (W.password !== W.passwordConfirm) return "Passwords do not match.";
        } else if (stepId === "options") {
            const scroll = Number(W.options.scroll ?? 24);
            if (!Number.isInteger(scroll) || (scroll !== 0 && (scroll < 10 || scroll > 100))) {
                return "Page length must be 0 (off) or between 10 and 100.";
            }
            const wimpy = Number(W.options.wimpy ?? 0);
            if (!Number.isInteger(wimpy) || wimpy < 0 || wimpy > 10) {
                return "Level 1 wimpy threshold must be between 0 and 10.";
            }
        } else if (stepId === "prompt") {
            const maxLen = Number(W.data?.prompt?.max_length || 160);
            if (W.prompt.length > maxLen) {
                return `Prompt cannot exceed ${maxLen} characters.`;
            }
        }
        return "";
    }

    function goToStep(index) {
        const clamped = Math.max(0, Math.min(STEPS.length - 1, index));
        const changed = clamped !== W.stepIndex;
        W.stepIndex = clamped;
        W.submitError = "";
        render({ focusHeading: changed });
        if (changed) {
            announce(`Step ${clamped + 1} of ${STEPS.length}: ${STEPS[clamped].label}`);
        }
    }

    function handleNext() {
        const err = validateStep(STEPS[W.stepIndex].id);
        if (err) {
            W.submitError = err;
            renderStatusError();
            announce(err);
            return;
        }
        W.submitError = "";
        if (W.stepIndex < STEPS.length - 1) {
            goToStep(W.stepIndex + 1);
        }
    }

    function renderStatusError() {
        const box = byId("wiz-step-error");
        if (!box) return;
        box.textContent = W.submitError || "";
        box.hidden = !W.submitError;
    }

    async function submitCreate() {
        for (let i = 0; i < STEPS.length - 1; i++) {
            const err = validateStep(STEPS[i].id);
            if (err) {
                W.submitError = err;
                renderStatusError();
                return;
            }
        }
        W.submitting = true;
        W.submitError = "";
        render();
        try {
            const payload = {
                name: W.name.trim(),
                password: W.password,
                password_confirm: W.passwordConfirm,
                race: W.race,
                sex: W.sex,
                class_name: W.className,
                alignment: W.alignment,
                options: W.options,
                prompt: W.prompt !== "" ? W.prompt : null,
            };
            const res = await apiReq("/api/create", { method: "POST", json: payload });
            W.createdChar = res.character || W.name.trim();
            W.password = "";
            W.passwordConfirm = "";
            if (window.TocPortal?.refreshUser) {
                await window.TocPortal.refreshUser();
            }
            if (window.TocApp?.toast) {
                window.TocApp.toast(`${W.createdChar} has been forged and linked to your account.`, "success");
            }
        } catch (err) {
            W.submitError = err.message || "Could not create character.";
        } finally {
            W.submitting = false;
            render();
        }
    }

    /* ----------------------------------------------------------- RENDERERS */

    function renderProgressRail() {
        return el("ol", { className: "wiz-rail", attrs: { role: "list", "aria-label": "Character creation steps" } },
            STEPS.map((step, idx) => {
                const isCurrent = idx === W.stepIndex;
                const isDone = idx < W.stepIndex;
                return el("li", { className: `wiz-rail-item${isCurrent ? " is-current" : ""}${isDone ? " is-done" : ""}` }, [
                    el("button", {
                        type: "button",
                        className: "wiz-rail-btn",
                        attrs: { "aria-current": isCurrent ? "step" : null },
                        on: {
                            click: () => {
                                if (idx <= W.stepIndex) goToStep(idx);
                                else if (idx === W.stepIndex + 1) handleNext();
                            },
                        },
                    }, [
                        el("span", { className: "wiz-rail-num", text: isDone ? "\u2713" : String(idx + 1) }),
                        el("span", { className: "wiz-rail-label", text: step.label }),
                    ]),
                ]);
            })
        );
    }

    function renderStatBars(race) {
        const stats = W.data.stats || [];
        return el("div", { className: "wiz-stat-bars" }, stats.map((st) => {
            const base = race.stats[st];
            const max = race.max_stats[st];
            const cap = maxStatAcrossRaces(st);
            const pctBase = Math.round((base / cap) * 100);
            const pctMax = Math.round((max / cap) * 100);
            const isLuck = st === "lck";
            const valueText = isLuck
                ? `${W.data.luck_roll.min}-${W.data.luck_roll.max} (max ${max})`
                : `${base} / ${max}`;
            return el("div", { className: "wiz-stat-row" }, [
                el("span", { className: "wiz-stat-key", text: STAT_LABELS[st] || st.toUpperCase() }),
                el("div", {
                    className: "wiz-stat-track",
                    attrs: { role: "img", "aria-label": `${STAT_LABELS[st] || st}: ${valueText}` },
                }, [
                    el("div", { className: "wiz-stat-max", attrs: { style: `width:${pctMax}%` } }),
                    el("div", { className: "wiz-stat-base", attrs: { style: `width:${pctBase}%` } }),
                ]),
                el("span", { className: "wiz-stat-val", text: valueText }),
            ]);
        }));
    }

    function renderRaceStep() {
        const races = W.data.races || [];
        const flavourRaces = W.data.flavour?.races || {};
        const classes = W.data.classes || [];
        const selected = raceByName(W.race);
        const selFlavour = flavourRaces[selected.name] || {};

        const cards = el("div", { className: "wiz-card-grid wiz-race-grid", attrs: { role: "radiogroup", "aria-label": "Choose your race" } },
            races.map((r) => {
                const fl = flavourRaces[r.name] || {};
                const active = r.name === W.race;
                return el("button", {
                    type: "button",
                    className: `wiz-card wiz-race-card${active ? " is-selected" : ""}`,
                    attrs: { role: "radio", "aria-checked": active ? "true" : "false", "data-focus-key": `race:${r.name}` },
                    on: {
                        click: () => {
                            W.race = r.name;
                            ensureValidClassForRace();
                            render({ focusKey: `race:${r.name}` });
                            announce(`Selected race ${r.who_name || r.name}`);
                        },
                    },
                }, [
                    el("div", { className: "wiz-card-head" }, [
                        raceEmblemSvg(fl.emblem || r.name),
                        el("div", {}, [
                            el("strong", { className: "wiz-card-title", text: r.who_name || r.name }),
                            el("span", { className: "wiz-card-sub", text: `Size: ${r.size}` }),
                        ]),
                    ]),
                    el("p", { className: "wiz-card-tagline", text: fl.tagline || "" }),
                    renderStatBars(r),
                ]);
            })
        );

        const badges = [];
        (selected.affects || []).forEach((a) => badges.push(el("span", { className: "wiz-pill wiz-pill-aff", text: `Trait: ${a}` })));
        (selected.bonus_skills || []).forEach((s) => badges.push(el("span", { className: "wiz-pill wiz-pill-aff", text: `Bonus: ${s}` })));
        (selected.imm || []).forEach((i) => badges.push(el("span", { className: "wiz-pill wiz-pill-good", text: `Immune: ${i}` })));
        (selected.res || []).forEach((r) => badges.push(el("span", { className: "wiz-pill wiz-pill-good", text: `Resist: ${r}` })));
        (selected.vuln || []).forEach((v) => badges.push(el("span", { className: "wiz-pill wiz-pill-warn", text: `Vuln: ${v}` })));
        if (!badges.length) badges.push(el("span", { className: "wiz-pill", text: "No elemental resistances or vulnerabilities" }));

        const classPills = classes.map((c) => {
            const refused = selected.refused_classes?.[c.name];
            return el("span", {
                className: `wiz-class-avail${refused ? " is-forbidden" : ""}`,
                title: refused || `${c.name} is open to ${selected.who_name}`,
                text: refused ? `${c.name} (forbidden)` : c.name,
            });
        });

        const refusedNotes = Object.entries(selected.refused_classes || {}).map(([cls, why]) =>
            el("li", { className: "muted", text: `${cls}: ${why}` })
        );

        const detail = el("section", { className: "portal-panel wiz-detail-box", attrs: { "aria-live": "polite" } }, [
            el("div", { className: "wiz-detail-top" }, [
                raceEmblemSvg(selFlavour.emblem || selected.name),
                el("div", {}, [
                    el("span", { className: "eyebrow", text: `Selected Race · ${selected.size}` }),
                    el("h3", { text: selected.who_name || selected.name }),
                    el("p", { text: selFlavour.pitch || "" }),
                ]),
            ]),
            el("div", { className: "wiz-pill-row" }, badges),
            el("div", { className: "wiz-subblock" }, [
                el("span", { className: "eyebrow", text: "Available Classes" }),
                el("div", { className: "wiz-pill-row" }, classPills),
                refusedNotes.length ? el("ul", { className: "wiz-refusal-list" }, refusedNotes) : null,
            ]),
        ]);

        const customOpts = [];
        (W.data.flavour?.options_groups || []).forEach((grp) => {
            (grp.options || []).forEach((opt) => {
                const cur = W.options[opt.key];
                if (cur !== undefined && cur !== opt.default) {
                    customOpts.push(`${opt.label}: ${typeof cur === "boolean" ? (cur ? "On" : "Off") : cur}`);
                }
            });
        });

        return el("div", { className: "wiz-step" }, [
            el("div", { className: "wiz-step-intro" }, [
                el("span", { className: "eyebrow", text: "Step 1 · Heritage" }),
                el("h2", { text: "Choose your Race" }),
                el("p", { className: "muted", text: "Your race sets your starting attributes, maximum trainable stats, resistances, and which classes you may enter." }),
            ]),
            cards,
            detail,
        ]);
    }

    function renderDifficultyMeter(score, label) {
        const pips = [];
        for (let i = 1; i <= 5; i++) {
            pips.push(el("span", { className: `wiz-pip${i <= score ? " is-on" : ""}` }));
        }
        return el("div", { className: "wiz-diff", attrs: { "aria-label": `Difficulty ${score} of 5: ${label}` } }, [
            el("span", { className: "wiz-diff-pips" }, pips),
            el("span", { className: "wiz-diff-label", text: label }),
        ]);
    }

    function renderSkillPreviewBlock(cls) {
        const activeLvl = W.skillLevel;
        const levelTabs = el("div", { className: "wiz-level-tabs", attrs: { role: "tablist", "aria-label": "Skill preview level" } },
            SKILL_LEVELS.map((lvl) => el("button", {
                type: "button",
                className: `chip-btn${activeLvl === lvl ? " is-active" : ""}`,
                attrs: { role: "tab", "aria-selected": activeLvl === lvl ? "true" : "false", "data-focus-key": `sklvl:${cls.name}:${lvl}` },
                text: `Lv ${lvl}`,
                on: {
                    click: () => {
                        W.skillLevel = lvl;
                        render({ focusKey: `sklvl:${cls.name}:${lvl}` });
                    },
                },
            }))
        );

        const unlocked = (cls.skills || []).filter((s) => s.level <= activeLvl);
        const byStart = unlocked.filter((s) => s.starting);
        const byTrain = unlocked.filter((s) => !s.starting);

        const makeChip = (sk) => el("button", {
            type: "button",
            className: `wiz-skill-chip${sk.is_spell ? " is-spell" : ""}${sk.starting ? " is-starting" : ""}`,
            title: `Lv ${sk.level} · ${sk.is_spell ? `Spell (${sk.min_mana} mana)` : "Skill"} · Click for help`,
            on: {
                click: () => void fetchSkillHelp(sk.name),
                mouseenter: () => void fetchSkillHelp(sk.name),
                focus: () => void fetchSkillHelp(sk.name),
            },
        }, [
            el("span", { text: sk.name }),
            el("small", { text: `L${sk.level}` }),
        ]);

        return el("div", { className: "wiz-skills-preview" }, [
            el("div", { className: "wiz-skills-head" }, [
                el("strong", { text: `${cls.name} skills & spells up to level ${activeLvl} (${unlocked.length})` }),
                levelTabs,
            ]),
            byStart.length ? el("div", { className: "wiz-skill-group" }, [
                el("span", { className: "wiz-skill-group-label", text: "Starting kit:" }),
                el("div", { className: "wiz-skill-list" }, byStart.map(makeChip)),
            ]) : null,
            byTrain.length ? el("div", { className: "wiz-skill-group" }, [
                el("span", { className: "wiz-skill-group-label", text: "Trainable / guild skills:" }),
                el("div", { className: "wiz-skill-list" }, byTrain.slice(0, 48).map(makeChip)),
            ]) : null,
        ]);
    }

    function renderCompareColumn(cls, slotKey) {
        const fl = W.data.flavour?.classes?.[cls.name] || {};
        const topWeapons = Object.entries(cls.weapon_prof || {})
            .filter(([, pct]) => pct >= 15)
            .sort((a, b) => b[1] - a[1])
            .map(([w, pct]) => `${w} (${pct}%)`)
            .join(", ") || "hand to hand";

        const selector = el("select", {
            className: "wiz-compare-select",
            attrs: {
                "aria-label": slotKey === "A" ? "First class to compare" : "Second class to compare",
                "data-focus-key": `cmp-sel:${slotKey}`,
            },
            on: {
                change: (e) => {
                    if (slotKey === "A") W.compareA = e.target.value;
                    else W.compareB = e.target.value;
                    render({ focusKey: `cmp-sel:${slotKey}` });
                },
            },
        }, (W.data.classes || []).map((c) => el("option", {
            value: c.name,
            text: c.name.charAt(0).toUpperCase() + c.name.slice(1),
            attrs: { selected: c.name === cls.name ? "selected" : null },
        })));

        const allowed = classAllowedForRace(W.race, cls.name);
        return el("div", { className: "portal-panel wiz-compare-col" }, [
            el("div", { className: "wiz-compare-head" }, [
                selector,
                allowed
                    ? el("button", {
                        type: "button",
                        className: `button compact ${W.className === cls.name ? "button-primary" : "button-secondary"}`,
                        attrs: { "data-focus-key": `cmp-pick:${slotKey}` },
                        text: W.className === cls.name ? "Selected" : `Choose ${cls.name}`,
                        on: {
                            click: () => {
                                W.className = cls.name;
                                render({ focusKey: `cmp-pick:${slotKey}` });
                                announce(`Selected class ${cls.name}`);
                            },
                        },
                    })
                    : el("span", { className: "wiz-pill wiz-pill-warn", text: `Not for ${W.race}` }),
            ]),
            el("div", { className: "wiz-pill-row" }, (fl.roles || []).map((t) => el("span", { className: "wiz-pill", text: t }))),
            renderDifficultyMeter(fl.difficulty || 3, fl.difficulty_label || "Moderate"),
            el("dl", { className: "wiz-compare-stats" }, [
                el("div", {}, [el("dt", { text: "Prime stat" }), el("dd", { text: (STAT_LABELS[cls.prime_stat] || cls.prime_stat).toUpperCase() })]),
                el("div", {}, [el("dt", { text: "HP / level" }), el("dd", { text: `${cls.hp_min} - ${cls.hp_max}` })]),
                el("div", {}, [el("dt", { text: "Mana growth" }), el("dd", { text: cls.fmana ? "Full caster" : "Low / martial" })]),
                el("div", {}, [el("dt", { text: "Top weapons" }), el("dd", { text: topWeapons })]),
                el("div", {}, [el("dt", { text: "Starting groups" }), el("dd", { text: `${cls.base_group}, ${cls.default_group}` })]),
            ]),
            renderSkillPreviewBlock(cls),
        ]);
    }

    function renderClassStep() {
        const classes = W.data.classes || [];
        const flClasses = W.data.flavour?.classes || {};
        const race = raceByName(W.race);
        const selected = classByName(W.className);
        const selFl = flClasses[selected.name] || {};

        const modeBar = el("div", { className: "wiz-mode-bar" }, [
            el("button", {
                type: "button",
                className: `button compact ${!W.compareMode ? "button-primary" : "button-secondary"}`,
                attrs: { "data-focus-key": "cls-mode:browse" },
                text: "Browse Classes",
                on: { click: () => { W.compareMode = false; render({ focusKey: "cls-mode:browse" }); } },
            }),
            el("button", {
                type: "button",
                className: `button compact ${W.compareMode ? "button-primary" : "button-secondary"}`,
                attrs: { "data-focus-key": "cls-mode:compare" },
                text: "Compare Side by Side",
                on: {
                    click: () => {
                        W.compareMode = true;
                        W.compareA = W.className;
                        if (W.compareB === W.compareA) {
                            const other = classes.find((c) => c.name !== W.compareA);
                            if (other) W.compareB = other.name;
                        }
                        render({ focusKey: "cls-mode:compare" });
                    },
                },
            }),
        ]);

        const helpBox = el("section", {
            id: "wiz-skill-help-box",
            className: "portal-panel wiz-skill-help-box",
            attrs: { "aria-live": "polite" },
        }, [
            el("p", { className: "muted", text: "Hover, focus, or click any skill or spell above to read its in-game help entry." }),
        ]);

        if (W.compareMode) {
            const view = el("div", { className: "wiz-step" }, [
                el("div", { className: "wiz-step-head-row" }, [
                    el("div", {}, [
                        el("span", { className: "eyebrow", text: `Step 2 · Calling (${race.who_name})` }),
                        el("h2", { text: "Compare Classes" }),
                    ]),
                    modeBar,
                ]),
                el("div", { className: "wiz-compare-grid" }, [
                    renderCompareColumn(classByName(W.compareA), "A"),
                    renderCompareColumn(classByName(W.compareB), "B"),
                ]),
                helpBox,
            ]);
            setTimeout(updateSkillHelpBox, 0);
            return view;
        }

        const cards = el("div", { className: "wiz-card-grid wiz-class-grid", attrs: { role: "radiogroup", "aria-label": "Choose your class" } },
            classes.map((c) => {
                const fl = flClasses[c.name] || {};
                const refused = race?.refused_classes?.[c.name];
                const active = c.name === W.className && !refused;
                return el("button", {
                    type: "button",
                    className: `wiz-card wiz-class-card${active ? " is-selected" : ""}${refused ? " is-disabled" : ""}`,
                    disabled: Boolean(refused),
                    title: refused || fl.tagline || c.name,
                    attrs: { role: "radio", "aria-checked": active ? "true" : "false", "data-focus-key": `cls:${c.name}` },
                    on: {
                        click: () => {
                            if (refused) return;
                            W.className = c.name;
                            render({ focusKey: `cls:${c.name}` });
                            announce(`Selected class ${c.name}`);
                        },
                    },
                }, [
                    el("div", { className: "wiz-class-top" }, [
                        el("strong", { className: "wiz-card-title", text: c.name.charAt(0).toUpperCase() + c.name.slice(1) }),
                        el("span", { className: "wiz-prime-badge", text: (STAT_LABELS[c.prime_stat] || c.prime_stat).toUpperCase() }),
                    ]),
                    el("div", { className: "wiz-pill-row" }, (fl.roles || []).map((t) => el("span", { className: "wiz-pill", text: t }))),
                    renderDifficultyMeter(fl.difficulty || 3, fl.difficulty_label || "Moderate"),
                    el("p", { className: "wiz-card-tagline", text: refused || fl.tagline || "" }),
                    el("div", { className: "wiz-class-meta" }, [
                        el("span", { text: `HP ${c.hp_min}-${c.hp_max}/lv` }),
                        el("span", { text: c.fmana ? "Mana caster" : "Martial" }),
                    ]),
                ]);
            })
        );

        const topWeapons = Object.entries(selected.weapon_prof || {})
            .filter(([, pct]) => pct >= 10)
            .sort((a, b) => b[1] - a[1])
            .map(([w, pct]) => `${w} (${pct}%)`)
            .join(", ") || "hand to hand";

        const detail = el("section", { className: "portal-panel wiz-detail-box" }, [
            el("span", { className: "eyebrow", text: `Selected Class · Prime ${STAT_LABELS[selected.prime_stat] || selected.prime_stat}` }),
            el("h3", { text: selected.name.charAt(0).toUpperCase() + selected.name.slice(1) }),
            el("p", { text: selFl.pitch || "" }),
            el("p", { className: "muted", text: `Weapons: ${topWeapons}. ${selFl.guild_note || ""}` }),
            renderSkillPreviewBlock(selected),
        ]);

        const view = el("div", { className: "wiz-step" }, [
            el("div", { className: "wiz-step-head-row" }, [
                el("div", {}, [
                    el("span", { className: "eyebrow", text: `Step 2 · Calling (${race.who_name})` }),
                    el("h2", { text: "Choose your Class" }),
                ]),
                modeBar,
            ]),
            cards,
            detail,
            helpBox,
        ]);
        setTimeout(updateSkillHelpBox, 0);
        return view;
    }

    function renderIdentityStep() {
        const sexes = W.data.sexes || [];
        const aligns = W.data.alignments || [];

        const customOpts = [];
        (W.data.flavour?.options_groups || []).forEach((grp) => {
            (grp.options || []).forEach((opt) => {
                const cur = W.options[opt.key];
                if (cur !== undefined && cur !== opt.default) {
                    customOpts.push(`${opt.label}: ${typeof cur === "boolean" ? (cur ? "On" : "Off") : cur}`);
                }
            });
        });

        return el("div", { className: "wiz-step" }, [
            el("div", { className: "wiz-step-intro" }, [
                el("span", { className: "eyebrow", text: "Step 3 · Identity & Allegiance" }),
                el("h2", { text: "Choose Sex & Alignment" }),
                el("p", { className: "muted", text: W.data.flavour?.alignment_help || "" }),
            ]),
            el("section", { className: "portal-panel" }, [
                el("h3", { text: "Character Sex" }),
                el("div", { className: "wiz-choice-row", attrs: { role: "radiogroup", "aria-label": "Character sex" } },
                    sexes.map((s) => el("button", {
                        type: "button",
                        className: `wiz-card wiz-choice-card${W.sex === s.code ? " is-selected" : ""}`,
                        attrs: { role: "radio", "aria-checked": W.sex === s.code ? "true" : "false", "data-focus-key": `sex:${s.code}` },
                        on: { click: () => { W.sex = s.code; render({ focusKey: `sex:${s.code}` }); } },
                    }, [
                        el("strong", { text: s.name }),
                    ]))
                ),
            ]),
            el("section", { className: "portal-panel" }, [
                el("h3", { text: "Starting Alignment" }),
                el("div", { className: "wiz-choice-row", attrs: { role: "radiogroup", "aria-label": "Starting alignment" } },
                    aligns.map((a) => el("button", {
                        type: "button",
                        className: `wiz-card wiz-choice-card wiz-align-${a.code}${W.alignment === a.code ? " is-selected" : ""}`,
                        attrs: { role: "radio", "aria-checked": W.alignment === a.code ? "true" : "false", "data-focus-key": `align:${a.code}` },
                        on: { click: () => { W.alignment = a.code; render({ focusKey: `align:${a.code}` }); } },
                    }, [
                        el("strong", { text: `${a.name} (${a.value >= 0 ? `+${a.value}` : a.value})` }),
                        el("span", { className: "muted", text: a.summary }),
                    ]))
                ),
            ]),
        ]);
    }

    function renderNameStep() {
        const rules = W.data.flavour?.name_rules || [];
        const input = el("input", {
            id: "wiz-char-name",
            type: "text",
            value: W.name,
            placeholder: "e.g. Aldric",
            attrs: { maxlength: "12", autocomplete: "off", "aria-describedby": "wiz-name-feedback" },
            on: {
                input: (e) => {
                    W.name = e.target.value;
                    scheduleNameCheck(W.name);
                },
            },
        });
        const view = el("div", { className: "wiz-step" }, [
            el("div", { className: "wiz-step-intro" }, [
                el("span", { className: "eyebrow", text: "Step 4 · Naming" }),
                el("h2", { text: "Name your Character" }),
                el("p", { className: "muted", text: "Choose a memorable fantasy name. The live check below is advisory; the game server confirms uniqueness when forging." }),
            ]),
            el("section", { className: "portal-panel wiz-form-box" }, [
                el("label", { htmlFor: "wiz-char-name", text: "Character Name" }),
                input,
                el("div", { id: "wiz-name-feedback", className: "wiz-feedback", attrs: { "aria-live": "polite" } }),
                el("ul", { className: "wiz-rules-list" }, rules.map((r) => el("li", { text: r }))),
            ]),
        ]);
        setTimeout(updateNameFeedback, 0);
        return view;
    }

    function renderPasswordStep() {
        const updatePwHint = () => {
            const box = byId("wiz-pw-feedback");
            if (!box) return;
            if (!W.password) {
                box.className = "wiz-feedback wiz-feedback-idle";
                box.textContent = "Minimum 5 characters. Do not use '~'.";
            } else if (W.password.length < 5) {
                box.className = "wiz-feedback wiz-feedback-bad";
                box.textContent = "Password must be at least 5 characters.";
            } else if (W.password.includes("~")) {
                box.className = "wiz-feedback wiz-feedback-bad";
                box.textContent = "Password cannot contain the '~' character.";
            } else if (W.passwordConfirm && W.password !== W.passwordConfirm) {
                box.className = "wiz-feedback wiz-feedback-bad";
                box.textContent = "Passwords do not match.";
            } else if (W.passwordConfirm && W.password === W.passwordConfirm) {
                box.className = "wiz-feedback wiz-feedback-ok";
                box.textContent = "In-game password ready.";
            } else {
                box.className = "wiz-feedback wiz-feedback-idle";
                box.textContent = "Enter the password a second time to confirm.";
            }
        };

        const view = el("div", { className: "wiz-step" }, [
            el("div", { className: "wiz-step-intro" }, [
                el("span", { className: "eyebrow", text: "Step 5 · Credentials" }),
                el("h2", { text: "Set your In-Game Password" }),
                el("p", { className: "muted", text: "This password logs your character into the game over Telnet or Mudlet. It is separate from your website account password and is hashed with SHA-512 before it ever reaches the game server." }),
            ]),
            el("section", { className: "portal-panel wiz-form-box" }, [
                el("label", { htmlFor: "wiz-char-pw", text: "In-Game Password" }),
                el("input", {
                    id: "wiz-char-pw",
                    type: "password",
                    value: W.password,
                    attrs: { autocomplete: "new-password", minlength: "5", maxlength: "128" },
                    on: { input: (e) => { W.password = e.target.value; updatePwHint(); } },
                }),
                el("label", { htmlFor: "wiz-char-pw2", text: "Confirm In-Game Password" }),
                el("input", {
                    id: "wiz-char-pw2",
                    type: "password",
                    value: W.passwordConfirm,
                    attrs: { autocomplete: "new-password", minlength: "5", maxlength: "128" },
                    on: { input: (e) => { W.passwordConfirm = e.target.value; updatePwHint(); } },
                }),
                el("div", { id: "wiz-pw-feedback", className: "wiz-feedback", attrs: { "aria-live": "polite" } }),
            ]),
        ]);
        setTimeout(updatePwHint, 0);
        return view;
    }

    function renderOptionsStep() {
        const groups = W.data.flavour?.options_groups || [];
        return el("div", { className: "wiz-step" }, [
            el("div", { className: "wiz-step-head-row" }, [
                el("div", {}, [
                    el("span", { className: "eyebrow", text: "Step 6 · Gameplay Preferences" }),
                    el("h2", { text: "Game Options" }),
                    el("p", { className: "muted", text: "Every setting starts at the game's standard default and can be toggled in game later with the command shown." }),
                ]),
                el("button", {
                    type: "button",
                    className: "button button-secondary compact",
                    attrs: { "data-focus-key": "opt-reset" },
                    text: "Reset to Game Defaults",
                    on: {
                        click: () => {
                            initDefaultOptions();
                            render({ focusKey: "opt-reset" });
                            announce("Options reset to game defaults.");
                        },
                    },
                }),
            ]),
            el("div", { className: "wiz-opt-groups" }, groups.map((grp) =>
                el("section", { className: "portal-panel wiz-opt-group" }, [
                    el("h3", { text: grp.title }),
                    el("div", { className: "wiz-opt-list" }, (grp.options || []).map((opt) => {
                        const inputId = `wiz-opt-${opt.key}`;
                        let control;
                        if (opt.type === "bool") {
                            control = el("input", {
                                id: inputId,
                                type: "checkbox",
                                checked: Boolean(W.options[opt.key]),
                                attrs: { "data-focus-key": `opt:${opt.key}` },
                                on: {
                                    change: (e) => {
                                        W.options[opt.key] = Boolean(e.target.checked);
                                        if (opt.key === "screenreader" && e.target.checked) {
                                            W.options.color = false;
                                            render({ focusKey: `opt:${opt.key}` });
                                        }
                                    },
                                },
                            });
                        } else if (opt.type === "select") {
                            control = el("select", {
                                id: inputId,
                                on: { change: (e) => { W.options[opt.key] = e.target.value; } },
                            }, (opt.choices || []).map((ch) => el("option", {
                                value: ch,
                                text: ch,
                                attrs: { selected: String(W.options[opt.key] ?? opt.default) === ch ? "selected" : null },
                            })));
                        } else {
                            control = el("input", {
                                id: inputId,
                                type: "number",
                                className: "wiz-opt-num",
                                value: String(W.options[opt.key] ?? opt.default),
                                attrs: { min: String(opt.min ?? 0), max: String(opt.max ?? 100) },
                                on: {
                                    input: (e) => {
                                        const v = parseInt(e.target.value, 10);
                                        W.options[opt.key] = Number.isNaN(v) ? 0 : v;
                                    },
                                },
                            });
                        }

                        return el("div", { className: "wiz-opt-row" }, [
                            el("div", { className: "wiz-opt-control" }, [
                                control,
                                el("label", { htmlFor: inputId, className: "wiz-opt-label", text: opt.label }),
                                el("code", { className: "wiz-opt-cmd", text: opt.command }),
                            ]),
                            el("p", { className: "wiz-opt-help muted", text: opt.help }),
                        ]);
                    })),
                ])
            )),
        ]);
    }

    function renderPromptStep() {
        const mountEl = el("div", { id: "wiz-prompt-mount" });
        const stepEl = el("div", { className: "wiz-step" }, [
            el("div", { className: "wiz-step-intro" }, [
                el("span", { className: "eyebrow", text: "Step 7 · Prompt (Optional)" }),
                el("h2", { text: "Customize Your Prompt" }),
                el("p", { className: "muted", text: "Leave blank to use the standard game prompt, or assemble a custom status bar below. You can change it anytime from the Prompt Builder or in game with PROMPT." }),
            ]),
            el("section", { className: "portal-panel" }, [mountEl]),
        ]);
        if (window.TocPromptBuilder?.mount) {
            window.TocPromptBuilder.mount(mountEl, {
                idPrefix: "wiz-pb",
                promptMeta: W.data.prompt,
                value: W.prompt,
                onChange: (val) => { W.prompt = val; },
            });
        }
        return stepEl;
    }

    function renderReviewStep() {
        const user = getUser();
        const race = raceByName(W.race);
        const cls = classByName(W.className);
        const sexObj = (W.data.sexes || []).find((s) => s.code === W.sex);
        const alignObj = (W.data.alignments || []).find((a) => a.code === W.alignment);
        const signedIn = Boolean(user);
        const verified = Boolean(user?.email_verified);
        const displayName = W.name.trim()
            ? W.name.trim().charAt(0).toUpperCase() + W.name.trim().slice(1).toLowerCase()
            : "(not set)";

        const customOpts = [];
        (W.data.flavour?.options_groups || []).forEach((grp) => {
            (grp.options || []).forEach((opt) => {
                const cur = W.options[opt.key];
                if (cur !== undefined && cur !== opt.default) {
                    customOpts.push(`${opt.label}: ${typeof cur === "boolean" ? (cur ? "On" : "Off") : cur}`);
                }
            });
        });

        return el("div", { className: "wiz-step" }, [
            el("div", { className: "wiz-step-intro" }, [
                el("span", { className: "eyebrow", text: "Final Step · Confirmation" }),
                el("h2", { text: "Review & Forge your Character" }),
                el("p", { className: "muted", text: "Your new character will begin at level 1 in Mud School with starter gear, 3 trains, 5 practices, and an automatic link to your website account." }),
            ]),
            !signedIn ? el("div", { className: "portal-notice" }, [
                el("span", { text: "Sign in or create a website account to forge and link this character." }),
                el("div", { className: "portal-button-row" }, [
                    el("button", {
                        type: "button",
                        className: "button button-primary compact",
                        text: "Sign in",
                        on: { click: () => window.TocPortal?.openAuth?.("login") },
                    }),
                    el("button", {
                        type: "button",
                        className: "button button-secondary compact",
                        text: "Create Account",
                        on: { click: () => window.TocPortal?.openAuth?.("register") },
                    }),
                ]),
            ]) : (!verified ? el("div", { className: "portal-notice" }, [
                el("span", { text: "Verify your email address before creating a character." }),
                el("button", {
                    type: "button",
                    className: "button button-secondary compact",
                    text: "Resend Confirmation",
                    on: { click: () => void window.TocPortal?.resendVerification?.() },
                }),
            ]) : null),
            el("section", { className: "portal-panel wiz-review-card" }, [
                el("div", { className: "wiz-detail-top" }, [
                    raceEmblemSvg(W.race),
                    el("div", {}, [
                        el("strong", { className: "wiz-review-name", text: displayName }),
                        el("div", { className: "muted", text: `Level 1 ${race?.who_name || W.race} ${cls?.name || W.className}` }),
                    ]),
                ]),
                el("dl", { className: "wiz-review-grid" }, [
                    el("div", {}, [el("dt", { text: "Race" }), el("dd", { text: race?.who_name || W.race })]),
                    el("div", {}, [el("dt", { text: "Class" }), el("dd", { text: cls?.name || W.className })]),
                    el("div", {}, [el("dt", { text: "Sex" }), el("dd", { text: sexObj?.name || W.sex })]),
                    el("div", {}, [el("dt", { text: "Alignment" }), el("dd", { text: alignObj?.name || W.alignment })]),
                    el("div", {}, [el("dt", { text: "Prime Stat" }), el("dd", { text: (STAT_LABELS[cls?.prime_stat] || "").toUpperCase() })]),
                    el("div", {}, [el("dt", { text: "In-Game Password" }), el("dd", { text: W.password ? "Set (SHA-512 hashed)" : "Not set" })]),
                    el("div", {}, [el("dt", { text: "Game Options" }), el("dd", { text: customOpts.length ? customOpts.join(", ") : "Standard game defaults" })]),
                    el("div", {}, [el("dt", { text: "Prompt" }), el("dd", { className: "mono", text: W.prompt || `Default (${W.data.prompt?.default || ""})` })]),
                ]),
            ]),
        ]);
    }

    function renderSuccessScreen() {
        const name = W.createdChar;
        return el("section", { className: "portal-panel wiz-success-card", attrs: { "aria-live": "polite" } }, [
            el("span", { className: "eyebrow", text: "Character Forged" }),
            el("h2", { text: `${name} is ready for Times of Chaos` }),
            el("p", { className: "muted", text: `${name} has been created in Mud School and linked to your website account. Step straight into the world or inspect your starting Armory sheet.` }),
            el("div", { className: "portal-button-row" }, [
                el("button", {
                    type: "button",
                    className: "button button-primary",
                    text: `Play now as ${name}`,
                    on: { click: () => void window.TocPortal?.launchCharacter?.(name) },
                }),
                el("button", {
                    type: "button",
                    className: "button button-secondary",
                    text: "View in Armory",
                    on: { click: () => window.TocPortal?.openArmory?.(name) },
                }),
                el("button", {
                    type: "button",
                    className: "button button-secondary compact",
                    text: "Create Another",
                    on: { click: () => resetWizard() },
                }),
            ]),
        ]);
    }

    function render(opts = {}) {
        const signedOut = byId("create-signed-out");
        const root = byId("create-wizard-root");
        if (!signedOut || !root) return;

        const user = getUser();
        signedOut.hidden = Boolean(user);
        root.hidden = false;

        if (W.loading || !W.data) {
            root.replaceChildren(el("section", { className: "portal-panel" }, [
                el("p", { className: "muted", text: W.submitError || "Loading character creation tables..." }),
            ]));
            return;
        }

        if (W.createdChar) {
            root.replaceChildren(renderSuccessScreen());
            const heading = root.querySelector("h2");
            if (heading) {
                heading.setAttribute("tabindex", "-1");
                heading.focus();
            }
            announce(`${W.createdChar} has been created.`);
            return;
        }

        const step = STEPS[W.stepIndex];
        let body;
        if (step.id === "race") body = renderRaceStep();
        else if (step.id === "class") body = renderClassStep();
        else if (step.id === "identity") body = renderIdentityStep();
        else if (step.id === "name") body = renderNameStep();
        else if (step.id === "password") body = renderPasswordStep();
        else if (step.id === "options") body = renderOptionsStep();
        else if (step.id === "prompt") body = renderPromptStep();
        else body = renderReviewStep();

        const isLast = W.stepIndex === STEPS.length - 1;
        const canForge = Boolean(user && user.email_verified);

        const navRow = el("div", { className: "wiz-nav-bar" }, [
            el("button", {
                type: "button",
                className: "button button-secondary",
                disabled: W.stepIndex === 0 || W.submitting,
                text: "\u2190 Back",
                on: { click: () => goToStep(W.stepIndex - 1) },
            }),
            el("div", {
                id: "wiz-step-error",
                className: "form-error wiz-step-error",
                attrs: { role: "alert", hidden: W.submitError ? null : "hidden" },
                text: W.submitError || "",
            }),
            isLast
                ? el("button", {
                    type: "button",
                    className: "button button-primary",
                    disabled: W.submitting || !canForge,
                    text: W.submitting ? "Forging character..." : "Forge Character",
                    on: { click: () => void submitCreate() },
                })
                : el("button", {
                    type: "button",
                    className: "button button-primary",
                    text: `Next: ${STEPS[W.stepIndex + 1].label} \u2192`,
                    on: { click: () => handleNext() },
                }),
        ]);

        root.replaceChildren(renderProgressRail(), body, navRow);

        if (opts.focusKey) {
            const target = root.querySelector(`[data-focus-key="${CSS.escape(opts.focusKey)}"]`);
            if (target) target.focus();
        } else if (opts.focusHeading) {
            const heading = root.querySelector("h2");
            if (heading) {
                heading.setAttribute("tabindex", "-1");
                heading.focus();
            }
        }
    }

    async function ensureDataLoaded() {
        if (W.data) {
            render();
            return;
        }
        W.loading = true;
        W.submitError = "";
        render();
        try {
            W.data = await apiReq("/api/create/data");
            if (!Object.keys(W.options).length) initDefaultOptions();
        } catch (err) {
            W.submitError = err.message || "Could not load creation data.";
        } finally {
            W.loading = false;
            render();
        }
    }

    function init() {
        byId("create-signin-btn")?.addEventListener("click", () => window.TocPortal?.openAuth?.("login"));
        byId("create-register-btn")?.addEventListener("click", () => window.TocPortal?.openAuth?.("register"));

        document.addEventListener("toc:view-changed", (e) => {
            if (e.detail?.view === "create") void ensureDataLoaded();
        });
        document.addEventListener("toc:portal-user", () => {
            if (byId("create-view")?.classList.contains("is-active")) {
                void ensureDataLoaded();
            }
        });
        if (byId("create-view")?.classList.contains("is-active")) {
            void ensureDataLoaded();
        }
    }

    window.TocWizard = {
        getState: () => W,
        reset: resetWizard,
    };

    init();
})();
