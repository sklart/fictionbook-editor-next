// OBJ-style seams duplicate vertices. Weld matching positions for finding each lamp.
module.exports = function enlargeTreeBulbs(vertices, indices) {
    const vertexCount = vertices.length / 36;
    const parent = Array.from({ length: vertexCount }, (_, index) => index);
    const find = index => {
        while (parent[index] !== index) {
            parent[index] = parent[parent[index]];
            index = parent[index];
        }
        return index;
    };
    const join = (first, second) => { parent[find(first)] = find(second); };
    const positions = Array.from({ length: vertexCount }, (_, index) =>
        [0, 4, 8].map(offset => vertices.readFloatLE(index * 36 + offset)));
    const used = new Set(indices);
    const welded = new Map();
    for (const index of used) {
        const point = positions[index];
        const key = point.map(value => Math.round(value * 1e5)).join(',');
        if (welded.has(key)) join(index, welded.get(key));
        else welded.set(key, index);
    }
    for (let t = 0; t < indices.length; t += 3) {
        join(indices[t], indices[t + 1]);
        join(indices[t], indices[t + 2]);
    }
    const bulbs = new Map();
    for (const index of used) {
        const point = positions[index];
        const root = find(index);
        if (!bulbs.has(root)) bulbs.set(root, { low: [...point], high: [...point], vertices: [] });
        const bulb = bulbs.get(root);
        bulb.vertices.push(index);
        for (let axis = 0; axis < 3; ++axis) {
            bulb.low[axis] = Math.min(bulb.low[axis], point[axis]);
            bulb.high[axis] = Math.max(bulb.high[axis], point[axis]);
        }
    }
    const groups = new Uint16Array(vertexCount);
    const sorted = [...bulbs.values()].map(bulb => ({ vertices: bulb.vertices,
        center: bulb.low.map((value, axis) => (value + bulb.high[axis]) / 2) }));
    sorted.sort((a, b) => a.center[1] - b.center[1] || a.center[0] - b.center[0] || a.center[2] - b.center[2]);
    sorted.forEach(({ center, vertices: bulbVertices }, order) => {
        const group = (order % 4) << 7;
        for (const index of bulbVertices) {
            groups[index] = group;
            positions[index].forEach((value, axis) => {
                vertices.writeFloatLE(center[axis] + (value - center[axis]) * 1.45, index * 36 + axis * 4);
            });
        }
    });
    const lights = sorted.map(({ center }, index) => ({ center, color: index % 4 }));
    return { groups, lights };
};

module.exports.writeLights = lights => {
    if (!lights.length) return Buffer.alloc(0);
    const block = Buffer.alloc(8 + lights.length * 16);
    block.write('AWL1');
    block.writeUInt32LE(lights.length, 4);
    lights.forEach(({ center, color }, index) => {
        const offset = 8 + index * 16;
        center.forEach((value, axis) => block.writeFloatLE(value, offset + axis * 4));
        block.writeUInt32LE(color, offset + 12);
    });
    return block;
};
