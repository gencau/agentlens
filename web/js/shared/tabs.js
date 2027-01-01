import { icon } from "./dom.js";

function cardToggle(id, cardId, iconId, label, open, onClick) {
    const toggle = document.createElement("button");
    toggle.type = "button";
    toggle.id = id;
    toggle.className = "link-button";
    toggle.setAttribute("aria-controls", cardId);
    toggle.setAttribute("aria-expanded", String(open));
    toggle.append(icon(iconId), label);
    toggle.addEventListener("click", onClick);
    return toggle;
}

// A card with an icon, a title and a close button that hands focus back to its toggle.
function cardShell(id, iconId, titleText, onClose) {
    const card = document.createElement("section");
    card.id = id;
    card.className = "analytics";
    card.setAttribute("aria-labelledby", id + "-title");

    const header = document.createElement("header");
    header.className = "analytics-header";
    const title = document.createElement("h3");
    title.id = id + "-title";
    title.append(icon(iconId), titleText);

    const close = document.createElement("button");
    close.type = "button";
    close.className = "icon-button";
    close.setAttribute("aria-label", "Close " + titleText.toLowerCase());
    close.appendChild(icon("icon-close"));
    close.addEventListener("click", onClose);
    header.append(title, close);

    card.appendChild(header);
    return card;
}

/** @typedef {{ open: boolean, tab: number }} CardState */
/** @typedef {() => void | Promise<unknown>} Load */
/** @typedef {{ label: string, panel: HTMLElement, load?: Load, cancel?: () => void }} Tab */

/**
 * Build a card and its summary button together. Restore an open card after mounting it.
 * @param {string} id
 * @param {string} label
 * @param {{ title?: string, previous?: CardState, onOpen: Load, onClose?: () => void }} options
 */
export function createCard(id, label, { title = label, previous, onOpen, onClose }) {
    const state = { open: previous?.open ?? false, tab: previous?.tab ?? 0 };
    const card = cardShell(id + "-card", "icon-" + id, title, () => {
        setOpen(false);
        toggle.focus();
    });
    const toggle = cardToggle(id + "-toggle", card.id, "icon-" + id, label, state.open, () => setOpen(!state.open));
    card.hidden = !state.open;

    function setOpen(open) {
        state.open = open;
        card.hidden = !open;
        toggle.setAttribute("aria-expanded", String(open));
        if (open) onOpen();
        else onClose?.();
    }

    function restore() {
        if (state.open) return onOpen();
    }

    return { element: card, toggle, state, restore };
}

/**
 * @param {Tab[]} items
 * @param {Pick<CardState, "tab">} state
 * @param {string} [label]
 */
export function tabs(id, items, state, label = "") {
    const wrap = document.createElement("div");
    const list = document.createElement("div");
    list.className = "tabs";
    list.setAttribute("role", "tablist");
    if (label) list.setAttribute("aria-label", label);

    const buttons = items.map((item, i) => {
        const button = document.createElement("button");
        button.type = "button";
        button.className = "tab";
        button.id = id + "-tab-" + i;
        button.textContent = item.label;
        button.setAttribute("role", "tab");
        button.setAttribute("aria-controls", id + "-panel-" + i);
        item.panel.id = id + "-panel-" + i;
        item.panel.setAttribute("role", "tabpanel");
        item.panel.setAttribute("aria-labelledby", button.id);
        button.addEventListener("click", () => select(i, true));
        button.addEventListener("keydown", (event) => {
            const step = event.key === "ArrowRight" ? 1 : event.key === "ArrowLeft" ? -1 : 0;
            if (step === 0) return;
            event.preventDefault();
            select((i + step + items.length) % items.length, true);
            buttons[(i + step + items.length) % items.length].focus();
        });
        list.appendChild(button);
        return button;
    });

    function select(chosen, byUser) {
        buttons.forEach((button, i) => {
            button.setAttribute("aria-selected", String(i === chosen));
            button.tabIndex = i === chosen ? 0 : -1;
            items[i].panel.hidden = i !== chosen;
        });
        state.tab = chosen;
        if (byUser) load();
    }

    wrap.append(list, ...items.map((item) => item.panel));
    select(state.tab, false);

    function load() {
        return items[state.tab].load?.();
    }

    function cancel() {
        for (const item of items) item.cancel?.();
    }

    return { element: wrap, load, cancel };
}
