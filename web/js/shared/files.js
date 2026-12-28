// Tile order follows ConfigType in agentlens_core/agent_configs/config_types.h.
// Types not listed here still get a tile, after these.
export const TYPE_ORDER = ["Context", "Command", "Subagent", "Skill", "Settings", "Hook", "Rule", "MCP"];

/**
 * Group files in TYPE_ORDER, with paths sorted alphabetically in each group.
 * @template {{ path: string, type?: string }} T
 * @param {T[]} files
 * @returns {[string, T[]][]}
 */
export function groupByType(files) {
    /** @type {Map<string, T[]>} */
    const groups = new Map();
    for (const file of files) {
        const type = file.type || "Other";
        if (!groups.has(type)) groups.set(type, []);
        groups.get(type).push(file);
    }
    const rank = (type) => {
        const i = TYPE_ORDER.indexOf(type);
        return i === -1 ? TYPE_ORDER.length : i;
    };
    return [...groups.entries()]
        .sort(([a], [b]) => rank(a) - rank(b) || a.localeCompare(b))
        .map(([type, list]) => [type, list.sort((x, y) => x.path.localeCompare(y.path))]);
}

// Same order as the server's Agent bits (config_types.h).
export const AGENT_ORDER = ["Claude", "Codex", "Gemini", "Copilot", "Cursor"];

// The map's entries in AGENT_ORDER, then any agent the page doesn't know, alphabetically.
function inAgentOrder(map) {
    const known = AGENT_ORDER.filter((agent) => map.has(agent));
    const others = [...map.keys()].filter((agent) => !AGENT_ORDER.includes(agent)).sort();
    return [...known, ...others].map((agent) => [agent, map.get(agent)]);
}

// Group files by the agents they target and the agents that also read them.
export function agentFiles(files) {
    const own = new Map();      // agent -> files in its own format
    const shared = new Map();   // agent -> other files it loads too
    const standard = [];
    for (const file of files) {
        const forAgents = Array.isArray(file.written_for) ? file.written_for : [];
        const readBy = Array.isArray(file.read_by) ? file.read_by : [];
        if (readBy.length === 0) continue;
        if (forAgents.length === 0) standard.push(file);
        for (const agent of forAgents) addTo(own, agent, file);
        for (const agent of readBy) {
            if (!forAgents.includes(agent)) addTo(shared, agent, file);
        }
    }
    const agents = inAgentOrder(own)
        .sort((a, b) => b[1].length - a[1].length)
        .map(([agent, ownFiles]) => {
            const sharedFiles = shared.get(agent) || [];
            return { agent, ownFiles, sharedFiles, loads: ownFiles.length + sharedFiles.length };
        });
    return { agents, standard };
}

function addTo(map, key, value) {
    if (!map.has(key)) map.set(key, []);
    map.get(key).push(value);
}
