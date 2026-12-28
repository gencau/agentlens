import { element } from "./dom.js";
import { waiting } from "./loading.js";

/**
 * Load on first selection. Only a newly rendered result returns true.
 * @template T
 * @param {(signal: AbortSignal) => Promise<T>} request
 * @param {(data: T) => Node[]} render
 */
export function lazyPanel(className, message, request, render) {
    const panel = element("div", "", className);
    let current = null;

    async function load() {
        if (current) return false;
        const controller = new AbortController();
        current = controller;
        panel.replaceChildren(waiting(message, true));
        try {
            const data = await request(controller.signal);
            if (controller.signal.aborted || !panel.isConnected) return false;
            panel.replaceChildren(...render(data));
            return true;
        } catch (err) {
            if (controller.signal.aborted || !panel.isConnected) return false;
            current = null;
            panel.replaceChildren(element("p", err.message, "analytics-note error"));
            return false;
        }
    }

    function cancel() {
        current?.abort();
        current = null;
    }

    return { panel, load, cancel };
}
