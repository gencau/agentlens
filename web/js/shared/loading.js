import { element, svgElement, textButton } from "./dom.js";

// The animated agent and a line saying what we are waiting for. "small" is for the tabs.
export function waiting(text, small) {
    const box = document.createElement("div");
    box.className = small ? "waiting small" : "waiting message";
    box.setAttribute("role", "status");
    box.append(waitingAgent(), element("p", text, "waiting-text"));
    return box;
}

// A status message, elapsed seconds and a Stop button for a multi-request scan.
export function scanProgress(notice, text, scan, animated = false) {
    const status = element("span", text);
    status.setAttribute("role", "status");
    const elapsed = element("span", "");
    elapsed.setAttribute("aria-hidden", "true");
    const started = Date.now();
    const timer = setInterval(() => {
        elapsed.textContent = " " + Math.floor((Date.now() - started) / 1000) + "s";
    }, 1000);
    const stop = textButton("Stop", () => scan.abort());
    const controls = [status, elapsed, " · ", stop];
    if (animated) {
        const row = element("div", "", "waiting small");
        const line = element("p", "", "waiting-text");
        line.append(...controls);
        row.append(waitingAgent(), line);
        notice.replaceChildren(row);
    } else {
        notice.replaceChildren(...controls);
    }
    return { status, finish: () => clearInterval(timer) };
}

// A small robot that walks in from the left, stops at each of three files and bends over it
// to look through a magnifying glass (the file lights up), then walks out on the right.
// Decorative: the text next to it says what is happening.
function waitingAgent() {
    const svg = svgElement("svg", { class: "waiting-agent", viewBox: "0 0 160 64", width: 160, height: 64,
                                    "aria-hidden": "true" });
    svg.appendChild(svgElement("line", { x1: 0, y1: 60.5, x2: 160, y2: 60.5, class: "waiting-ground" }));

    // Files standing on the ground, their centers 45 apart: x = 41, 86, 131.
    for (let i = 0; i < 3; i++) {
        const x = 30 + i * 45;
        const file = svgElement("g", { class: "waiting-file file-" + i });
        file.appendChild(svgElement("rect", { x: x, y: 32, width: 22, height: 28, rx: 2.5, class: "waiting-card" }));
        for (let line = 0; line < 3; line++) {
            const width = line === 2 ? 8 : 14;
            file.appendChild(svgElement("rect", { x: x + 4, y: 38 + line * 6, width: width, height: 2, rx: 1,
                                                  class: "waiting-line" }));
        }
        svg.appendChild(file);
    }

    // The robot, facing right. Its glass is centered at x = 24, so it is over a file when the
    // walker is moved by (file center - 24).
    // The upper body (body, head and arm) bends forward around the hips, at (8.5, 47).
    const walker = svgElement("g", { class: "waiting-walker" });
    const robot = svgElement("g", { class: "waiting-robot" });
    robot.append(
        svgElement("line", { x1: 6, y1: 47, x2: 6, y2: 59, class: "waiting-stroke waiting-leg leg-back" }),
        svgElement("line", { x1: 11, y1: 47, x2: 11, y2: 59, class: "waiting-stroke waiting-leg leg-front" }));
    // The arm is drawn first, so the glass is behind the head: on the far side, facing the file.
    const arm = svgElement("g", { class: "waiting-arm" });
    arm.append(svgElement("line", { x1: 13, y1: 40, x2: 19.5, y2: 38, class: "waiting-stroke" }),
               svgElement("circle", { cx: 24, cy: 35, r: 5.5, class: "waiting-glass" }));
    const upper = svgElement("g", { class: "waiting-upper" });
    upper.append(
        arm,
        svgElement("rect", { x: 2, y: 34, width: 13, height: 14, rx: 3, class: "waiting-face" }),
        svgElement("line", { x1: 8, y1: 15, x2: 8, y2: 20, class: "waiting-stroke" }),
        svgElement("circle", { cx: 8, cy: 14, r: 1.8, class: "waiting-antenna" }),
        svgElement("rect", { x: 0, y: 20, width: 17, height: 14, rx: 4, class: "waiting-face" }),
        svgElement("rect", { x: 8, y: 24.5, width: 2.2, height: 3.5, rx: 1.1, class: "waiting-eye" }),
        svgElement("rect", { x: 12.5, y: 24.5, width: 2.2, height: 3.5, rx: 1.1, class: "waiting-eye" }));
    robot.appendChild(upper);
    walker.appendChild(robot);
    svg.appendChild(walker);
    return svg;
}
