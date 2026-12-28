import { element } from "../shared/dom.js";
import { NUMBER } from "../shared/formatting.js";

// A small column chart: one column per bin with its count on top and the details
// as a tooltip. With edges (n + 1 labels) the ticks mark the boundaries between
// columns, as in a histogram of ranges; otherwise each column is labeled under it.
export function columnChart(distribution, name, caption) {
    if (!distribution) return null;
    const { bins, edges } = distribution;
    const figure = document.createElement("figure");
    figure.className = "chart";
    figure.setAttribute("role", "img");
    figure.setAttribute("aria-label", name + ". " + bins.map((b) => b.title).join("; "));
    figure.style.setProperty("--bins", bins.length);

    const plot = document.createElement("div");
    plot.className = "chart-plot";
    const axis = document.createElement("div");
    axis.className = "chart-axis";

    const max = bins.reduce((m, b) => Math.max(m, b.count), 1);
    const every = bins.length > 5 ? 2 : 1;   // narrow columns: label every other edge
    bins.forEach((bin, i) => {
        const column = document.createElement("div");
        column.className = "chart-col";
        column.title = bin.title;
        if (bin.count > 0) {
            const bar = element("span", "", "chart-bar");
            bar.style.height = (100 * bin.count) / max + "%";
            column.append(element("span", NUMBER.format(bin.count), "chart-value"), bar);
        }
        plot.appendChild(column);

        const slot = document.createElement("div");
        if (!edges) {
            slot.appendChild(element("span", bin.tick, "chart-tick"));
        } else {
            if (i % every === 0) slot.appendChild(element("span", edges[i], "chart-tick start"));
            if (i === bins.length - 1 && bins.length % every === 0) {
                slot.appendChild(element("span", edges[i + 1], "chart-tick end"));
            }
        }
        axis.appendChild(slot);
    });

    figure.append(plot, axis, element("figcaption", caption, "chart-caption"));
    return figure;
}
